// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/instance_patterns.h"
#include "regen/inactive.h"
#include "regen/public_constants.h"

#include "regen/assembly_model.h"
#include "regen_assembly/mates.h"
#include "regen/part_queries.h"
#include "base_ids/hash.h"
#include "base_geom/constants.h"
#include "sketch/data.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace construe::regen {

namespace {

bool under(const std::string& path, const std::string& top) { return path == top || path.rfind(top + "/", 0) == 0; }

std::string childRecord(const std::string& path) {
    const size_t a = path.find('/');
    if (a == std::string::npos) return path;
    const size_t b = path.find('/', a + 1);
    return b == std::string::npos ? path : path.substr(0, b);
}

BBox3 worldBox(const kernel::Kernel& k, const AssemblyState& st, const std::string& top) {
    BBox3 bb;
    bb.setEmpty();
    for (const auto& e : st.instances) {
        if (!e.state || e.suppressed || e.error) continue;
        if (!top.empty() && (!under(e.path, top) || !e.pattern.empty() || !e.connection.empty())) continue;
        for (const auto& b : e.state->bodies) {
            extendPlaced(bb, kernel::measure(k).bbox(b.shape), e.world);
        }
    }
    return bb;
}

Result<int> countValue(const Json& j, const expr::VariableTable& vars, const expr::DocumentUnits& units) {
    if (!j.is_string()) return Error("ASM_PATTERN_BAD_VALUE").with("name", std::string("count"));
    auto q = expr::evaluateField(j.get<std::string>(), expr::Expected(expr::DIMLESS), vars.env(), units);
    if (!q) return q.error();
    const double n = q->value, r = std::round(n);
    if (std::abs(n - r) > PATTERN_INT_TOL || r < 1 || r > PATTERN_MAX_INSTANCES)
        return Error("ASM_PATTERN_BAD_VALUE").with("name", std::string("count")).with("actual", n);
    return static_cast<int>(r);
}

Result<double> positiveValue(const Json& j, const char* name, expr::Expected expected, double max, const expr::VariableTable& vars,
                             const expr::DocumentUnits& units) {
    if (!j.is_string()) return Error("ASM_PATTERN_BAD_VALUE").with("name", std::string(name));
    auto q = expr::evaluateField(j.get<std::string>(), expected, vars.env(), units);
    if (!q) return q.error();
    if (!(q->value > 0) || q->value > max) return Error("ASM_PATTERN_BAD_VALUE").with("name", std::string(name)).with("actual", q->value);
    return q->value;
}

Motion3 rotationAbout(const Vec3& p, const Vec3& a, double th) {
    Motion3 m;
    m.R = Eigen::AngleAxisd(th, a).toRotationMatrix();
    m.t = p - m.R * p;
    return m;
}

std::vector<std::string> freeSketchPoints(const sketch::SketchData& sd) {
    std::set<std::string> used;
    for (const auto& e : sd.entities) {
        for (const std::string* x : {&e.p1, &e.p2, &e.center, &e.start, &e.end})
            if (!x->empty()) used.insert(*x);
        used.insert(e.poles.begin(), e.poles.end());
    }
    std::vector<std::string> out;
    for (const auto& e : sd.entities)
        if (e.type == sketch::EntityType::Point && !e.construction && !used.count(e.id)) out.push_back(e.id);
    return out;
}

const sketch::SketchData* patternSketch(const doc::Element& asmEl, const Json& d) {
    const auto f = asmEl.find(d.value("sketch", std::string()));
    return f && !f->suppressed() ? f->sketchData() : nullptr;
}

std::pair<int, double> mirrorAxis(const kernel::Kernel& k, const InstanceEntry& e, const Vec3& n) {
    int axis = 0;
    for (int i = 1; i < 3; ++i)
        if (std::abs((e.world.R.col(i)).dot(n)) > std::abs((e.world.R.col(axis)).dot(n)) + 1e-12) axis = i;
    double c = 0;
    if (e.state) {
        BBox3 bb;
        bb.setEmpty();
        for (const auto& b : e.state->bodies) bb.extend(kernel::measure(k).bbox(b.shape));
        if (!bb.isEmpty()) c = 0.5 * (bb.min()[axis] + bb.max()[axis]);
    }
    return {axis, c};
}

Motion3 mirroredPlacement(const kernel::Kernel& k, const InstanceEntry& e, const Vec3& o, const Vec3& n) {
    const Eigen::Matrix3d Rf = Eigen::Matrix3d::Identity() - 2.0 * n * n.transpose();
    int axis = 0;
    for (int i = 1; i < 3; ++i)
        if (std::abs((e.world.R.col(i)).dot(n)) > std::abs((e.world.R.col(axis)).dot(n)) + 1e-12) axis = i;
    double c = 0;
    if (e.state) {
        BBox3 bb;
        bb.setEmpty();
        for (const auto& b : e.state->bodies) bb.extend(kernel::measure(k).bbox(b.shape));
        if (!bb.isEmpty()) c = 0.5 * (bb.min()[axis] + bb.max()[axis]);
    }
    Eigen::Matrix3d D = Eigen::Matrix3d::Identity();
    D(axis, axis) = -1;
    Motion3 m;
    m.R = Rf * e.world.R * D;
    const Vec3 x0 = e.world.R * (2.0 * c * Vec3::Unit(axis)) + e.world.t;
    m.t = x0 - 2.0 * (x0 - o).dot(n) * n;
    return m;
}

Result<std::vector<std::pair<std::string, Motion3>>> patternMotions(const kernel::Kernel& k, const doc::Element& asmEl,
                                                                    const doc::InstancePattern& p, const expr::VariableTable& vars,
                                                                    const expr::DocumentUnits& units, const AssemblyState& st,
                                                                    std::optional<std::pair<Vec3, Vec3>>* mirror) {
    const Json& d = p.def();
    const std::string mode = p.mode();
    std::vector<std::pair<std::string, Motion3>> out;
    auto badRef = [](const std::string& ref) { return Error("ASM_PATTERN_BAD_REF").with("ref", ref); };
    if (mode == "mirror") {
        const std::string ref = d.value("plane", std::string());
        const auto prim = worldMatePrimitive(k, st, ref);
        if (!prim || prim->kind != MatePrimitive::Kind::Plane) return badRef(ref);
        *mirror = std::make_pair(prim->p, Vec3(prim->w.normalized()));
        out.push_back({"1", Motion3{}});
        return out;
    }
    if (mode == "sketch") {
        const std::string sid = d.value("sketch", std::string());
        const sketch::SketchData* sd = patternSketch(asmEl, d);
        const auto ds = st.datumSketches.find(sid);
        if (!sd || ds == st.datumSketches.end()) return badRef(sid);
        const auto pts = freeSketchPoints(*sd);
        if (pts.empty() || !ds->second.points.count(pts.front())) return badRef(sid);
        const Point3 base = ds->second.points.at(pts.front());
        for (size_t i = 1; i < pts.size(); ++i) {
            const auto it = ds->second.points.find(pts[i]);
            if (it == ds->second.points.end()) continue;
            Motion3 m;
            m.t = it->second - base;
            out.push_back({pts[i], m});
        }
        return out;
    }
    if (mode == "linear") {
        const Json& dirs = d["directions"];
        std::vector<Vec3> step;
        std::vector<int> n;
        for (const auto& dj : dirs) {
            const std::string ref = dj.value("ref", std::string());
            const auto prim = worldMatePrimitive(k, st, ref);
            if (!prim || prim->kind == MatePrimitive::Kind::Point) return badRef(ref);
            auto cnt = countValue(dj["count"], vars, units);
            if (!cnt) return cnt.error();
            auto sp = positiveValue(dj["spacing"], "spacing", expr::Expected(expr::LENGTH), 1e300, vars, units);
            if (!sp) return sp.error();
            const double sign = dj.value("reverse", false) ? -1.0 : 1.0;
            step.push_back(prim->w.normalized() * (sign * *sp));
            n.push_back(*cnt);
        }
        const int n2 = n.size() > 1 ? n[1] : 1;
        for (int j = 0; j < n2; ++j)
            for (int i = 0; i < n[0]; ++i) {
                if (i == 0 && j == 0) continue;
                Motion3 m;
                m.t = double(i) * step[0] + (n.size() > 1 ? Vec3(double(j) * step[1]) : Vec3::Zero());
                out.push_back({n.size() > 1 ? std::to_string(i) + "_" + std::to_string(j) : std::to_string(i), m});
            }
        return out;
    }
    if (mode == "circular") {
        const std::string ref = d.value("axis", std::string());
        const auto prim = worldMatePrimitive(k, st, ref);
        if (!prim || (prim->kind != MatePrimitive::Kind::Axis && prim->kind != MatePrimitive::Kind::Line)) return badRef(ref);
        auto cnt = countValue(d["count"], vars, units);
        if (!cnt) return cnt.error();
        auto ang = positiveValue(d["angle"], "angle", expr::Expected(expr::ANGLE), 2 * PI + PATTERN_INT_TOL, vars, units);
        if (!ang) return ang.error();
        const bool full = std::abs(*ang - 2 * PI) <= PATTERN_INT_TOL;
        const double delta = full ? *ang / *cnt : (*cnt > 1 ? *ang / (*cnt - 1) : 0.0);
        const double sign = d.value("reverse", false) ? -1.0 : 1.0;
        for (int i = 1; i < *cnt; ++i) out.push_back({std::to_string(i), rotationAbout(prim->p, prim->w.normalized(), sign * i * delta)});
        return out;
    }
    const std::string path = d["feature"].value("instance", std::string());
    const std::string fid = d["feature"].value("feature", std::string());
    const InstanceEntry* fe = st.find(path);
    if (!fe || !fe->state || fe->error || fe->suppressed || fe->kind != "part") return badRef(path);
    const auto it = fe->state->patterns.find(fid);
    if (it == fe->state->patterns.end()) return badRef(fid);
    const Motion3 W = fe->world, Wi = inverse(W);
    for (const auto& [label, m] : it->second) out.push_back({label, W * fromKernel(m) * Wi});
    return out;
}

}

bool matesOnPatternChildren(const doc::Element& asmEl) {
    if (asmEl.patterns().empty()) return false;
    auto onChild = [&](const std::string& ref) {
        const std::string top = refTopInstance(ref);
        return !top.empty() && asmEl.patternIndex(top) >= 0;
    };
    for (const auto& m : asmEl.mates())
        if (!m.suppressed() && std::any_of(m.refs().begin(), m.refs().end(), onChild)) return true;
    return false;
}

std::set<std::string> patternStillBodies(const doc::Element& asmEl, const AssemblyState& st) {
    std::set<std::string> out;
    for (const auto& e : st.instances)
        if (!e.pattern.empty()) out.insert(mateUnitOf(st, e.path));
    for (const auto& ps : st.patterns) {
        if (ps.error) continue;
        std::string src = ps.id;
        for (int guard = 0; guard < 64 && asmEl.patternIndex(src) >= 0; ++guard) src = asmEl.patterns()[size_t(asmEl.patternIndex(src))].source();
        if (st.find(src)) out.insert(src);
    }
    return out;
}

void solveMatesOnPatternChildren(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                 const expr::DocumentUnits& units, AssemblyState& st, const MateSolveOptions& base,
                                 const std::optional<std::pair<std::string, Motion3>>& drag) {
    bool children = false;
    for (const auto& e : st.instances) children = children || !e.pattern.empty();
    if (!children || !matesOnPatternChildren(asmEl)) return;
    MateSolveOptions o = base;
    o.still = patternStillBodies(asmEl, st);
    for (const auto& ps : st.patterns) {
        if (ps.error) continue;
        std::string src = ps.id;
        for (int guard = 0; guard < 64 && asmEl.patternIndex(src) >= 0; ++guard) src = asmEl.patterns()[size_t(asmEl.patternIndex(src))].source();
        if (st.find(src)) o.rigid.insert(src);
    }
    if (o.pull && o.still.count(o.pull->instance)) o.pull.reset();
    const auto d = drag && !o.still.count(drag->first) ? drag : std::nullopt;
    std::map<std::string, int> before;
    for (const auto& u : o.still)
        if (const auto* e = st.find(u); e && e->pattern.empty()) before[u] = e->freeDof;
    solveMates(k, asmEl, vars, units, st, d, nullptr, o);
    for (const auto& [u, f] : before)
        if (auto* e = const_cast<InstanceEntry*>(st.find(u)); e && f >= 0) {
            e->freeDof = f;
            st.dof += f;
        }
}

bool solvePreviewMates(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                       const expr::DocumentUnits& units, AssemblyState& st,
                       const std::optional<std::pair<std::string, Motion3>>& drag, const MateSolveOptions& opts) {
    if (opts.translationOnly || !matesOnPatternChildren(asmEl)) {
        solveMates(k, asmEl, vars, units, st, drag, nullptr, opts);
        return false;
    }
    const AssemblyState prev = st;
    std::erase_if(st.instances, [](const InstanceEntry& e) { return !e.pattern.empty(); });
    st.patterns.clear();
    solveMates(k, asmEl, vars, units, st, drag, nullptr, opts);
    const std::string moved = drag ? drag->first : opts.pull ? opts.pull->instance : std::string();
    if (const auto* e = moved.empty() ? nullptr : st.find(moved); e && e->depth == 0 && e->freeDof < 0 && !e->fixed) {
        Motion3 to = e->world;
        if (drag) {
            to = drag->second;
        } else {
            to.t += opts.pull->target - e->world.apply(opts.pull->grab);
        }
        const Motion3 delta = to * inverse(e->world);
        for (auto& x : st.instances)
            if (x.path == moved || x.path.rfind(moved + "/", 0) == 0) x.world = delta * x.world;
    }
    evaluateInstancePatterns(k, asmEl, vars, units, st, &prev);
    solveMatesOnPatternChildren(k, asmEl, vars, units, st, opts, drag);
    return true;
}

void evaluateInstancePatterns(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                              const expr::DocumentUnits& units, AssemblyState& st, const AssemblyState* reuse) {
    st.patterns.clear();
    const size_t originals = st.instances.size();
    std::set<std::string> heads;
    const std::set<std::string> inactive = inactiveObjects(asmEl, st);
    for (const auto& p : asmEl.patterns()) {
        PatternStatus ps;
        ps.id = p.id();
        if (p.suppressed() || inactive.count(p.id())) {
            st.patterns.push_back(ps);
            continue;
        }
        const std::string src = p.source();
        const PatternStatus* sp = st.patternStatus(src);
        std::string top = src;
        if (sp) {
            const int si = asmEl.patternIndex(src);
            top = sp->error || si < 0 ? std::string() : asmEl.patterns()[size_t(si)].source();
            while (const PatternStatus* up = st.patternStatus(top)) {
                const int ui = asmEl.patternIndex(top);
                top = up->error || ui < 0 ? std::string() : asmEl.patterns()[size_t(ui)].source();
            }
        }
        const InstanceEntry* se = top.empty() ? nullptr : st.find(top);
        if (!se || se->depth != 0 || se->suppressed || se->error || !se->pattern.empty() || !se->connection.empty()) {
            ps.error = Error("ASM_PATTERN_SOURCE").with("id", src);
            st.patterns.push_back(ps);
            continue;
        }
        std::optional<std::pair<Vec3, Vec3>> mirror;
        auto motions = patternMotions(k, asmEl, p, vars, units, st, &mirror);
        if (!motions) {
            ps.error = motions.error();
            st.patterns.push_back(ps);
            continue;
        }
        if (const auto sk = p.def().find("skip"); sk != p.def().end() && sk->is_array())
            std::erase_if(*motions, [&](const auto& m) { return std::find(sk->begin(), sk->end(), m.first) != sk->end(); });
        std::vector<InstanceEntry> copied;
        std::set<std::string> groups{src};
        for (std::string g = src; st.patternStatus(g);) {
            const int gi = asmEl.patternIndex(g);
            g = asmEl.patterns()[size_t(gi)].source();
            groups.insert(g);
        }
        for (size_t i = 0; i < st.instances.size(); ++i) {
            const auto& e = st.instances[i];
            if ((i < originals && under(e.path, top)) || (!e.pattern.empty() && groups.count(e.pattern))) copied.push_back(e);
        }
        const bool flat = !sp;
        for (const auto& [label, G] : *motions)
            for (const auto& c : copied) {
                InstanceEntry e = c;
                const std::string rest = flat ? c.path.substr(top.size()) : "/" + c.path;
                const bool head = c.path == top || heads.count(c.path);
                e.path = p.id() + "/" + label + rest;
                e.instance = flat && rest.empty() ? label : c.instance;
                e.name = head ? c.name + " [" + label + "]" : c.name;
                e.depth = c.depth + 1;
                e.world = mirror ? mirroredPlacement(k, c, mirror->first, mirror->second) : G * c.world;
                if (mirror && p.def().value("part", std::string()) == "mirrored" && c.state && c.kind == "part" &&
                    c.file.find(doc::LIBRARY_REF_PREFIX) == std::string::npos) {
                    const auto [axis, mid] = mirrorAxis(k, c, mirror->second);
                    const uint64_t key = construe::hashCombine(construe::hashCombine(c.stateKey, std::string_view("mirrored")), double(axis) * 1e6 + mid);
                    const InstanceEntry* was = reuse ? reuse->find(e.path) : nullptr;
                    if (was && was->mirrored && was->state && was->stateKey == key) {
                        e.state = was->state, e.mirrored = true, e.stateKey = key;
                    } else if (auto ms = mirroredState(k, *c.state, axis, mid, p.id())) {
                        e.state = ms, e.mirrored = true;
                        e.stateKey = key;
                    }
                }
                e.fixed = true;
                e.freeDof = -1;
                e.pattern = p.id();
                e.copyOf = c.path;
                if (head) heads.insert(e.path);
                st.instances.push_back(std::move(e));
            }
        ps.children = int(motions->size());
        st.patterns.push_back(ps);
    }
}

namespace {

std::optional<std::vector<std::string>> labelsOf(const Json& def, const std::string& m, const expr::VariableTable& v,
                                                 const expr::DocumentUnits& u) {
    std::vector<std::string> out;
    if (m == "linear") {
        std::vector<int> n;
        for (const auto& dj : def["directions"]) {
            auto c = countValue(dj["count"], v, u);
            if (!c || !positiveValue(dj["spacing"], "spacing", expr::Expected(expr::LENGTH), 1e300, v, u)) return std::nullopt;
            n.push_back(*c);
        }
        if (n.empty()) return std::nullopt;
        const int n2 = n.size() > 1 ? n[1] : 1;
        for (int j = 0; j < n2; ++j)
            for (int i = 0; i < n[0]; ++i)
                if (i || j) out.push_back(n.size() > 1 ? std::to_string(i) + "_" + std::to_string(j) : std::to_string(i));
        return out;
    }
    auto c = countValue(def["count"], v, u);
    if (!c || !positiveValue(def["angle"], "angle", expr::Expected(expr::ANGLE), 2 * PI + PATTERN_INT_TOL, v, u)) return std::nullopt;
    for (int i = 1; i < *c; ++i) out.push_back(std::to_string(i));
    return out;
}

int childCount(const doc::Element& asmEl, const doc::InstancePattern& p, const expr::VariableTable& vars, const expr::DocumentUnits& units,
               const PatternPartLookup& part, int depth) {
    if (p.suppressed() || depth > 64) return 0;
    int group = 1;
    if (const int si = asmEl.patternIndex(p.source()); si >= 0) {
        if (si >= asmEl.patternIndex(p.id())) return 0;
        const auto& sp = asmEl.patterns()[size_t(si)];
        if (sp.suppressed()) return 0;
        group = 1 + childCount(asmEl, sp, vars, units, part, depth + 1);
        std::string top = sp.source();
        for (int g = 0; g < 64 && asmEl.patternIndex(top) >= 0; ++g) top = asmEl.patterns()[size_t(asmEl.patternIndex(top))].source();
        const auto& ins = asmEl.instances();
        const auto src = std::find_if(ins.begin(), ins.end(), [&](const doc::Instance& in) { return in.id() == top; });
        if (src == ins.end() || src->suppressed()) return 0;
    } else {
        const auto& ins = asmEl.instances();
        const auto src = std::find_if(ins.begin(), ins.end(), [&](const doc::Instance& in) { return in.id() == p.source(); });
        if (src == ins.end() || src->suppressed()) return 0;
    }
    const Json& d = p.def();
    const std::string mode = p.mode();
    std::optional<std::vector<std::string>> labels;
    if (mode == "mirror") {
        labels = std::vector<std::string>{"1"};
    } else if (mode == "sketch") {
        const sketch::SketchData* sd = patternSketch(asmEl, d);
        if (!sd) return 0;
        const auto pts = freeSketchPoints(*sd);
        labels = pts.size() > 1 ? std::vector<std::string>(pts.begin() + 1, pts.end()) : std::vector<std::string>{};
    } else if (mode != "feature") {
        labels = labelsOf(d, mode, vars, units);
    } else {
        const auto [D, E] = part ? part(d["feature"].value("instance", std::string())) : std::make_pair(nullptr, nullptr);
        if (!D || !E) return 0;
        const auto f = E->find(d["feature"].value("feature", std::string()));
        if (!f || f->type() != doc::FeatureType::Pattern || f->suppressed() || !f->pattern()) return 0;
        const Json& fd = f->pattern()->def();
        labels = labelsOf(fd, fd.value("mode", std::string()), documentVariables(*D), documentUnits(*D));
    }
    if (!labels) return 0;
    int n = int(labels->size());
    if (const auto sk = d.find("skip"); sk != d.end() && sk->is_array())
        for (const auto& l : *labels)
            if (std::find(sk->begin(), sk->end(), l) != sk->end()) --n;
    return n * group;
}

}

int patternChildCount(const doc::Element& asmEl, const doc::InstancePattern& p, const expr::VariableTable& vars,
                      const expr::DocumentUnits& units, const PatternPartLookup& part) {
    return childCount(asmEl, p, vars, units, part, 0);
}

std::string patternRootSource(const doc::Element& asmEl, const std::string& source) {
    std::string top = source;
    for (int g = 0; g < 64 && asmEl.patternIndex(top) >= 0; ++g) top = asmEl.patterns()[size_t(asmEl.patternIndex(top))].source();
    return top;
}

bool isLibraryFastener(const InstanceEntry& e) {
    if (e.depth != 0 || e.kind != "part" || !e.connection.empty() || !doc::isLibraryRef(e.file)) return false;
    std::string pkg = e.file.substr(std::string(doc::LIBRARY_REF_PREFIX).size());
    pkg = pkg.substr(0, pkg.find('@'));
    const size_t dot = pkg.rfind('.');
    if (dot == std::string::npos) return false;
    const std::string kind = pkg.substr(dot + 1);
    return std::any_of(std::begin(EXPLODE_FASTENER_KINDS), std::end(EXPLODE_FASTENER_KINDS), [&](const char* x) { return kind == x; });
}

std::vector<ExplodedFastener> explodedFasteners(const kernel::Kernel& k, const AssemblyState& st, const doc::Element* asmEl) {
    auto isFastener = [](const InstanceEntry& e) { return e.pattern.empty() && (!e.connection.empty() || isLibraryFastener(e)); };
    struct F {
        const InstanceEntry* e;
        Vec3 a;
        Point3 o;
        double below;
        double d;
    };
    std::vector<F> fs;
    for (const auto& e : st.instances) {
        if (!e.state || e.suppressed || e.error || !isFastener(e)) continue;
        F f{&e, e.world.applyDir(Vec3::UnitY()).normalized(), e.world.t, 0, 0};
        BBox3 lb;
        lb.setEmpty();
        for (const auto& b : e.state->bodies)
            if (const BBox3 bb = kernel::measure(k).bbox(b.shape); !bb.isEmpty()) lb.extend(bb);
        if (!lb.isEmpty()) f.below = std::max(0.0, -lb.min().y());
        for (const auto& t : e.state->threads) f.d = std::max(f.d, t.d);
        if (f.d <= 0) {
            double r = 0;
            for (const auto& nf : e.state->names.faces) {
                const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(e.state->bodies.at(size_t(nf.body)).shape, nf.face);
                if (si.kind == kernel::SurfaceInfo::Kind::Cylinder && si.radius > 0 && (r == 0 || si.radius < r)) r = si.radius;
            }
            f.d = 2 * r;
        }
        if (f.d <= 0 && !lb.isEmpty()) f.d = std::min(lb.sizes().x(), lb.sizes().z());
        fs.push_back(f);
    }
    std::vector<std::vector<size_t>> stacks;
    std::vector<bool> taken(fs.size(), false);
    for (size_t i = 0; i < fs.size(); ++i) {
        if (taken[i]) continue;
        std::vector<size_t> sk{i};
        taken[i] = true;
        for (size_t j = i + 1; j < fs.size(); ++j) {
            if (taken[j] || fs[i].a.dot(fs[j].a) < 1 - 1e-9) continue;
            const Vec3 v = fs[j].o - fs[i].o;
            if ((v - v.dot(fs[i].a) * fs[i].a).norm() > EXPLODE_FASTENER_TOL) continue;
            sk.push_back(j);
            taken[j] = true;
        }
        std::stable_sort(sk.begin(), sk.end(), [&](size_t x, size_t y) { return (fs[x].o - fs[i].o).dot(fs[i].a) < (fs[y].o - fs[i].o).dot(fs[i].a); });
        stacks.push_back(std::move(sk));
    }
    auto attachedOf = [&](const F& f) {
        std::string best;
        double bestDist = std::numeric_limits<double>::infinity();
        for (const auto& c : st.instances) {
            if (!c.state || c.suppressed || c.error || !c.connection.empty() || c.kind != "part" || isFastener(c)) continue;
            BBox3 wb;
            if (c.pattern.empty()) {
                wb = worldBox(k, st, c.path);
            } else {
                wb.setEmpty();
                for (const auto& b : c.state->bodies) extendPlaced(wb, kernel::measure(k).bbox(b.shape), c.world);
            }
            if (wb.isEmpty()) continue;
            const Vec3 grow = Vec3::Constant(f.d + EXPLODE_FASTENER_TOL);
            wb.extend(Point3(wb.min() - grow));
            wb.extend(Point3(wb.max() + grow));
            if (!wb.contains(f.o)) continue;
            const Motion3 inv = inverse(c.world);
            const Point3 ol = inv.apply(f.o);
            const Vec3 al = inv.applyDir(f.a);
            for (const auto& nf : c.state->names.faces) {
                const auto& sh = c.state->bodies.at(size_t(nf.body)).shape;
                const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(sh, nf.face);
                if (si.kind != kernel::SurfaceInfo::Kind::Plane) continue;
                const Vec3 n = si.dir.normalized();
                if (std::abs(n.dot(al)) < 1 - 1e-6 || std::abs((ol - si.point).dot(n)) > EXPLODE_FASTENER_TOL) continue;
                const double dist = kernel::geometry(k).distanceToFace(sh, nf.face, ol);
                if (dist <= EXPLODE_FASTENER_GAP * f.d && dist < bestDist) bestDist = dist, best = c.pattern.empty() ? topInstanceOf(c.path) : childRecord(c.path);
            }
        }
        if (best.empty() && asmEl && f.e->depth == 0)
            for (const auto& m : asmEl->mates()) {
                if (m.suppressed()) continue;
                std::string own, other;
                for (const auto& r : m.refs()) (refTopInstance(r) == f.e->path ? own : other) = refTopInstance(r);
                const InstanceEntry* o = other.empty() ? nullptr : st.find(other);
                if (!own.empty() && o && !isFastener(*o)) return other;
            }
        return best;
    };
    std::vector<ExplodedFastener> out;
    for (const auto& sk : stacks) {
        const std::string att = attachedOf(fs[sk.front()]);
        double acc = 0;
        for (size_t i : sk) {
            const F& f = fs[i];
            out.push_back({f.e->path, att, (f.below + EXPLODE_FASTENER_GAP * f.d + acc) * f.a});
            acc += EXPLODE_FASTENER_GAP * f.d;
        }
    }
    return out;
}

namespace {
Motion3 followMove(const ExplodedFastener& f, const AssemblyState& assembled, const std::map<std::string, Motion3>& X) {
    Motion3 E;
    if (const auto it = X.find(f.attached); !f.attached.empty() && it != X.end())
        if (const InstanceEntry* t = assembled.find(f.attached)) E = it->second * inverse(t->world);
    return Motion3{Eigen::Matrix3d::Identity(), f.shift} * E;
}

std::map<std::string, Motion3> childRecords(const doc::Exploded* xv, const AssemblyState& st) {
    std::map<std::string, Motion3> out;
    if (!xv || !xv->placements()) return out;
    for (const auto& p : *xv->placements()) {
        const InstanceEntry* e = st.find(p.instance);
        if (!e || e->pattern.empty() || childRecord(e->path) != e->path) continue;
        Motion3 m = motionOf(p.position, p.rotation);
        m.R = e->world.R;
        out[p.instance] = m;
    }
    return out;
}

std::optional<Motion3> childExploded(const InstanceEntry& e, const AssemblyState& assembled, const std::map<std::string, Motion3>& E,
                                     const std::map<std::string, Motion3>& records) {
    const std::string r = childRecord(e.path);
    if (const auto it = records.find(r); it != records.end())
        if (const InstanceEntry* h = assembled.find(r)) return it->second * inverse(h->world) * e.world;
    const InstanceEntry* src = assembled.find(e.copyOf);
    const auto it = E.find(topInstanceOf(e.copyOf));
    if (!src || it == E.end()) return std::nullopt;
    const Motion3 G = e.world * inverse(src->world);
    return G * it->second * src->world;
}

std::map<std::string, Motion3> withChildren(std::map<std::string, Motion3> X, const AssemblyState& assembled,
                                            const std::map<std::string, Motion3>& records) {
    std::map<std::string, Motion3> E;
    for (const auto& [t, m] : X)
        if (const InstanceEntry* e = assembled.find(t); e && e->pattern.empty()) E[t] = m * inverse(e->world);
    for (const auto& e : assembled.instances)
        if (!e.pattern.empty() && childRecord(e.path) == e.path)
            if (const auto m = childExploded(e, assembled, E, records)) X[e.path] = *m;
    return X;
}
}

ExplodedStart autoExplode(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                          const expr::DocumentUnits& units, const AssemblyState& st) {
    ExplodedStart out;
    std::map<std::string, ExplodedFastener> follow;
    for (auto& f : explodedFasteners(k, st, &asmEl))
        if (const InstanceEntry* e = st.find(f.path); e && e->depth == 0) follow[f.path] = f;
    const BBox3 all = worldBox(k, st, {});
    const Vec3 C = all.isEmpty() ? Vec3::Zero() : Vec3(all.center());
    const double L = all.isEmpty() ? 1.0 : std::max(1.0, all.diagonal().norm());
    for (const auto& in : asmEl.instances()) {
        const InstanceEntry* e = st.find(in.id());
        if (!e || e->depth != 0) continue;
        out.placements[in.id()] = e->world;
        if (e->fixed || e->suppressed || e->error || follow.count(in.id())) continue;
        const BBox3 bb = worldBox(k, st, in.id());
        if (bb.isEmpty()) continue;
        const Vec3 c = bb.center();
        std::optional<Vec3> axis, normal;
        for (const auto& m : asmEl.mates()) {
            if (m.suppressed()) continue;
            const MateStatus* ms = st.mate(m.id());
            if (ms && ms->error) continue;
            int own = 0;
            std::optional<MatePrimitive> prim;
            for (const auto& r : m.refs()) {
                auto mp = matePrimitive(k, st, r);
                if (mp && mp->first == in.id()) {
                    ++own;
                    prim = mp->second;
                }
            }
            if (own != 1 || !prim) continue;
            const Vec3 w = e->world.applyDir(prim->w).normalized();
            if (!axis && (prim->kind == MatePrimitive::Kind::Axis || prim->kind == MatePrimitive::Kind::Line)) axis = w;
            if (!normal && prim->kind == MatePrimitive::Kind::Plane) normal = w;
        }
        Vec3 d = axis ? *axis : normal ? *normal : Vec3::UnitZ();
        if (!axis && !normal && (c - C).norm() > 1e-9 * L) d = (c - C).normalized();
        if ((c - C).dot(d) < 0) d = -d;
        const Vec3 delta = d * (EXPLODE_GAP * L + EXPLODE_SCALE * std::max(0.0, (c - C).dot(d)));
        out.placements[in.id()] = Motion3{Eigen::Matrix3d::Identity(), delta} * e->world;
    }
    const std::map<std::string, Motion3> attached = withChildren(out.placements, st, {});
    for (const auto& [path, f] : follow) out.placements[path] = followMove(f, st, attached) * st.find(path)->world;
    AssemblyState moved = st;
    moveTopInstances(moved, out.placements);
    std::map<std::string, double> res;
    solveMates(k, asmEl, vars, units, moved, std::nullopt, &res);
    for (const auto& m : asmEl.mates())
        if (auto it = res.find(m.id()); it != res.end() && it->second > EXPLODE_RESIDUAL_TOL) out.suppressedMates.push_back(m.id());
    return out;
}

void moveTopInstances(AssemblyState& st, const std::map<std::string, Motion3>& X) {
    for (const auto& [top, Xt] : X) {
        const InstanceEntry* t = st.find(top);
        if (!t || t->depth != 0 || !t->pattern.empty() || !t->connection.empty()) continue;
        const Motion3 E = Xt * inverse(t->world);
        for (auto& e : st.instances)
            if (e.pattern.empty() && e.connection.empty() && under(e.path, top)) e.world = E * e.world;
    }
}

AssemblyState explodedSolve(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                            const expr::DocumentUnits& units, const AssemblyState& st, bool& autoComputed,
                            std::vector<std::string>& autoSuppressed) {
    std::map<std::string, Motion3> X;
    std::vector<std::string> S;
    bool newPlaced = false;
    autoComputed = false;
    autoSuppressed.clear();
    const doc::Exploded* xv = asmEl.explodedView();
    if (!xv || !xv->placements()) {
        ExplodedStart xs = autoExplode(k, asmEl, vars, units, st);
        X = std::move(xs.placements);
        S = xs.suppressedMates;
        autoComputed = true;
        autoSuppressed = S;
    } else {
        for (const auto& p : *xv->placements()) {
            Motion3 m = motionOf(p.position, p.rotation);
            if (const InstanceEntry* e = st.find(p.instance); e && e->depth == 0) m.R = e->world.R;
            X[p.instance] = m;
        }
        S = xv->suppressedMates();
        if (const auto& K = xv->knownMates()) {
            std::map<std::string, bool> allNew;
            for (const auto& m : asmEl.mates()) {
                if (m.suppressed()) continue;
                const bool fresh = std::find(K->begin(), K->end(), m.id()) == K->end();
                for (const auto& r : m.refs()) {
                    const std::string top = refTopInstance(r);
                    if (top.empty()) continue;
                    auto [it, inserted] = allNew.emplace(top, fresh);
                    if (!inserted) it->second = it->second && fresh;
                }
            }
            std::set<std::string> fresh;
            for (const auto& [top, all] : allNew) {
                const InstanceEntry* e = st.find(top);
                if (all && e && e->depth == 0 && !e->fixed && !e->suppressed && !e->error && e->pattern.empty() && e->connection.empty() &&
                    !isLibraryFastener(*e))
                    fresh.insert(top);
            }
            if (!fresh.empty()) {
                ExplodedStart xs = autoExplode(k, asmEl, vars, units, st);
                for (const auto& t : fresh)
                    if (const auto it = xs.placements.find(t); it != xs.placements.end()) X[t] = it->second;
                for (const auto& id : xs.suppressedMates) {
                    if (std::find(S.begin(), S.end(), id) != S.end()) continue;
                    const auto m = std::find_if(asmEl.mates().begin(), asmEl.mates().end(), [&](const doc::Mate& x) { return x.id() == id; });
                    if (m != asmEl.mates().end() && std::any_of(m->refs().begin(), m->refs().end(), [&](const std::string& r) { return fresh.count(refTopInstance(r)) > 0; }))
                        S.push_back(id);
                }
                newPlaced = true;
                autoSuppressed = S;
            }
        }
    }
    std::vector<ExplodedFastener> followers;
    for (auto& f : explodedFasteners(k, st, &asmEl)) {
        const InstanceEntry* e = st.find(f.path);
        if (!e || e->depth != 0) continue;
        const bool own = !autoComputed && xv && xv->placements() &&
                         std::any_of(xv->placements()->begin(), xv->placements()->end(), [&](const doc::ExplodedPlacement& p) { return p.instance == f.path; });
        if (!own) followers.push_back(f);
    }
    AssemblyState c = st;
    moveTopInstances(c, X);
    doc::Element el = asmEl;
    if (el.explodedViews().empty()) el.explodedViews().emplace_back();
    el.explodedView()->suppressedMates() = S;
    el = explodedMateElement(el);
    for (auto& m : el.mates())
        for (const auto& r : m.refs())
            if (const InstanceEntry* e = st.find(refTopInstance(r)); e && isLibraryFastener(*e)) m.suppressed() = true;
    MateSolveOptions o;
    o.translationOnly = true;
    solveMates(k, el, vars, units, c, std::nullopt, nullptr, o);
    std::map<std::string, Motion3> Xs;
    for (const auto& e : c.instances)
        if (e.depth == 0) Xs[e.path] = e.world;
    Xs = withChildren(std::move(Xs), st, autoComputed ? std::map<std::string, Motion3>{} : childRecords(xv, st));
    std::map<std::string, Motion3> Xf;
    for (const auto& f : followers) {
        Xf[f.path] = followMove(f, st, Xs) * st.find(f.path)->world;
        c.explodedFollow[f.path] = f.attached;
    }
    for (auto& e : c.instances)
        if (Xf.count(e.path)) e.freeDof = -1;
    moveTopInstances(c, Xf);
    c.explodedNew = newPlaced;
    return c;
}

AssemblyPtr applyExploded(const kernel::Kernel& k, const doc::Element& asmEl, const AssemblyState& final, const AssemblyState& solved,
                          bool autoComputed, const std::vector<std::string>& autoSuppressed) {
    auto a = std::make_shared<AssemblyState>(final);
    a->assembled = std::make_shared<AssemblyState>(final);
    std::map<std::string, Motion3> E;
    std::map<std::string, Motion3> Xs;
    for (const auto& e : final.instances)
        if (e.depth == 0 && e.pattern.empty() && e.connection.empty())
            if (const InstanceEntry* s = solved.find(e.path)) E[e.path] = s->world * inverse(e.world), Xs[e.path] = s->world;
    a->explodedFollow = solved.explodedFollow;
    const doc::Exploded* xv = asmEl.explodedView();
    const std::map<std::string, Motion3> R = autoComputed ? std::map<std::string, Motion3>{} : childRecords(xv, final);
    Xs = withChildren(std::move(Xs), final, R);
    std::map<std::string, Motion3> C;
    for (const auto& f : explodedFasteners(k, final, &asmEl)) {
        const InstanceEntry* e = final.find(f.path);
        if (!e || e->connection.empty()) continue;
        const doc::ExplodedPlacement* own = nullptr;
        if (!autoComputed && xv && xv->placements())
            for (const auto& p : *xv->placements())
                if (p.instance == f.path) own = &p;
        if (own) {
            C[f.path] = Motion3{Eigen::Matrix3d::Identity(), Vec3(own->position[0], own->position[1], own->position[2]) - e->world.t};
        } else {
            C[f.path] = followMove(f, final, Xs);
            a->explodedFollow[f.path] = f.attached;
        }
    }
    auto place = [&](InstanceEntry& e) {
        if (!e.connection.empty()) {
            if (const auto it = C.find(e.path); it != C.end()) e.world = it->second * e.world;
            return;
        }
        if (!e.pattern.empty()) {
            if (const auto m = childExploded(e, final, E, R)) e.world = *m;
            return;
        }
        if (const auto it = E.find(topInstanceOf(e.path)); it != E.end()) e.world = it->second * e.world;
        if (e.depth == 0)
            if (const InstanceEntry* s = solved.find(e.path)) e.freeDof = s->freeDof;
    };
    for (auto& e : a->instances) {
        const Motion3 w0 = e.world;
        place(e);
        a->explodedMove[e.path] = e.world * inverse(w0);
    }
    a->dof = solved.dof;
    a->exploded = true;
    a->explodedAuto = autoComputed;
    a->explodedNew = solved.explodedNew;
    a->explodedSuppressed = autoSuppressed;
    return a;
}

}
