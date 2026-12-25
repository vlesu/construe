// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_analysis/analysis.h"
#include "api_analysis/analysis_internal.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "regen/elastic_part.h"
#include "regen/part_queries.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <variant>

namespace construe::api_analysis {

namespace {

using namespace detail;

constexpr const char* THEME = "analysis";

struct Run {
    bool running = false;
    std::string stage;
    double progress = 0;
    std::shared_ptr<Cancel> cancel;
    uint64_t key = 0;
    std::optional<Error> error;
};

struct AnalysisData {
    std::mutex mu;
    std::condition_variable cv;
    std::map<std::string, Run> runs;
    std::map<std::string, StoredPtr> latest;
    std::map<uint64_t, StoredPtr> byKey;
    int pending = 0;
    std::shared_ptr<const doc::Document> memoDoc;
    std::map<std::string, Result<uint64_t>> memo;
    int directMaxDof = -1, maxIterations = -1;
    std::function<void(std::function<void(const Cancel*)>)> enqueue;
};

struct AnalysisSlot : api::ThemeData {
    std::shared_ptr<AnalysisData> d = std::make_shared<AnalysisData>();
    bool owner = true;
    void sessionClosing() override {
        if (!owner) return;
        std::lock_guard lk(d->mu);
        d->enqueue = nullptr;
        for (auto& [id, r] : d->runs)
            if (r.cancel) r.cancel->requested = true;
    }
};

AnalysisSlot& slot(api::Session& s) {
    auto& sl = static_cast<AnalysisSlot&>(api::ThemeHost(s).themeData(THEME, [] { return std::make_unique<AnalysisSlot>(); }));
    std::lock_guard lk(sl.d->mu);
    if (sl.owner && !sl.d->enqueue)
        sl.d->enqueue = [ps = &s](std::function<void(const Cancel*)> job) { api::ThemeHost(*ps).runInBackground(std::move(job)); };
    return sl;
}

AnalysisData& data(api::Session& s) { return *slot(s).d; }

Error schemaError(const Error& e) {
    if (e.code != "DOC_SCHEMA" && e.code != "DOC_DUPLICATE_ID" && e.code != "DOC_ID_COUNTER") return e;
    return api::invalidDefinition(e.stringParam("detail") ? *e.stringParam("detail") : e.code, e.path.value_or(""));
}

Status checkValues(const doc::Document& d, const Json& st, api::ThemeHost& host) {
    const auto vars = regen::documentVariables(d, &host.links(), host.selfPath());
    const auto units = regen::documentUnits(d);
    constexpr expr::Dim TORQUE{2, 0, 1, -2};
    auto check = [&](const Json& v, expr::Dim dim, const std::string& field) -> Status {
        if (!v.is_string()) return okStatus();
        auto q = expr::evaluateField(v.get<std::string>(), expr::Expected(dim), vars.env(), units);
        if (!q) return Error("STUDY_BAD_VALUE").with("field", field).with("cause", q.error().code);
        return okStatus();
    };
    const Json& m = st.value("mesh", Json::object());
    const std::string size = m.value("size", std::string());
    if (size != "coarse" && size != "medium" && size != "fine")
        if (auto s = check(m["size"], expr::LENGTH, "mesh/size"); !s) return s;
    if (m.contains("growth"))
        if (auto s = check(m["growth"], expr::DIMLESS, "mesh/growth"); !s) return s;
    if (m.contains("local"))
        for (size_t i = 0; i < m["local"].size(); ++i)
            if (auto s = check(m["local"][i]["size"], expr::LENGTH, "mesh/local/" + std::to_string(i) + "/size"); !s) return s;
    for (const auto& l : st.value("loads", Json::array())) {
        const std::string kind = l.value("kind", std::string()), at = "loads/" + l.value("id", std::string());
        const expr::Dim dim = kind == "pressure" ? expr::PRESSURE : kind == "torque" ? TORQUE : kind == "gravity" ? expr::DIMLESS : expr::FORCE;
        if (l.contains("value"))
            if (auto s = check(l["value"], dim, at + "/value"); !s) return s;
        if (l.contains("moment"))
            for (size_t i = 0; i < l["moment"].size(); ++i)
                if (auto s = check(l["moment"][i], TORQUE, at + "/moment"); !s) return s;
        if (l.contains("point") && l["point"].contains("xyz"))
            for (size_t i = 0; i < l["point"]["xyz"].size(); ++i)
                if (auto s = check(l["point"]["xyz"][i], expr::LENGTH, at + "/point"); !s) return s;
        if (l.contains("dir") && l["dir"].contains("vector"))
            for (size_t i = 0; i < l["dir"]["vector"].size(); ++i)
                if (auto s = check(l["dir"]["vector"][i], expr::DIMLESS, at + "/dir"); !s) return s;
    }
    const Json& c = st.value("contacts", Json::object());
    if (c.contains("tolerance"))
        if (auto s = check(c["tolerance"], expr::LENGTH, "contacts/tolerance"); !s) return s;
    if (st.contains("requiredSafety"))
        if (auto s = check(st["requiredSafety"], expr::DIMLESS, "requiredSafety"); !s) return s;
    return okStatus();
}

void fillIds(Json& st) {
    for (const auto& [list, prefix] : {std::pair<const char*, const char*>{"fixtures", "fx"}, {"loads", "ld"}}) {
        if (!st.contains(list) || !st[list].is_array()) continue;
        std::set<std::string> used;
        for (const auto& x : st[list])
            if (x.is_object() && x.contains("id") && x["id"].is_string()) used.insert(x["id"].get<std::string>());
        int k = 1;
        for (auto& x : st[list])
            if (x.is_object() && !x.contains("id")) {
                while (used.count(prefix + std::to_string(k))) ++k;
                x["id"] = prefix + std::to_string(k);
                used.insert(x["id"].get<std::string>());
            }
    }
}

Status validate(const doc::Document& nd, const Json& st, api::ThemeHost& host) {
    auto re = doc::parse(doc::serialize(nd));
    if (!re) return schemaError(re.error());
    return checkValues(nd, st, host);
}

StoredPtr resultOf(AnalysisData& a, const std::string& id) {
    const auto it = a.latest.find(id);
    return it == a.latest.end() ? nullptr : it->second;
}

}

Analysis::Analysis(Session& s) : s_(&s) {}

Analysis of(Session& s) { return Analysis(s); }

Result<std::string> Analysis::addStudy(const std::string& element, const Json& def) {
    api::ThemeHost host(*s_);
    if (auto st = host.checkNoDrag(); !st) return st.error();
    doc::Document nd = *host.document();
    const std::string eid = element.empty() ? host.activeElement() : element;
    const int ei = nd.elementIndex(eid);
    if (ei < 0) return api::notFound(eid);
    doc::Element& el = nd.elements()[size_t(ei)];
    if (el.kind() != "part" && el.kind() != "body" && el.kind() != "assembly") return api::notPart(eid);
    if (!def.is_object()) return api::invalidDefinition("definition must be an object");
    if (def.contains("id")) return api::invalidDefinition("id not allowed", "/id");
    Json st = def;
    if (!st.contains("name")) {
        std::set<std::string> names;
        for (const auto& x : el.studies()) names.insert(x.value("name", std::string()));
        int n = 1;
        while (names.count("Прочность " + std::to_string(n))) ++n;
        st["name"] = "Прочность " + std::to_string(n);
    }
    if (!st.contains("kind")) st["kind"] = "static";
    if (!st.contains("fixtures")) st["fixtures"] = Json::array();
    if (!st.contains("loads")) st["loads"] = Json::array();
    if (!st.contains("mesh")) st["mesh"] = Json{{"size", "medium"}};
    fillIds(st);
    const std::string id = doc::allocate(nd, doc::IdKind::Study);
    st["id"] = id;
    nd.elements()[size_t(ei)].studies().push_back(st);
    if (auto v = validate(nd, st, host); !v) return v.error();
    api::CommitOptions o;
    o.labelName = st["name"].get<std::string>();
    if (auto c = host.commit(std::move(nd), "undo.addStudy", o); !c) return c.error();
    return id;
}

Result<Json> Analysis::computeStiffness(const std::string& element) {
    api::ThemeHost host(*s_);
    if (auto st = host.checkNoDrag(); !st) return st.error();
    const auto d = host.document();
    const std::string eid = element.empty() ? host.activeElement() : element;
    const int ei = d->elementIndex(eid);
    if (ei < 0) return api::notFound(eid);
    const doc::Element& el = d->elements()[size_t(ei)];
    if (el.kind() != "part" && el.kind() != "body") return api::notPart(eid);
    const auto& field = el.elastic();
    if (!field || field->value("kind", std::string()) != "fea" || !field->contains("fea"))
        return Error("API_INVALID_ARGUMENT").with("name", std::string("elastic"));
    const Json& fea = (*field)["fea"];
    Json dir = Json::array();
    for (const auto& x : fea["direction"]) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.17g", x.get<double>());
        dir.push_back(std::string(buf));
    }
    doc::Document nd = *d;
    auto& studies = nd.elements()[size_t(ei)].studies();
    int at = -1;
    for (size_t i = 0; i < studies.size(); ++i)
        if (studies[i].value("name", std::string()) == STIFFNESS_STUDY_NAME) at = int(i);
    const std::string sid = at >= 0 ? studies[size_t(at)]["id"].get<std::string>() : doc::allocate(nd, doc::IdKind::Study);
    const Json study = {{"id", sid},
                        {"name", STIFFNESS_STUDY_NAME},
                        {"kind", "static"},
                        {"mesh", {{"size", "medium"}}},
                        {"fixtures", Json::array({{{"id", "fx1"}, {"kind", "fixed"}, {"refs", fea["fixed"]}}})},
                        {"loads", Json::array({{{"id", "ld1"}, {"kind", "force"}, {"refs", Json::array({fea["loaded"]})},
                                                {"value", std::to_string(int(STIFFNESS_FORCE_N)) + " N"},
                                                {"dir", {{"kind", "vector"}, {"vector", dir}}}}})}};
    auto in = buildInputOf(*s_, *d, el, study, sid, true);
    if (!in) return in.error();
    auto stored = solveInput(host.kernel(), std::move(*in), nullptr, [](const std::string&, double) {});
    if (!stored) return stored.error();
    const fea::Load& load = (*stored)->model.loads.at(0);
    const double force = load.force.norm();
    const Vec3 u = load.force / force;
    double sum = 0;
    int count = 0;
    for (const auto& w : load.where) {
        const auto& mesh = (*stored)->model.parts.at(size_t(w.part)).mesh;
        const auto& disp = (*stored)->solution.parts.at(size_t(w.part)).displacement;
        std::set<int> nodes;
        for (const auto& tri : mesh.boundary)
            if (std::find(w.faces.begin(), w.faces.end(), tri.face) != w.faces.end()) nodes.insert(tri.nodes.begin(), tri.nodes.end());
        for (int n : nodes) sum += disp.at(size_t(n)).dot(u), ++count;
    }
    const double deflection = count ? sum / count : 0;
    if (!(deflection > 0)) return Error("STUDY_BAD_LOAD").with("load", std::string("ld1"));
    const double stiffness = force / deflection;
    const double stressPerForce = (*stored)->solution.maxVonMises.value / force;
    if (at >= 0) studies[size_t(at)] = study;
    else studies.push_back(study);
    Json& f = (*nd.elements()[size_t(ei)].elastic())["fea"];
    f["stiffness"] = stiffness;
    f["stressPerForce"] = stressPerForce;
    f["key"] = regen::feaKey(nd, nd.elements()[size_t(ei)]);
    const std::string key = f["key"].get<std::string>();
    api::CommitOptions o;
    o.subject = eid;
    if (auto c = host.commit(std::move(nd), "undo.computeStiffness", o); !c) return c.error();
    {
        AnalysisData& a = data(*s_);
        std::lock_guard lk(a.mu);
        a.latest[sid] = *stored;
        a.byKey[(*stored)->key] = *stored;
        a.runs.erase(sid);
    }
    return Json{{"stiffness", stiffness}, {"stressPerForce", stressPerForce}, {"deflection", deflection}, {"force", force},
                {"key", key}, {"study", sid}};
}

Status Analysis::updateStudy(const std::string& id, const Json& patch) {
    api::ThemeHost host(*s_);
    if (auto st = host.checkNoDrag(); !st) return st;
    doc::Document nd = *host.document();
    int ei = -1, si = -1;
    if (!findStudy(nd, id, ei, si)) return api::notFound(id);
    if (!patch.is_object()) return api::invalidDefinition("patch must be an object");
    if (patch.contains("id")) return api::invalidDefinition("id not allowed", "/id");
    Json st = nd.elements()[size_t(ei)].studies()[size_t(si)];
    const Json before = st;
    api::mergePatch(st, patch);
    fillIds(st);
    if (st == before) return okStatus();
    nd.elements()[size_t(ei)].studies()[size_t(si)] = st;
    if (auto v = validate(nd, st, host); !v) return v;
    api::CommitOptions o;
    o.labelName = st.value("name", std::string());
    return host.commit(std::move(nd), "undo.editStudy", o);
}

Status Analysis::removeStudy(const std::string& id) {
    api::ThemeHost host(*s_);
    if (auto st = host.checkNoDrag(); !st) return st;
    doc::Document nd = *host.document();
    int ei = -1, si = -1;
    if (!findStudy(nd, id, ei, si)) return api::notFound(id);
    api::CommitOptions o;
    o.labelName = nd.elements()[size_t(ei)].studies()[size_t(si)].value("name", std::string());
    auto& v = nd.elements()[size_t(ei)].studies();
    v.erase(v.begin() + si);
    {
        auto& a = data(*s_);
        std::lock_guard lk(a.mu);
        if (auto it = a.runs.find(id); it != a.runs.end() && it->second.cancel) it->second.cancel->requested = true;
        a.latest.erase(id);
        a.memo.erase(id);
    }
    return host.commit(std::move(nd), "undo.deleteStudy", o);
}

Result<Json> Analysis::studyContacts(const std::string& id) {
    auto in = buildInput(*s_, id, true);
    if (!in) return in.error();
    Json out = Json::array();
    for (const auto& c : in->contacts) out.push_back({{"a", c.a}, {"b", c.b}, {"area", c.area}, {"excluded", c.excluded}, {"added", c.added}});
    return out;
}

Result<Json> Analysis::meshStudy(const std::string& id) {
    auto in = buildInput(*s_, id, false);
    if (!in) return in.error();
    api::ThemeHost host(*s_);
    auto meshes = meshInput(host.kernel(), *in, 1, nullptr, nullptr);
    if (!meshes) return meshes.error();
    Json parts = Json::array();
    int nodes = 0, elements = 0, below = 0;
    double worst = 1, dihedral = 180;
    for (size_t p = 0; p < meshes->size(); ++p) {
        const auto q = femesh::quality((*meshes)[p]);
        parts.push_back({{"name", in->parts[p].name}, {"nodes", q.nodes}, {"elements", q.elements}, {"worst", q.worst}});
        nodes += q.nodes, elements += q.elements, below += q.below;
        worst = std::min(worst, q.worst), dihedral = std::min(dihedral, q.minDihedralDeg);
    }
    return Json{{"nodes", nodes}, {"elements", elements}, {"worst", worst}, {"minDihedralDeg", dihedral},
                {"belowShare", elements ? double(below) / elements : 0.0}, {"threshold", femesh::qualityThreshold()}, {"parts", parts}};
}

namespace {

Status start(api::Session& s, const std::string& id, bool convergence, const std::vector<Point3>& probes) {
    auto in = buildInput(s, id, true);
    auto& a = data(s);
    if (!in) {
        std::lock_guard lk(a.mu);
        Run& r = a.runs[id];
        if (!r.running) r.error = in.error(), r.key = 0;
        return in.error();
    }
    api::ThemeHost host(s);
    const kernel::Kernel* k = &host.kernel();
    auto cancel = std::make_shared<Cancel>();
    {
        std::lock_guard lk(a.mu);
        in->directMaxDof = a.directMaxDof, in->maxIterations = a.maxIterations;
        Run& r = a.runs[id];
        r.running = true, r.stage = "prepare", r.progress = 0, r.cancel = cancel, r.key = in->key, r.error.reset();
        ++a.pending;
    }
    AnalysisData* ap = &a;
    auto job = [ap, k, id, cancel, convergence, probes, input = std::move(*in)](const Cancel* c) mutable {
        Cancel both;
        both.parent = c;
        auto stage = [&](const std::string& name, double share) {
            if (cancel->requested) both.requested = true;
            std::lock_guard lk(ap->mu);
            auto it = ap->runs.find(id);
            if (it != ap->runs.end()) it->second.stage = name, it->second.progress = share;
        };
        const uint64_t key = input.key;
        Result<StoredPtr> res = Error("FEA_CANCELLED");
        if (!cancel->requested && !cancelled(c)) {
            if (!convergence) {
                res = solveInput(*k, input, &both, stage);
            } else {
                Json rows = Json::array();
                std::vector<fea::ConvergenceRow> cr;
                StoredPtr first;
                Point3 hottest = Point3::Zero();
                for (int i = 0; i < fea::convergenceSteps() && !cancel->requested; ++i) {
                    Input step = input;
                    const double divide = std::pow(fea::convergenceRatio(), i);
                    for (auto& p : step.parts) {
                        p.mesh.size /= divide;
                        for (auto& l : p.mesh.local) l.size /= divide;
                    }
                    auto r = solveInput(*k, step, &both, stage);
                    if (!r) {
                        res = r.error();
                        break;
                    }
                    fea::ConvergenceRow row;
                    row.size = input.size / divide;
                    row.nodes = (*r)->solution.nodes;
                    row.maxVonMises = (*r)->solution.maxVonMises.value;
                    row.maxDisplacement = (*r)->solution.maxDisplacement.value;
                    hottest = (*r)->solution.maxVonMises.at;
                    for (const auto& p : probes) {
                        auto v = fea::probe((*r)->model, (*r)->solution, p, fea::Quantity::VonMises);
                        row.probes.push_back(v ? v->value : 0.0);
                    }
                    cr.push_back(row);
                    rows.push_back({{"size", row.size}, {"nodes", row.nodes}, {"maxVonMises", row.maxVonMises},
                                    {"maxDisplacement", row.maxDisplacement}, {"probes", row.probes}});
                    if (!first) first = *r;
                }
                if (first && int(cr.size()) == fea::convergenceSteps()) {
                    auto copy = std::make_shared<Stored>(*first);
                    const bool ok = fea::converged(cr);
                    copy->answer["convergence"] = {{"rows", rows}, {"converged", ok}};
                    if (!ok) copy->answer["convergence"]["hint"] = Json::array({hottest.x(), hottest.y(), hottest.z()});
                    res = StoredPtr(copy);
                } else if (res.ok() || first) {
                    res = Error("FEA_CANCELLED");
                }
            }
        }
        std::lock_guard lk(ap->mu);
        auto it = ap->runs.find(id);
        const bool current = it != ap->runs.end() && it->second.cancel == cancel;
        if (current) {
            it->second.running = false;
            it->second.cancel.reset();
            if (res) {
                ap->latest[id] = *res;
                ap->byKey[key] = *res;
                it->second.error.reset();
            } else if (res.error().code != "FEA_CANCELLED") {
                it->second.error = res.error();
                it->second.key = key;
            } else {
                ap->runs.erase(it);
            }
        }
        --ap->pending;
        ap->cv.notify_all();
    };
    {
        std::lock_guard lk(a.mu);
        if (a.enqueue) {
            a.enqueue(std::move(job));
            return okStatus();
        }
        a.runs.erase(id);
        --a.pending;
    }
    a.cv.notify_all();
    return Error("FEA_CANCELLED");
}

}

Status Analysis::runStudy(const std::string& id) { return start(*s_, id, false, {}); }

Status Analysis::studyConvergence(const std::string& id, const std::vector<Point3>& probes) { return start(*s_, id, true, probes); }

Status Analysis::cancelStudy(const std::string& id) {
    api::ThemeHost host(*s_);
    int ei = -1, si = -1;
    if (!findStudy(*host.document(), id, ei, si)) return api::notFound(id);
    auto& a = data(*s_);
    std::lock_guard lk(a.mu);
    if (auto it = a.runs.find(id); it != a.runs.end() && it->second.cancel) it->second.cancel->requested = true;
    return okStatus();
}

namespace {

Json errorJson(const Error& e) {
    Json p = Json::object();
    for (const auto& [k, v] : e.params) std::visit([&](const auto& x) { p[k] = x; }, v);
    return Json{{"code", e.code}, {"params", p}};
}

}

Result<Json> Analysis::studyState(const std::string& id) {
    api::ThemeHost host(*s_);
    const auto d = host.document();
    int ei = -1, si = -1;
    if (!findStudy(*d, id, ei, si)) return api::notFound(id);
    if (d->elements()[size_t(ei)].studies()[size_t(si)].value("suppressed", false)) return Json{{"state", "notComputed"}, {"suppressed", true}};
    auto& a = data(*s_);
    {
        std::lock_guard lk(a.mu);
        const auto it = a.runs.find(id);
        if (it != a.runs.end() && it->second.running) return Json{{"state", "running"}, {"stage", it->second.stage}, {"progress", it->second.progress}};
    }
    Result<uint64_t> key = uint64_t(0);
    {
        std::unique_lock lk(a.mu);
        if (a.memoDoc != d) a.memo.clear(), a.memoDoc = d;
        const auto m = a.memo.find(id);
        if (m != a.memo.end()) {
            key = m->second;
        } else {
            lk.unlock();
            auto in = buildInput(*s_, id, false);
            key = in ? Result<uint64_t>(in->key) : Result<uint64_t>(in.error());
            lk.lock();
            a.memo.insert_or_assign(id, key);
        }
    }
    std::lock_guard lk(a.mu);
    if (key) {
        if (auto it = a.byKey.find(*key); it != a.byKey.end()) {
            a.latest[id] = it->second;
            return Json{{"state", "ready"}};
        }
    }
    const auto run = a.runs.find(id);
    if (run != a.runs.end() && run->second.error && (!key || run->second.key == *key || run->second.key == 0))
        return Json{{"state", "error"}, {"error", errorJson(*run->second.error)}};
    if (!key) return Json{{"state", "error"}, {"error", errorJson(key.error())}};
    if (resultOf(a, id)) return Json{{"state", "outdated"}};
    return Json{{"state", "notComputed"}};
}

namespace {

Result<StoredPtr> stored(api::Session& s, const std::string& id) {
    api::ThemeHost host(s);
    int ei = -1, si = -1;
    if (!findStudy(*host.document(), id, ei, si)) return api::notFound(id);
    Analysis(s).studyState(id);
    auto& a = data(s);
    std::lock_guard lk(a.mu);
    auto r = resultOf(a, id);
    if (!r) return Error("STUDY_NO_RESULT").with("id", id);
    return r;
}

}

Result<Json> Analysis::studyResult(const std::string& id) {
    auto r = stored(*s_, id);
    if (!r) return r.error();
    auto st = studyState(id);
    Json out = (*r)->answer;
    char key[17];
    std::snprintf(key, sizeof key, "%016llx", static_cast<unsigned long long>((*r)->key));
    out["key"] = key;
    out["outdated"] = st && (*st)["state"] == "outdated";
    return out;
}

Result<Json> Analysis::studyField(const std::string& id, const std::string& quantity) {
    fea::Quantity q;
    if (!quantityOf(quantity, q)) return api::badArg("quantity");
    auto r = stored(*s_, id);
    if (!r) return r.error();
    const Stored& res = **r;
    if (q == fea::Quantity::Safety) {
        bool any = false;
        for (const auto& p : res.model.parts) any = any || p.material.yieldStrength > 0;
        if (!any) return Error("STUDY_NO_YIELD");
    }
    Json parts = Json::array();
    Json lo = nullptr, hi = nullptr;
    for (size_t p = 0; p < res.model.parts.size(); ++p) {
        const auto& mesh = res.model.parts[p].mesh;
        std::map<int, int> local;
        Json pos = Json::array(), disp = Json::array(), vals = Json::array(), tris = Json::array();
        auto at = [&](int n) {
            auto [it, fresh] = local.emplace(n, int(local.size()));
            if (fresh) {
                const Point3& x = mesh.nodes[size_t(n)];
                const Vec3& u = res.solution.parts[p].displacement[size_t(n)];
                pos.push_back(x.x()), pos.push_back(x.y()), pos.push_back(x.z());
                disp.push_back(u.x()), disp.push_back(u.y()), disp.push_back(u.z());
                const double v = fea::nodeValue(res.model, res.solution, int(p), n, q);
                vals.push_back(std::isfinite(v) ? Json(v) : Json(nullptr));
                if (std::isfinite(v)) {
                    if (lo.is_null() || v < lo["value"].get<double>()) lo = {{"value", v}, {"at", {x.x(), x.y(), x.z()}}, {"part", res.partNames[p]}};
                    if (hi.is_null() || v > hi["value"].get<double>()) hi = {{"value", v}, {"at", {x.x(), x.y(), x.z()}}, {"part", res.partNames[p]}};
                }
            }
            return it->second;
        };
        for (const auto& b : mesh.boundary) {
            const int n[6] = {at(b.nodes[0]), at(b.nodes[1]), at(b.nodes[2]), at(b.nodes[3]), at(b.nodes[4]), at(b.nodes[5])};
            for (const auto& t : {std::array<int, 3>{n[0], n[3], n[5]}, {n[3], n[1], n[4]}, {n[5], n[4], n[2]}, {n[3], n[4], n[5]}})
                for (int v : t) tris.push_back(v);
        }
        parts.push_back({{"name", res.partNames[p]}, {"positions", pos}, {"displacements", disp}, {"triangles", tris}, {"values", vals}});
    }
    const bool stress = q != fea::Quantity::Displacement && q != fea::Quantity::DisplacementX && q != fea::Quantity::DisplacementY &&
                        q != fea::Quantity::DisplacementZ && q != fea::Quantity::Safety;
    Point3 mn(1e300, 1e300, 1e300), mx(-1e300, -1e300, -1e300);
    double umax = 0;
    for (size_t p = 0; p < res.model.parts.size(); ++p) {
        for (const auto& x : res.model.parts[p].mesh.nodes) mn = mn.cwiseMin(x), mx = mx.cwiseMax(x);
        for (const auto& u : res.solution.parts[p].displacement) umax = std::max(umax, u.norm());
    }
    const double diag = res.model.parts.empty() ? 0.0 : (mx - mn).norm();
    const double scale = umax > 0 ? fea::deformScale() * diag / umax : 0.0;
    return Json{{"quantity", quantity}, {"unit", q == fea::Quantity::Safety ? "" : stress ? "MPa" : "mm"}, {"parts", parts}, {"min", lo}, {"max", hi},
                {"deformScale", scale}};
}

Result<Json> Analysis::studyProbe(const std::string& id, const Point3& point) {
    auto r = stored(*s_, id);
    if (!r) return r.error();
    Json values = Json::object();
    std::string part;
    for (int i = 0; i <= int(fea::Quantity::Safety); ++i) {
        const auto q = fea::Quantity(i);
        auto v = fea::probe((*r)->model, (*r)->solution, point, q);
        if (!v) return v.error();
        values[quantityName(q)] = std::isfinite(v->value) ? Json(v->value) : Json(nullptr);
        part = (*r)->partNames[size_t(v->part)];
    }
    return Json{{"part", part}, {"values", values}};
}

Result<Json> Analysis::studySection(const std::string& id, const Json& plane, const std::string& quantity) {
    fea::Quantity q;
    if (!quantityOf(quantity, q)) return api::badArg("quantity");
    if (!plane.is_object() || !plane.contains("origin") || !plane.contains("normal") || plane["origin"].size() != 3 || plane["normal"].size() != 3)
        return api::badArg("plane");
    const Point3 o(plane["origin"][0].get<double>(), plane["origin"][1].get<double>(), plane["origin"][2].get<double>());
    const Vec3 n(plane["normal"][0].get<double>(), plane["normal"][1].get<double>(), plane["normal"][2].get<double>());
    if (!(n.norm() > 0)) return api::badArg("plane");
    auto r = stored(*s_, id);
    if (!r) return r.error();
    Json out = Json::array();
    for (const auto& t : fea::section((*r)->model, (*r)->solution, o, n, q)) {
        Json p = Json::array();
        for (const auto& x : t.p) p.push_back({x.x(), x.y(), x.z()});
        Json v = Json::array();
        for (double x : t.value) v.push_back(std::isfinite(x) ? Json(x) : Json(nullptr));
        out.push_back({{"p", p}, {"values", v}, {"part", (*r)->partNames[size_t(t.part)]}});
    }
    return Json{{"quantity", quantity}, {"triangles", out}};
}

Result<std::string> Analysis::studyReportCsv(const std::string& id) {
    auto r = stored(*s_, id);
    if (!r) return r.error();
    return reportCsv((*r)->answer);
}

Result<std::string> Analysis::studyNodesCsv(const std::string& id) {
    auto r = stored(*s_, id);
    if (!r) return r.error();
    return nodesCsv(**r);
}

void Analysis::setSolverLimitsForTest(int directMaxDof, int maxIterations) {
    auto& a = data(*s_);
    std::lock_guard lk(a.mu);
    a.directMaxDof = directMaxDof, a.maxIterations = maxIterations;
}

bool Analysis::waitStudies(int ms) {
    auto& a = data(*s_);
    std::unique_lock lk(a.mu);
    return a.cv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return a.pending == 0; });
}

namespace {

struct Registration {
    Registration() {
        api::ThemeCacheHooks ch;
        ch.theme = THEME;
        ch.write = [](api::Session& s, const kernel::Kernel&) {
            auto* sl = static_cast<AnalysisSlot*>(api::ThemeHost(s).themeData(THEME));
            if (!sl) return std::string();
            AnalysisData* a = sl->d.get();
            std::lock_guard lk(a->mu);
            std::map<uint64_t, StoredPtr> keep;
            for (const auto& [id, r] : a->latest) keep[r->key] = r;
            if (keep.empty()) return std::string();
            api::CacheBytesOut o;
            o.u32(STUDY_CACHE_FORMAT);
            o.u32(uint32_t(keep.size()));
            for (const auto& [key, r] : keep) writeStored(o, *r);
            return o.bytes();
        };
        ch.read = [](api::Session& s, const kernel::Kernel&, const std::string& bytes) {
            api::CacheBytesIn in(bytes);
            if (in.u32() != STUDY_CACHE_FORMAT) return;
            const uint32_t n = in.u32();
            std::vector<StoredPtr> read;
            for (uint32_t i = 0; i < n && !in.failed(); ++i) {
                auto r = readStored(in);
                if (!r) return;
                read.push_back(r);
            }
            if (!in.done()) return;
            auto& a = data(s);
            std::lock_guard lk(a.mu);
            for (const auto& r : read) a.byKey[r->key] = r;
        };
        api::registerThemeCacheHooks(std::move(ch));
        api::ThemeSessionHooks sh;
        sh.theme = THEME;
        sh.documentReplaced = [](api::Session& s) {
            auto* sl = static_cast<AnalysisSlot*>(api::ThemeHost(s).themeData(THEME));
            if (!sl || !sl->owner) return;
            AnalysisData* a = sl->d.get();
            std::lock_guard lk(a->mu);
            for (auto& [id, r] : a->runs)
                if (r.cancel) r.cancel->requested = true;
            a->runs.clear();
            a->latest.clear();
            a->memo.clear();
        };
        sh.mirrored = [](const api::Session& src, api::Session& mirror) {
            AnalysisSlot* from = &slot(const_cast<api::Session&>(src));
            auto& to = static_cast<AnalysisSlot&>(api::ThemeHost(mirror).themeData(THEME, [] { return std::make_unique<AnalysisSlot>(); }));
            to.d = from->d;
            to.owner = false;
        };
        api::registerThemeSessionHooks(std::move(sh));
    }
    ~Registration() {
        api::unregisterThemeCacheHooks(THEME);
        api::unregisterThemeSessionHooks(THEME);
    }
};

const Registration registration;

}

}
