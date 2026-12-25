// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/regen.h"
#include "regen/elastic_part.h"
#include "elastic/elastic.h"
#include "expr/expression.h"
#include "regen/inactive.h"
#include "regen/assembly_hook.h"
#include "regen/sketch_free_curve.h"
#include "regen/section_cut.h"
#include "regen/eval_common.h"
#include "regen/resolve_axis.h"
#include "regen/flat_pattern.h"
#include "kernel/kernel_measure.h"
#include "kernel/surface_axis.h"
#include "regen/hole_tables.h"

#include "base_geom/tolerance.h"

#include "base_util/files.h"
#include "base_ids/hash.h"
#include "base_ids/ids.h"
#include "base_util/number_format.h"
#include "base_geom/spline.h"
#include "base_geom/geom2.h"
#include "base_util/thread.h"
#include "kernel/kernel_fwd.h"

#include <algorithm>
#include <atomic>
#include <exception>
#include <cstdint>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <limits>
#include <set>
#include <thread>

namespace construe::regen {

namespace {

std::map<std::string, std::set<std::string>> pathCurves(const doc::Element& el) {
    std::map<std::string, std::set<std::string>> out;
    auto whole = [&](const std::string& sketch) { out[sketch].clear(), out[sketch].insert(std::string()); };
    for (const auto& fp : el.features()) {
        const doc::Feature& f = *fp;
        if (f.suppressed() || !f.pattern()) continue;
        const Json& def = f.pattern()->def();
        if (auto p = def.find("path"); p != def.end() && p->is_object())
            if (auto ps = p->find("sketch"); ps != p->end() && ps->is_string()) whole(ps->get<std::string>());
        if (auto c = def.find("curve"); c != def.end() && c->is_object())
            if (auto sc = c->find("sketchCurve"); sc != c->end() && sc->is_object())
                if (auto ss = sc->find("sketch"); ss != sc->end() && ss->is_string()) whole(ss->get<std::string>());
        if (f.type() == doc::FeatureType::Frame && def.contains("groups") && def["groups"].is_array())
            for (const auto& g : def["groups"])
                if (g.is_object() && g.contains("segments") && g["segments"].is_array())
                    for (const auto& seg : g["segments"]) {
                        if (!seg.is_string()) continue;
                        const std::string r = seg.get<std::string>();
                        const auto colon = r.find(':');
                        if (colon == std::string::npos) continue;
                        auto& set = out[r.substr(0, colon)];
                        if (!set.count(std::string())) set.insert(r.substr(colon + 1));
                    }
    }
    return out;
}

void dropPathCurves(FeatureResult& fr, const std::set<std::string>& paths) {
    bool changed = false;
    for (auto it = fr.messages.begin(); it != fr.messages.end();) {
        if (it->e.code != "SKETCH_OPEN_CURVES") {
            ++it;
            continue;
        }
        std::vector<std::string> left;
        if (!paths.count(std::string()))
            if (auto p = it->e.params.find("ids"); p != it->e.params.end())
                if (const auto* ids = std::get_if<std::vector<std::string>>(&p->second))
                    for (const auto& id : *ids)
                        if (!paths.count(id)) left.push_back(id);
        changed = true;
        if (left.empty()) {
            it = fr.messages.erase(it);
            continue;
        }
        it->e.params["ids"] = left;
        ++it;
    }
    if (changed && fr.status == FeatureStatus::Warning &&
        std::none_of(fr.messages.begin(), fr.messages.end(), [](const Message& m) { return !m.error; }))
        fr.status = FeatureStatus::Ok;
}

}

std::optional<PartResult> RegenEngine::regenerate(const doc::Document& d, uint64_t revision, const Cancel* cancel,
                                                  bool countStats, const LinkMap* links, const std::string& selfPath,
                                                  const expr::VariableTable* vars) {
    if (!nestedCall_ && !flexPass_ && d.active().isAssembly()) {
        const auto& in = d.active().instances();
        if (std::any_of(in.begin(), in.end(), [](const doc::Instance& i) { return i.flex() && !i.suppressed(); }))
            return regenerateFlex(d, revision, cancel, countStats, links, selfPath, vars);
    }
    const bool nested = nestedCall_;
    nestedCall_ = false;
    const std::vector<std::string> outer = nested ? asmChain_ : std::vector<std::string>{};
    std::map<std::string, AssemblyPtr> memo;
    const bool memoOwner = nestedMemo_ == nullptr;
    if (memoOwner) nestedMemo_ = &memo;
    struct MemoReset {
        RegenEngine* r;
        bool owner;
        ~MemoReset() {
            if (owner) r->nestedMemo_ = nullptr;
        }
    } memoReset{this, memoOwner};
    PartResult res;
    res.revision = revision;
    res.variables = vars ? *vars : documentVariables(d, links, selfPath);
    auto init = std::make_shared<PartState>();
    res.initial = init;
    std::optional<AssemblyState> explodedSolved;
    bool explodedAuto = false;
    std::vector<std::string> explodedSuppressed;
    if (d.active().isAssembly()) {
        res.final = init;
        auto st = std::make_shared<AssemblyState>();
        std::map<std::string, size_t> parts;
        std::vector<PartJob> jobs;
        std::vector<std::pair<size_t, size_t>> pending;
        bool cancelled = false;
        struct Ctx {
            const doc::Document* D;
            std::string file;
        };
        auto sameSource = [](const std::string& a, const std::string& b) { return a == b; };
        std::map<std::string, expr::VariableTable> fileVars;
        std::map<std::string, std::map<std::string, std::string>> fileQuals;
        auto varsOf = [&](const Ctx& cx) -> const expr::VariableTable& {
            if (sameSource(cx.file, selfPath)) return res.variables;
            auto it = fileVars.find(cx.file);
            if (it == fileVars.end()) it = fileVars.emplace(cx.file, documentVariables(*cx.D, links, cx.file)).first;
            return it->second;
        };
        auto qualsOf = [&](const Ctx& cx) -> const std::map<std::string, std::string>& {
            auto it = fileQuals.find(cx.file);
            if (it == fileQuals.end()) it = fileQuals.emplace(cx.file, instanceQualifiers(*cx.D)).first;
            return it->second;
        };
        std::function<void(const Ctx&, const doc::Element&, const Motion3&, const std::string&, std::vector<std::string>, int, bool, bool)> walk =
            [&](const Ctx& cx, const doc::Element& asmEl, const Motion3& M, const std::string& prefix, std::vector<std::string> chain, int depth,
                bool hiddenUp, bool transparentUp) {
                chain.push_back(cx.file + "#" + asmEl.id());
                for (const auto& in : asmEl.instances()) {
                    if (cancelled) return;
                    InstanceEntry e;
                    e.path = prefix + in.id();
                    e.instance = in.id();
                    e.name = in.name();
                    e.element = in.refElement();
                    e.depth = depth;
                    e.fixed = in.fixed();
                    e.hidden = in.hidden() || hiddenUp;
                    e.transparent = in.transparent() || transparentUp;
                    e.suppressed = in.suppressed();
                    e.world = M * motionOf(in.position(), in.rotation());
                    if (in.suppressed()) {
                        st->instances.push_back(std::move(e));
                        continue;
                    }
                    Ctx rc = cx;
                    if (!in.refFile().empty()) {
                        const std::string abs = linkKey(links, cx.file, in.refFile());
                        e.file = abs;
                        const LinkedDoc* ld = nullptr;
                        if (links)
                            if (auto it = links->find(abs); it != links->end()) ld = &it->second;
                        if (!ld || (!ld->doc && !ld->error)) {
                            e.error = Error("ASM_FILE_NOT_FOUND").with("path", in.refFile());
                            st->instances.push_back(std::move(e));
                            continue;
                        }
                        if (ld->error) {
                            Error er = *ld->error;
                            er.with("path", in.refFile());
                            e.error = er;
                            st->instances.push_back(std::move(e));
                            continue;
                        }
                        rc = Ctx{static_cast<const doc::Document*>(ld->doc), abs};
                    } else {
                        e.file = cx.file == selfPath ? std::string() : cx.file;
                    }
                    const int ei = rc.D->elementIndex(in.refElement());
                    if (ei < 0) {
                        e.error = Error("ASM_REF_NOT_FOUND").with("ref", in.refElement());
                        st->instances.push_back(std::move(e));
                        continue;
                    }
                    const doc::Element& ref = rc.D->elements()[size_t(ei)];
                    e.kind = ref.kind();
                    if (auto ve = instanceVariablesError(in, *rc.D)) {
                        e.error = *ve;
                        st->instances.push_back(std::move(e));
                        continue;
                    }
                    if (doc::isLibraryRef(in.refFile()))
                        if (const doc::LibraryPart* lp = cx.D->libraryPart(doc::libraryRefId(in.refFile()))) e.warning = placeDiameterWarning(in, *lp);
                    const std::string key = rc.file + "#" + ref.id();
                    if (std::find(chain.begin(), chain.end(), key) != chain.end()) {
                        std::vector<std::string> ids = chain;
                        ids.push_back(key);
                        e.error = Error("ASM_CYCLE").with("ids", ids);
                        st->instances.push_back(std::move(e));
                        continue;
                    }
                    if (ref.isAssembly()) {
                        const Motion3 W = e.world;
                        const bool h = e.hidden, t = e.transparent;
                        const std::string path = e.path;
                        st->instances.push_back(std::move(e));
                        std::optional<AssemblyPtr> sub;
                        if (doc::isLibraryRef(in.refFile()) && (!in.variantRows().empty() || !in.overrides().empty())) {
                            doc::Document cd = *rc.D;
                            for (const auto& vr : in.variantRows())
                                for (auto& vt : cd.variantTables())
                                    if (vt.id == vr.table) vt.active = vr.row;
                            for (const auto& o : in.overrides())
                                for (auto& v : cd.variables())
                                    if (v.id == o.variable) v.expr = o.expr;
                            const expr::VariableTable cv = documentVariables(cd, links, rc.file);
                            sub = nestedAssembly(cd, cd.elements()[size_t(ei)], rc.file, revision, cancel, links, cv, chain, in.form());
                        } else {
                            const expr::VariableTable sv =
                                subassemblyVariableTable(varsOf(cx), qualsOf(cx).at(in.id()), *rc.D, sameSource(rc.file, cx.file));
                            sub = nestedAssembly(*rc.D, ref, rc.file, revision, cancel, links, sv, chain, in.form());
                        }
                        if (!sub) {
                            cancelled = true;
                            return;
                        }
                        for (const auto& m : (*sub)->mates) {
                            MateStatus y = m;
                            y.id = path + "/" + m.id;
                            for (const auto& dm : ref.mates())
                                if (dm.id() == m.id) y.name = dm.name();
                            st->nestedMates.push_back(std::move(y));
                        }
                        for (const auto& m : (*sub)->nestedMates) {
                            MateStatus y = m;
                            y.id = path + "/" + m.id;
                            st->nestedMates.push_back(std::move(y));
                        }
                        if (!(*sub)->flexUnits.empty() && (!doc::isLibraryRef(in.refFile()) || in.flexible())) st->instances.back().flex = *sub;
                        for (const auto& x : (*sub)->datums) {
                            AssemblyDatum y = x;
                            y.node = x.node.empty() ? path : path + "/" + x.node;
                            st->datums.push_back(std::move(y));
                        }
                        for (const auto& x : (*sub)->instances) {
                            InstanceEntry y = x;
                            y.path = path + "/" + x.path;
                            y.depth = depth + 1 + x.depth;
                            y.world = W * x.world;
                            y.hidden = x.hidden || h;
                            y.transparent = x.transparent || t;
                            if (x.file.empty()) y.file = rc.file == selfPath ? std::string() : rc.file;
                            if (!x.connection.empty()) y.connection = path + "/" + x.connection;
                            if (!x.pattern.empty()) y.pattern = path + "/" + x.pattern;
                            if (!x.copyOf.empty()) y.copyOf = path + "/" + x.copyOf;
                            y.freeDof = -1;
                            st->instances.push_back(std::move(y));
                        }
                        continue;
                    }
                    e.transparent = e.transparent || ref.transparent();
                    const expr::VariableTable instVars =
                        instanceVariableTable(varsOf(cx), qualsOf(cx).at(in.id()), *rc.D, sameSource(rc.file, cx.file));
                    const std::string partKey = key + "#" + std::to_string(variableTableDigest(instVars));
                    auto it = parts.find(partKey);
                    if (it == parts.end()) {
                        doc::Document pd = *rc.D;
                        pd.activeElement() = ref.id();
                        withoutOwnedCuts(pd.active(), d.active().id(), sameSource(rc.file, selfPath), rc.file, selfPath);
                        for (const auto& o : outer) {
                            const size_t h = o.rfind('#');
                            const std::string of = o.substr(0, h);
                            withoutOwnedCuts(pd.active(), o.substr(h + 1), sameSource(rc.file, of), rc.file, of);
                        }
                        it = parts.emplace(partKey, jobs.size()).first;
                        jobs.push_back(PartJob{std::move(pd), rc.file, instVars, key, nullptr, 0});
                    }
                    pending.emplace_back(st->instances.size(), it->second);
                    {
                        auto se = std::make_shared<std::map<std::string, std::map<std::string, std::vector<std::string>>>>();
                        for (const auto& f : ref.features())
                            if (const auto* sd = f->sketchData())
                                for (const auto& en : sd->entities) {
                                    if (en.type == sketch::EntityType::Line) (*se)[f->id()][en.id] = {"line", en.p1, en.p2};
                                    else if (en.type == sketch::EntityType::Circle) (*se)[f->id()][en.id] = {"circle", en.center};
                                    else if (en.type == sketch::EntityType::Arc) (*se)[f->id()][en.id] = {"arc", en.center, en.start, en.end};
                                    else if (en.type == sketch::EntityType::Ellipse || en.type == sketch::EntityType::EllipseArc ||
                                             sketch::isSplineType(en.type)) {
                                        std::vector<std::string> v{en.type == sketch::EntityType::Ellipse      ? "ellipse"
                                                                   : en.type == sketch::EntityType::EllipseArc ? "ellipseArc"
                                                                                                               : "spline"};
                                        if (sketch::isEllipseType(en.type)) v.push_back(en.center);
                                        if (en.type == sketch::EntityType::EllipseArc) v.insert(v.end(), {en.start, en.end});
                                        (*se)[f->id()][en.id] = std::move(v);
                                    }
                                }
                        e.sketchEntities = std::move(se);
                    }
                    st->instances.push_back(std::move(e));
                }
            };
        walk(Ctx{&d, selfPath}, d.active(), Motion3{}, "", outer, 0, false, false);
        if (cancelled) return std::nullopt;
        if (!regeneratePartJobs(jobs, revision, cancel, links)) return std::nullopt;
        std::map<size_t, std::shared_ptr<const std::map<std::string, std::map<std::string, SketchCurve3>>>> curvesOfJob;
        for (const auto& [i, j] : pending) {
            st->instances[i].state = jobs[j].final;
            st->instances[i].stateKey = jobs[j].finalKey;
            auto& cv = curvesOfJob[j];
            if (!cv && jobs[j].final) {
                auto m = std::make_shared<std::map<std::string, std::map<std::string, SketchCurve3>>>();
                for (const auto& f : jobs[j].pd.active().features()) {
                    const auto* sd = f->sketchData();
                    const auto se = sd ? jobs[j].final->sketches.find(f->id()) : jobs[j].final->sketches.end();
                    if (se == jobs[j].final->sketches.end()) continue;
                    for (const auto& en : sd->entities)
                        if (auto fc = sketchFreeCurve(en, se->second.result.state, se->second.frame, sd))
                            (*m)[f->id()][en.id] = {std::move(fc->eval), Motion3{}, std::move(fc->polyline)};
                }
                cv = std::move(m);
            }
            st->instances[i].sketchCurves = cv;
        }
        {
            auto hasSlash = [](auto&& self, const Json& j) -> bool {
                if (j.is_string()) return naming::hasPath(j.get<std::string>());
                if (j.is_object() || j.is_array())
                    for (const auto& x : j)
                        if (self(self, x)) return true;
                return false;
            };
            auto refsFeature = [](auto&& self, const Json& j, const std::set<std::string>& ids) -> bool {
                if (j.is_object() && j.contains("feature") && j["feature"].is_string() && ids.count(j["feature"].get<std::string>())) return true;
                if (j.is_object() || j.is_array())
                    for (const auto& x : j)
                        if (self(self, x, ids)) return true;
                return false;
            };
            const doc::Element& ae = d.active();
            std::set<std::string> dependent;
            StatePtr s0 = init;
            uint64_t k0 = initialKey();
            for (size_t i = 0; i < ae.features().size(); ++i) {
                const doc::Feature& f = *ae.features()[i];
                const bool sketch = f.type() == doc::FeatureType::Sketch;
                const bool datum = f.type() == doc::FeatureType::Plane || f.type() == doc::FeatureType::Axis ||
                                   f.type() == doc::FeatureType::Csys || f.type() == doc::FeatureType::Point ||
                                   sketch || f.type() == doc::FeatureType::Sketch3d;
                Json def = doc::featureToJsonValue(f);
                if (sketch) {
                    Json refs = Json::array({def.value("plane", Json::object())});
                    for (const auto& e : f.sketchData()->entities)
                        if (!e.source.empty()) refs.push_back(e.source);
                    def = Json{{"refs", refs}};
                }
                if (!f.suppressed()) {
                    if (!datum || hasSlash(hasSlash, def) || refsFeature(refsFeature, def, dependent)) {
                        dependent.insert(f.id());
                    } else {
                        if (construe::cancelled(cancel)) return std::nullopt;
                        const uint64_t fk = evaluatorKey(d, f, k0, res.variables);
                        EvalPtr r = cacheGet(fk);
                        if (!r) {
                            bool wasCancelled = false;
                            r = evaluate(d, f, static_cast<int>(i), s0, res.variables, cancel, wasCancelled);
                            if (wasCancelled) return std::nullopt;
                            ++evaluations_;
                            cachePut(fk, r);
                        }
                        if (r->status == FeatureStatus::Error) {
                            dependent.insert(f.id());
                        } else {
                            s0 = r->stateOut;
                            k0 = fk;
                        }
                    }
                }
            }
            for (const auto& [id, pl] : s0->planes)
                if (!dependent.count(id) && ae.find(id)) st->datumPlanes[id] = pl;
            for (const auto& [id, ax] : s0->axes)
                if (!dependent.count(id) && ae.find(id)) st->datumAxes[id] = {ax.point, ax.dir};
            for (const auto& [id, cs] : s0->csys)
                if (!dependent.count(id) && ae.find(id)) st->datumCsys[id] = cs;
            for (const auto& [id, pt] : s0->points)
                if (!dependent.count(id) && ae.find(id)) st->datumPoints[id] = pt;
            for (const auto& [id, se] : s0->sketches) {
                const doc::FeaturePtr f = ae.find(id);
                if (dependent.count(id) || !f || (!f->sketchData() && !se.space)) continue;
                st->datumSketches[id] = detail::datumSketchOf(*f, se);
            }
        }
        assembly_hook::solveMates(k_, d.active(), res.variables, documentUnits(d), *st);
        assembly_hook::evaluateInstancePatterns(k_, d.active(), res.variables, documentUnits(d), *st);
        for (auto& e : st->instances) {
            if (!e.mirrored || e.pattern.empty()) continue;
            for (const auto& v : d.elements()) {
                if (!v.mirrorOf() || v.mirrorOf()->value("element", std::string()) != e.element) continue;
                const std::string vf = v.mirrorOf()->value("file", std::string());
                if (vf.empty() ? !e.file.empty() : linkKey(links, selfPath, vf) != e.file) continue;
                e.element = v.id();
                e.file.clear();
                break;
            }
        }
        assembly_hook::solveMatesOnPatternChildren(k_, d.active(), res.variables, documentUnits(d), *st);
        if (d.active().explodedActive() && !nested)
            explodedSolved = assembly_hook::explodedSolve(k_, d.active(), res.variables, documentUnits(d), *st, explodedAuto, explodedSuppressed);
        res.assembly = st;
    }
    StatePtr state = init;
    uint64_t key = initialKey();
    if (res.assembly) {
        auto v = std::make_shared<PartState>(*init);
        uint64_t h = initialKey();
        for (const auto& e : res.assembly->instances) {
            if (!e.state || e.suppressed || e.error) continue;
            appendInstanceState(k_, *v, e.path, *e.state, e.world);
            v->assemblyParts.push_back({e.path, e.world, e.state, e.element, e.file});
            h = detail::instanceKey(h, e.path, e.stateKey, e.world);
        }
        state = v;
        res.initial = v;
        res.final = v;
        key = h;
    }
    if (!d.active().isAssembly() && d.active().context()) {
        const doc::Element& P = d.active();
        const doc::PartContext& pc = *P.context();
        const int ai = d.elementIndex(pc.assembly());
        const doc::Element* A = ai >= 0 && d.elements()[size_t(ai)].isAssembly() ? &d.elements()[size_t(ai)] : nullptr;
        const doc::Instance* ctxIn = A ? detail::contextInstance(d, P, pc.instance()) : nullptr;
        const bool detached = pc.detached() && pc.frozen();
        if (detached || (ctxIn && ctxIn->refElement() == P.id() && ctxIn->refFile().empty())) {
            auto ci = std::make_shared<PartState>(*init);
            uint64_t h = initialKey();
            const std::vector<std::string> used = usedContextPaths(P);
            const auto isUsed = [&](const std::string& p) { return std::find(used.begin(), used.end(), p) != used.end(); };
            if (!pc.frozen() && contextDependsOn(d, P.id(), P.id())) {
                ci->contextError = Error("REGEN_CONTEXT_CYCLE");
                h = construe::hashCombine(h, uint64_t(0xC1C1Eull));
            } else {
                std::map<std::string, Motion3> solved;
                if (!pc.frozen() && !A->mates().empty() &&
                    std::find(contextSolving_.begin(), contextSolving_.end(), A->id()) == contextSolving_.end()) {
                    contextSolving_.push_back(A->id());
                    struct PopSolving {
                        std::vector<std::string>& v;
                        ~PopSolving() { v.pop_back(); }
                    } popSolving{contextSolving_};
                    const expr::VariableTable av = documentVariables(d, links, selfPath);
                    const auto sa = nestedAssembly(d, *A, selfPath, revision, cancel, links, av, {}, {});
                    if (!sa) return std::nullopt;
                    for (const auto& e : (*sa)->instances)
                        if (e.depth == 0 && !e.error) solved[e.path] = e.world;
                }
                const auto placeOf = [&](const doc::Instance& in) {
                    const auto it = solved.find(in.id());
                    return it != solved.end() ? it->second : motionOf(in.position(), in.rotation());
                };
                const Motion3 mc = ctxIn ? placeOf(*ctxIn) : Motion3{};
                const Motion3 inv{mc.R.transpose(), -(mc.R.transpose() * mc.t)};
                auto ctx = std::make_shared<PartState>();
                auto add = [&](const std::string& path, const doc::Document& pd, const Motion3& M,
                               const expr::VariableTable* vars = nullptr) -> bool {
                    auto pr = regenerate(pd, revision, cancel, false, links, selfPath, vars);
                    if (!pr) return false;
                    appendInstanceState(k_, *ctx, path, *pr->final, M);
                    if (isUsed(path)) {
                        h = detail::instanceKey(h, path, pr->finalKey, M);
                    }
                    return true;
                };
                if (pc.frozen()) {
                    int n = 0;
                    std::optional<doc::Document> pd;
                    for (const auto& fi : *pc.frozen()) {
                        if (!pd) pd = d, pd->elements().emplace_back();
                        doc::Element E = doc::elementFromJsonValue(fi.element);
                        E.id() = "~frozen" + std::to_string(n++);
                        E.context().reset();
                        pd->elements().back() = std::move(E);
                        pd->activeElement() = pd->elements().back().id();
                        std::optional<expr::VariableTable> fiVars;
                        if (!fi.variantRows.empty() || !fi.overrides.empty()) {
                            doc::Document vd = *pd;
                            doc::Element holder;
                            holder.id() = "~frozenAssembly";
                            holder.kind() = "assembly";
                            doc::Instance in;
                            in.id() = in.name() = "~frozenInstance";
                            in.refElement() = pd->activeElement();
                            in.variantRows() = fi.variantRows;
                            in.overrides() = fi.overrides;
                            holder.instances().push_back(std::move(in));
                            vd.elements().push_back(std::move(holder));
                            fiVars = instanceVariableTable(documentVariables(vd, links, selfPath), "~frozenInstance", *pd, true);
                        }
                        if (!add(fi.instance, *pd, motionOf(fi.position, fi.rotation), fiVars ? &*fiVars : nullptr)) return std::nullopt;
                    }
                } else {
                    contextBuilding_.push_back(P.id());
                    struct Pop {
                        std::vector<std::string>& v;
                        ~Pop() { v.pop_back(); }
                    } pop{contextBuilding_};
                    std::optional<expr::VariableTable> docVars;
                    std::optional<std::map<std::string, std::string>> quals;
                    for (const auto& in : A->instances()) {
                        if (in.id() == pc.instance() || in.refElement() == P.id() || !in.refFile().empty() || in.suppressed()) continue;
                        if (std::find(contextBuilding_.begin(), contextBuilding_.end(), in.refElement()) != contextBuilding_.end()) continue;
                        const int ei = d.elementIndex(in.refElement());
                        if (ei < 0) continue;
                        if (contextDependsOn(d, in.refElement(), P.id())) continue;
                        if (instanceVariablesError(in, d)) continue;
                        if (!docVars) docVars = documentVariables(d, links, selfPath);
                        if (!quals) quals = instanceQualifiers(d);
                        const auto q = quals->find(in.id());
                        if (d.elements()[size_t(ei)].isAssembly()) {
                            std::function<bool(const std::string&, int)> holdsBuilding = [&](const std::string& id, int depth) {
                                const int xi = d.elementIndex(id);
                                if (xi < 0 || depth > 64) return false;
                                for (const auto& x : d.elements()[size_t(xi)].instances()) {
                                    if (!x.refFile().empty() || x.suppressed()) continue;
                                    if (std::find(contextBuilding_.begin(), contextBuilding_.end(), x.refElement()) != contextBuilding_.end()) return true;
                                    if (holdsBuilding(x.refElement(), depth + 1)) return true;
                                }
                                return false;
                            };
                            if (holdsBuilding(in.refElement(), 0)) continue;
                            const expr::VariableTable sv =
                                subassemblyVariableTable(*docVars, q == quals->end() ? std::string() : q->second, d, true);
                            const auto sub = nestedAssembly(d, d.elements()[size_t(ei)], selfPath, revision, cancel, links, sv, {}, in.form());
                            if (!sub) return std::nullopt;
                            const Motion3 Mi = inv * placeOf(in);
                            for (const auto& e : (*sub)->instances) {
                                if (!e.state || e.suppressed || e.error || !e.file.empty() || e.element == P.id()) continue;
                                const std::string path = in.id() + "/" + e.path;
                                const Motion3 M = Mi * e.world;
                                appendInstanceState(k_, *ctx, path, *e.state, M);
                                if (isUsed(in.id())) h = detail::instanceKey(h, path, e.stateKey, M);
                            }
                            continue;
                        }
                        const expr::VariableTable instVars =
                            instanceVariableTable(*docVars, q == quals->end() ? std::string() : q->second, d, true);
                        doc::Document pd = d;
                        pd.activeElement() = in.refElement();
                        if (!add(in.id(), pd, inv * placeOf(in), &instVars)) return std::nullopt;
                    }
                }
                ci->context = ctx;
            }
            init = ci;
            res.initial = ci;
            state = ci;
            key = construe::hashCombine(key, h);
        }
    }
    prefetchFeatures(d, state, key, res.variables, cancel);
    const doc::Element& el = d.active();
    if (el.mirrorOf() && !el.isAssembly()) {
        const std::string src = el.mirrorOf()->value("element", std::string()), file = el.mirrorOf()->value("file", std::string());
        const doc::Document* S = &d;
        std::string sPath = selfPath;
        if (!file.empty()) {
            S = nullptr;
            sPath = linkKey(links, selfPath, file);
            if (links)
                if (auto it = links->find(sPath); it != links->end() && it->second.doc) S = static_cast<const doc::Document*>(it->second.doc);
        }
        const int si = S ? S->elementIndex(src) : -1;
        if (si >= 0 && S->elements()[size_t(si)].kind() == "part" && !S->elements()[size_t(si)].mirrorOf()) {
            doc::Document sd = *S;
            sd.activeElement() = src;
            auto sr = regenerate(sd, revision, cancel, false, links, sPath);
            if (!sr) return std::nullopt;
            if (sr->final) {
                BBox3 bb;
                bb.setEmpty();
                for (const auto& b : sr->final->bodies) bb.extend(kernel::measure(k_).bbox(b.shape));
                const double c = bb.isEmpty() ? 0.0 : 0.5 * (bb.min().x() + bb.max().x());
                if (auto ms = mirroredState(k_, *sr->final, 0, c, el.id())) {
                    state = ms;
                    key = construe::hashCombine(construe::hashCombine(construe::hashCombine(sr->finalKey, std::string_view("mirrorOf")), el.id()), c);
                }
            }
        }
    }
    if (!el.isAssembly() && !el.features().empty() && el.features().front()->type() == doc::FeatureType::Derive && !el.features().front()->suppressed() &&
        el.rollback().kind != doc::Rollback::Kind::Start) {
        const Json& dd = el.features().front()->pattern()->def();
        const std::string src = dd.value("element", std::string()), bodyId = dd.value("body", std::string());
        const int si = d.elementIndex(src);
        if (si >= 0 && src != el.id() && d.elements()[size_t(si)].kind() == "part") {
            doc::Document sd = d;
            sd.activeElement() = src;
            auto sr = regenerate(sd, revision, cancel, false, links, selfPath);
            if (!sr) return std::nullopt;
            if (sr->final)
                for (const auto& b : sr->final->bodies)
                    if (b.id == bodyId) {
                        auto ds = std::make_shared<PartState>(*state);
                        ds->bodies.push_back(b);
                        detail::rename(k_, *ds);
                        state = ds;
                        key = construe::hashCombine(construe::hashCombine(construe::hashCombine(sr->finalKey, std::string_view("derive")), el.id()), bodyId);
                        break;
                    }
        }
    }
    bool passed = el.rollback().kind == doc::Rollback::Kind::Start;
    expr::VariableTable fieldVars = res.variables;
    const expr::DocumentUnits fieldUnits = documentUnits(d);
    const std::set<std::string> inactive = res.assembly && el.isAssembly() ? inactiveObjects(el, *res.assembly) : std::set<std::string>{};
    for (size_t i = 0; i < el.features().size(); ++i) {
        const doc::Feature& f = *el.features()[i];
        FeatureResult fr;
        if (passed) {
            fr.status = FeatureStatus::RolledBack;
            res.featureStatus[f.id()] = fr;
            continue;
        }
        if (f.suppressed() || inactive.count(f.id())) {
            fr.status = FeatureStatus::Suppressed;
        } else {
            if (cancelled(cancel)) return std::nullopt;
            const uint64_t k = evaluatorKey(d, f, key, fieldVars);
            EvalPtr r = cacheGet(k);
            if (!r) {
                bool wasCancelled = false;
                const auto t0 = std::chrono::steady_clock::now();
                r = evaluate(d, f, static_cast<int>(i), state, fieldVars, cancel, wasCancelled);
                if (wasCancelled) return std::nullopt;
                ++evaluations_;
                if (countStats) {
                    ++stats_[f.id()];
                    timings_[f.id()] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                }
                cachePut(k, r);
            }
            fr.status = r->status;
            fr.messages = r->messages;
            state = r->stateOut;
            key = k;
        }
        if (f.type() == doc::FeatureType::Sketch) {
            const sketch::SketchResult* solved = nullptr;
            if (!f.suppressed() && state)
                if (auto it = state->sketches.find(f.id()); it != state->sketches.end()) solved = &it->second.result;
            auto names = dimensionNames(f, fieldVars, fieldUnits, solved);
            if (!names.empty()) {
                for (auto& w : appendDimensionNames(fieldVars, names)) fr.messages.push_back({false, w});
                res.dimensionNames[f.id()] = std::move(names);
            }
        }
        res.featureStatus[f.id()] = fr;
        res.after[f.id()] = state;
        if (el.rollback().kind == doc::Rollback::Kind::After && el.rollback().feature == f.id()) passed = true;
    }
    for (const auto& [sketch, paths] : pathCurves(el))
        if (auto it = res.featureStatus.find(sketch); it != res.featureStatus.end()) dropPathCurves(it->second, paths);
    res.final = state;
    res.finalKey = key;
    if (el.elastic() && res.final) {
        if (auto e = elasticOf(d, el, res.variables)) {
            auto s = std::make_shared<PartState>(*res.final);
            s->elastic = std::make_shared<const ElasticEntry>(std::move(*e));
            res.final = s;
            std::string bytes = el.elastic()->dump() + (el.material() ? el.material()->dump() : std::string());
            for (const auto& v : res.variables.entries) {
                if (v.value) bytes += '\x1F' + v.name + "=" + std::to_string(v.value->value);
            }
            res.finalKey = construe::hashCombine(res.finalKey, hash64(bytes));
        }
    }
    const AssemblyPtr beforeFeatures = res.assembly;
    if (res.assembly) res.assembly = assemblyWithFeatures(res.assembly, *res.final, res.finalKey);
    if (res.assembly)
        if (auto own = ownAssemblyDatums(el, *res.final); !own.empty()) {
            auto a = std::make_shared<AssemblyState>(*res.assembly);
            a->datums.insert(a->datums.begin(), std::make_move_iterator(own.begin()), std::make_move_iterator(own.end()));
            res.assembly = a;
        }
    if (res.assembly && el.isAssembly())
        res.assembly = withLateMates(k_, el, res.variables, documentUnits(d), res.assembly, beforeFeatures, *res.final);
    if (res.assembly && !res.final->connections.empty()) {
        auto a = std::make_shared<AssemblyState>(*res.assembly);
        std::map<std::string, std::pair<StatePtr, uint64_t>> placed;
        for (const auto& f : el.features()) {
            auto it = res.final->connections.find(f->id());
            if (it == res.final->connections.end()) continue;
            for (const auto& p : it->second["parts"]) {
                const doc::LibraryPart* lp = d.libraryPart(p["library"].get<std::string>());
                if (!lp) continue;
                InstanceEntry e;
                e.instance = p["output"].get<std::string>();
                e.path = f->id() + "/" + e.instance;
                e.name = p["title"].get<std::string>() + " " + p["row"].get<std::string>();
                e.element = libraryCopyElement(*lp);
                e.file = linkKey(links, selfPath, doc::libraryRef(lp->id));
                e.kind = "part";
                e.depth = 1;
                e.fixed = true;
                e.connection = f->id();
                const auto& w = p["world"];
                for (int i = 0; i < 9; ++i) e.world.R(i / 3, i % 3) = w[size_t(i)].get<double>();
                for (int i = 0; i < 3; ++i) e.world.t[i] = w[size_t(9 + i)].get<double>();
                const std::string row = p["row"].get<std::string>();
                std::vector<std::pair<std::string, std::string>> vars;
                if (p.contains("vars"))
                    for (auto vit = p["vars"].begin(); vit != p["vars"].end(); ++vit) vars.emplace_back(vit.key(), vit.value().get<std::string>());
                std::string key = lp->id + "#" + row;
                for (const auto& [name, text] : vars) key += "#" + name + "=" + text;
                std::vector<std::shared_ptr<doc::Feature>> partCuts;
                std::string cutsKey;
                for (const auto& cj : it->second["cuts"]) {
                    if (!cj.contains("partOutput") || cj["partOutput"] != p["output"]) continue;
                    auto cf = std::make_shared<doc::Feature>();
                    cf->type() = doc::FeatureType::ConnectionCut;
                    cf->name() = cj["title"].get<std::string>();
                    doc::PatternData pdata;
                    pdata.def() = Json::object();
                    pdata.def()["output"] = cj["output"];
                    pdata.def()["title"] = cj["title"];
                    pdata.def()["frame"] = cj["frame"];
                    for (auto t = cj["tool"].begin(); t != cj["tool"].end(); ++t) pdata.def()[t.key()] = t.value();
                    if (cj.contains("fit")) pdata.def()["fit"] = cj["fit"];
                    cf->data() = std::move(pdata);
                    cutsKey += "|" + cj["frame"].dump() + cj["tool"].dump();
                    partCuts.push_back(std::move(cf));
                }
                key += cutsKey;
                auto pit = placed.find(key);
                if (pit == placed.end()) {
                    doc::Document pd = *lp->document;
                    for (auto& vt : pd.variantTables())
                        if (vt.id == lp->sizesTable) vt.active = row;
                    for (const auto& [name, text] : vars)
                        for (auto& v : pd.variables())
                            if (v.name == name) v.expr = text;
                    pd.activeElement() = e.element;
                    if (const int ei = pd.elementIndex(e.element); ei >= 0)
                        for (auto& cf : partCuts) {
                            cf->id() = doc::allocate(pd, doc::IdKind::Feature);
                            pd.elements()[size_t(ei)].features().push_back(cf);
                        }
                    auto pr = regenerate(pd, revision, cancel, false);
                    if (!pr) return std::nullopt;
                    pit = placed.emplace(key, std::make_pair(pr->final, pr->finalKey)).first;
                }
                e.state = pit->second.first;
                e.stateKey = pit->second.second;
                a->instances.push_back(std::move(e));
            }
        }
        res.assembly = a;
    }
    if (res.assembly && !res.final->frames.empty()) {
        auto a = std::make_shared<AssemblyState>(*res.assembly);
        for (const auto& f : el.features()) {
            auto it = res.final->frames.find(f->id());
            if (it == res.final->frames.end()) continue;
            std::map<std::string, const Json*> recs;
            for (const auto& m : it->second.report["members"]) recs[m["id"].get<std::string>()] = &m;
            if (it->second.report.contains("plates"))
                for (const auto& m : it->second.report["plates"]) recs[m["id"].get<std::string>()] = &m;
            for (const auto& [mid, ms] : it->second.members) {
                const Json& m = *recs.at(mid);
                const bool plate = m.contains("kind");
                const doc::LibraryPart* lp = m.contains("library") ? d.libraryPart(m["library"].get<std::string>()) : nullptr;
                if (!lp && !plate) continue;
                InstanceEntry e;
                e.instance = mid;
                e.path = f->id() + "/" + mid;
                if (plate) {
                    char t[48];
                    std::snprintf(t, sizeof(t), "%.6g", m["thickness"].get<double>());
                    e.name = doc::nameBase("framePlate") + t;
                } else {
                    e.name = m["title"].get<std::string>() + " " + m["row"].get<std::string>();
                }
                e.element = m.value("element", std::string());
                e.file = lp ? linkKey(links, selfPath, doc::libraryRef(lp->id)) : std::string();
                e.kind = "part";
                e.depth = 1;
                e.fixed = true;
                e.frame = f->id();
                const auto& w = m["world"];
                for (int i = 0; i < 9; ++i) e.world.R(i / 3, i % 3) = w[size_t(i)].get<double>();
                for (int i = 0; i < 3; ++i) e.world.t[i] = w[size_t(9 + i)].get<double>();
                e.state = ms;
                e.stateKey = construe::hashCombine(res.finalKey, std::string_view(e.path));
                a->instances.push_back(std::move(e));
            }
        }
        res.assembly = a;
    }
    if (res.assembly && !res.final->drives.empty()) {
        auto a = std::make_shared<AssemblyState>(*res.assembly);
        std::map<std::string, std::pair<StatePtr, uint64_t>> linkStates;
        for (const auto& f : el.features()) {
            auto it = res.final->drives.find(f->id());
            if (it == res.final->drives.end()) continue;
            const DriveEntry& de = it->second;
            if (de.body) {
                InstanceEntry e;
                e.instance = "body";
                e.path = f->id() + "/body";
                e.name = f->name();
                e.kind = "part";
                e.depth = 1;
                e.fixed = true;
                e.drive = f->id();
                e.state = de.body;
                e.stateKey = construe::hashCombine(res.finalKey, std::string_view(e.path));
                a->instances.push_back(std::move(e));
            }
            for (const auto& l : de.linkPlaces) {
                const bool lib = l.file.rfind("library:", 0) == 0;
                const doc::LibraryPart* lp = lib ? d.libraryPart(l.file.substr(8)) : nullptr;
                if ((lib && !lp) || (!lib && !l.file.empty())) continue;
                const std::string key = l.file + "#" + l.element;
                auto pit = linkStates.find(key);
                if (pit == linkStates.end()) {
                    doc::Document pd = lp ? *lp->document : d;
                    if (pd.elementIndex(l.element) < 0) continue;
                    pd.activeElement() = l.element;
                    auto pr = regenerate(pd, revision, cancel, false);
                    if (!pr) return std::nullopt;
                    pit = linkStates.emplace(key, std::make_pair(pr->final, pr->finalKey)).first;
                }
                InstanceEntry e;
                e.instance = l.id;
                e.path = f->id() + "/" + l.id;
                e.name = f->name() + " " + l.id;
                e.element = l.element;
                e.file = lp ? linkKey(links, selfPath, doc::libraryRef(lp->id)) : std::string();
                e.kind = "part";
                e.depth = 1;
                e.fixed = true;
                e.drive = f->id();
                e.world = l.world;
                e.state = pit->second.first;
                e.stateKey = pit->second.second;
                a->instances.push_back(std::move(e));
            }
        }
        res.assembly = a;
    }
    if (res.assembly && explodedSolved) res.assembly = assembly_hook::applyExploded(k_, d.active(), *res.assembly, *explodedSolved, explodedAuto, explodedSuppressed);
    if (el.isDrawing() && !drawingModels(d, res, revision, cancel, links, selfPath)) return std::nullopt;
    if (el.isSpecification())
        if (const int ai = d.elementIndex(el.specAssembly()); ai >= 0 && d.elements()[size_t(ai)].isAssembly()) {
            doc::Document pd = d;
            pd.activeElement() = el.specAssembly();
            auto pr = regenerate(pd, revision, cancel, false, links, selfPath);
            if (!pr) return std::nullopt;
            res.specAssembly = pr->final;
        }
    return res;
}

void RegenEngine::prefetchFeatures(const doc::Document& d, const StatePtr& init, uint64_t initKey, const expr::VariableTable& vars,
                                   const Cancel* cancel) {
    const doc::Element& el = d.active();
    if (parent_ || subContext().stage || el.isAssembly() || el.rollback().kind == doc::Rollback::Kind::Start) return;
    const size_t threads = size_t(regenThreads());
    if (threads <= 1 || !init) return;
    const expr::DocumentUnits units = documentUnits(d);
    expr::VariableTable fv = vars;
    StatePtr state = init;
    uint64_t key = initKey;
    bool missed = false;
    struct Task {
        size_t index;
        expr::VariableTable vars;
        EvalPtr result;
        SubStage stage;
    };
    std::vector<Task> wave1, wave2;
    for (size_t i = 0; i < el.features().size(); ++i) {
        const doc::Feature& f = *el.features()[i];
        if (!f.suppressed()) {
            const uint64_t k = evaluatorKey(d, f, key, fv);
            if (!missed) {
                auto it = index_.find(k);
                if (it != index_.end() && it->second->second && it->second->second->stateOut) state = it->second->second->stateOut;
                else missed = true;
            }
            if (missed) {
                if (f.type() == doc::FeatureType::Sketch || f.refGeom()) wave1.push_back(Task{i, fv, nullptr, {}});
                else if (f.extrude() || f.type() == doc::FeatureType::Pattern || f.type() == doc::FeatureType::Mirror) wave2.push_back(Task{i, fv, nullptr, {}});
            }
            key = k;
        }
        if (f.type() == doc::FeatureType::Sketch) {
            const sketch::SketchResult* solved = nullptr;
            if (!missed && !f.suppressed() && state)
                if (auto it = state->sketches.find(f.id()); it != state->sketches.end()) solved = &it->second.result;
            auto names = dimensionNames(f, fv, units, solved);
            if (!names.empty()) appendDimensionNames(fv, names);
        }
        if (el.rollback().kind == doc::Rollback::Kind::After && el.rollback().feature == f.id()) break;
    }
    if (wave1.size() + wave2.size() < 2) return;
    auto run = [&](std::vector<Task>& tasks, const StatePtr& base) {
        if (tasks.empty()) return;
        std::atomic<size_t> next{0};
        auto work = [&] {
            for (size_t t = next++; t < tasks.size(); t = next++) {
                if (cancelled(cancel)) return;
                Task& task = tasks[t];
                const SubScope scope(SubContext{nullptr, &sub_, &task.stage, true});
                try {
                    bool stopped = false;
                    task.result = evaluateFeature(d, *el.features()[task.index], int(task.index), base, task.vars, cancel, stopped);
                    if (stopped) task.result = nullptr;
                } catch (...) {
                    task.result = nullptr;
                }
            }
        };
        std::vector<WorkerThread> pool;
        for (size_t t = 1; t < std::min(threads, tasks.size()); ++t) pool.emplace_back(work);
        work();
        for (auto& t : pool) t.join();
    };
    ++featurePasses_;
    featureThreadsMax_ = std::max(featureThreadsMax_, int(std::min(threads, std::max(wave1.size(), wave2.size()))));
    run(wave1, state);
    auto next = std::make_shared<PartState>(*state);
    for (const Task& t : wave1) {
        if (!t.result || !t.result->stateOut) continue;
        const std::string& id = el.features()[t.index]->id();
        const PartState& o = *t.result->stateOut;
        if (auto it = o.sketches.find(id); it != o.sketches.end()) next->sketches[id] = it->second;
        if (auto it = o.planes.find(id); it != o.planes.end()) next->planes[id] = it->second;
        if (auto it = o.axes.find(id); it != o.axes.end()) next->axes[id] = it->second;
        if (auto it = o.csys.find(id); it != o.csys.end()) next->csys[id] = it->second;
        if (auto it = o.points.find(id); it != o.points.end()) next->points[id] = it->second;
    }
    run(wave2, next);
    std::vector<Task*> all;
    for (auto& t : wave1) all.push_back(&t);
    for (auto& t : wave2) all.push_back(&t);
    std::stable_sort(all.begin(), all.end(), [](const Task* a, const Task* b) { return a->index < b->index; });
    for (Task* t : all) {
        for (auto& [k, v] : t->stage.entries)
            if (!sub_.peek(k)) sub_.put(k, std::move(v));
        for (const auto& [kind, n] : t->stage.computed) sub_.computed[kind] += n;
        sub_.hits += t->stage.hits;
    }
}

namespace {

constexpr double ELASTIC_STATE_ROUND = 1e-4;

const doc::Instance* findInstance(const doc::Element& a, const std::string& id) {
    for (const auto& i : a.instances())
        if (i.id() == id) return &i;
    return nullptr;
}

const doc::Document* insertedDocument(const doc::Document& d, const doc::Instance& in) {
    if (in.refFile().empty()) return &d;
    if (doc::isLibraryRef(in.refFile())) {
        const doc::LibraryPart* lp = d.libraryPart(doc::libraryRefId(in.refFile()));
        return lp && lp->document ? lp->document.get() : nullptr;
    }
    return nullptr;
}

std::optional<std::pair<std::string, bool>> stateVariable(const doc::Document& d, const doc::Instance& in) {
    const doc::Document* pd = insertedDocument(d, in);
    if (!pd) return std::nullopt;
    const int ei = pd->elementIndex(in.refElement());
    if (ei < 0) return std::nullopt;
    const doc::Element& el = pd->elements()[size_t(ei)];
    if (!el.elastic()) return std::nullopt;
    const std::string name = el.elastic()->value("state", std::string());
    const auto kind = elastic::kindOf(el.elastic()->value("kind", std::string())).value_or(elastic::Kind::Compression);
    for (const auto& v : pd->variables())
        if (v.name == name) return std::make_pair(v.id, elastic::angular(kind));
    return std::nullopt;
}

std::string refInstance(const std::string& ref) {
    const size_t s = ref.find('/');
    return s == std::string::npos ? std::string() : ref.substr(0, s);
}

std::string number(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.4f", v);
    return buf;
}

}

std::optional<PartResult> RegenEngine::regenerateFlex(const doc::Document& d, uint64_t revision, const Cancel* cancel,
                                                      bool countStats, const LinkMap* links, const std::string& selfPath,
                                                      const expr::VariableTable* vars) {
    struct Guard {
        bool& f;
        ~Guard() { f = false; }
    } guard{flexPass_};
    flexPass_ = true;
    const doc::Element& A = d.active();
    std::set<std::string> flexIds;
    for (const auto& in : A.instances())
        if (in.flex() && !in.suppressed()) flexIds.insert(in.id());
    doc::Document d1 = d;
    for (auto& in : d1.elements()[size_t(d1.elementIndex(A.id()))].instances())
        if (flexIds.count(in.id())) in.suppressed() = true;
    auto r1 = regenerate(d1, revision, cancel, countStats, links, selfPath, vars);
    if (!r1 || !r1->assembly) return r1;
    std::map<std::string, Error> errors;
    std::map<std::string, double> values;
    const expr::DocumentUnits units = documentUnits(d);
    for (const auto& in : A.instances()) {
        if (!flexIds.count(in.id())) continue;
        const Json& f = *in.flex();
        const auto sv = stateVariable(d, in);
        if (!sv) {
            errors.emplace(in.id(), Error("ASM_FLEX_NOT_ELASTIC").with("instance", in.id()));
            continue;
        }
        if (f.contains("fixed")) {
            auto q = expr::evaluateField(f["fixed"].get<std::string>(), sv->second ? expr::ANGLE : expr::LENGTH, r1->variables.env(), units);
            if (q) values[in.id()] = q->value;
            else errors.emplace(in.id(), Error("ASM_FLEX_VALUE").with("instance", in.id()).with("code", q.error().code));
            continue;
        }
        if (!f.contains("measure")) continue;
        const Json& m = f["measure"];
        const std::string a = m.value("a", std::string()), b = m.value("b", std::string());
        bool cycle = false;
        std::vector<std::string> through;
        for (const std::string& ref : {a, b}) {
            const std::string x = refInstance(ref);
            if (x.empty()) continue;
            if (flexIds.count(x)) {
                cycle = true, through = {in.id(), x};
                break;
            }
            const doc::Instance* xi = findInstance(A, x);
            if (!xi || xi->fixed()) continue;
            bool own = false, viaFlex = true;
            for (const auto& mt : A.mates()) {
                bool touches = false, flexSide = false;
                for (const auto& r : mt.refs()) {
                    const std::string y = refInstance(r);
                    touches = touches || y == x;
                    flexSide = flexSide || flexIds.count(y);
                }
                if (!touches) continue;
                own = true;
                viaFlex = viaFlex && flexSide;
            }
            if (own && viaFlex) {
                cycle = true, through = {in.id(), x};
                break;
            }
        }
        if (cycle) {
            errors.emplace(in.id(), Error("ASM_FLEX_CYCLE").with("instances", through));
            continue;
        }
        if (auto v = assembly_hook::flexMeasure(k_, *r1->assembly, a, b, m.value("kind", std::string("distance"))))
            values[in.id()] = *v;
        else
            errors.emplace(in.id(), Error("ASM_FLEX_MEASURE").with("instance", in.id()));
    }
    doc::Document d2 = d;
    doc::Element& A2 = d2.elements()[size_t(d2.elementIndex(A.id()))];
    std::map<std::string, const InstanceEntry*> placed;
    for (const auto& e : r1->assembly->instances)
        if (e.depth == 0) placed[e.instance] = &e;
    for (auto& in : A2.instances()) {
        if (flexIds.count(in.id())) {
            in.flex().reset();
            auto it = values.find(in.id());
            const auto sv = stateVariable(d, in);
            if (it == values.end() || !sv) continue;
            const double rounded = std::round(it->second / ELASTIC_STATE_ROUND) * ELASTIC_STATE_ROUND;
            std::erase_if(in.overrides(), [&](const doc::Instance::Override& o) { return o.variable == sv->first; });
            in.overrides().push_back({sv->first, number(rounded) + (sv->second ? " rad" : " mm")});
        } else if (auto p = placed.find(in.id()); p != placed.end() && !in.suppressed() && !p->second->error) {
            const Motion3& w = p->second->world;
            const Eigen::Quaterniond q(w.R);
            in.position() = {w.t.x(), w.t.y(), w.t.z()};
            in.rotation() = {q.w(), q.x(), q.y(), q.z()};
            in.fixed() = true;
        }
    }
    auto r2 = regenerate(d2, revision, cancel, countStats, links, selfPath, vars);
    if (!r2 || !r2->assembly) return r2;
    auto st = std::make_shared<AssemblyState>(*r2->assembly);
    for (auto& e : st->instances) {
        if (e.depth != 0) continue;
        const doc::Instance* in = findInstance(A, e.instance);
        if (!in) continue;
        e.fixed = in->fixed();
        if (!flexIds.count(e.instance)) {
            if (auto p = placed.find(e.instance); p != placed.end()) e.freeDof = p->second->freeDof;
            continue;
        }
        if (auto er = errors.find(e.instance); er != errors.end()) {
            e.error = er->second;
            continue;
        }
        if (e.state && e.state->elastic && e.state->elastic->current && e.state->elastic->current->beyond && e.state->elastic->spring)
            e.warning = Error("ASM_FLEX_LIMIT")
                            .with("instance", e.instance)
                            .with("value", e.state->elastic->current->value)
                            .with("limit", e.state->elastic->spring->limitValue);
    }
    r2->assembly = st;
    return r2;
}

}
