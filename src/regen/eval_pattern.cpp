// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/regen.h"
#include "regen/sketch_free_curve.h"
#include "regen/section_cut.h"
#include "regen/eval_common.h"
#include "regen/refs.h"
#include "regen/resolve_axis.h"
#include "regen/flat_pattern.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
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

namespace detail {

std::vector<std::pair<std::string, size_t>> patternSourceIds(Ctx& c) {
    const Json& d = c.f.pattern()->def();
    std::vector<std::pair<std::string, size_t>> ids;
    for (size_t i = 0; i < d["features"].size(); ++i) {
        const std::string id = d["features"][i];
        bool seen = false;
        for (const auto& x : ids) seen = seen || x.first == id;
        if (!seen) ids.push_back({id, i});
    }
    const auto& el = c.d.active();
    std::stable_sort(ids.begin(), ids.end(), [&](const auto& a, const auto& b) { return el.indexOf(a.first) < el.indexOf(b.first); });
    return ids;
}

std::optional<std::vector<PatternInstance>> patternInstances(Ctx& c, const PartState& in) {
    const Json& d = c.f.pattern()->def();
    const bool mirror = c.f.type() == doc::FeatureType::Mirror;
    const std::string mode = mirror ? std::string("mirror") : d["mode"].get<std::string>();
    std::vector<PatternInstance> inst;
    auto count = [&](const Json& j, const std::string& sub) -> std::optional<int> {
        const auto n = c.field(j.get<std::string>(), expr::DIMLESS, sub);
        if (!n) return std::nullopt;
        const double r = std::round(*n);
        if (std::abs(*n - r) > PATTERN_INT_TOL || r < 1 || r > PATTERN_MAX_INSTANCES) {
            c.badValue("count", *n, sub);
            return std::nullopt;
        }
        return static_cast<int>(r);
    };
    if (mirror) {
        const auto pl = refPlane(c, in, d["plane"], "/plane");
        if (!pl) return std::nullopt;
        const Vec3 n = pl->normal.normalized();
        const Eigen::Matrix3d R = reflectionMatrix(n);
        PatternInstance x;
        for (int r = 0; r < 3; ++r)
            for (int q = 0; q < 3; ++q) x.m.r[r * 3 + q] = R(r, q);
        x.m.t = 2 * n.dot(pl->origin) * n;
        inst.push_back(x);
    } else if (mode == "linear") {
        const Json& dirs = d["directions"];
        std::vector<Vec3> step;
        std::vector<int> n;
        for (size_t i = 0; i < dirs.size(); ++i) {
            const std::string sub = "/directions/" + std::to_string(i);
            const auto l = resolveAxis(c, in, dirs[i]["ref"], sub + "/ref", AxisField{AXIS_ANY | AXIS_NORMAL, "ref", {}});
            const auto cnt = count(dirs[i]["count"], sub + "/count");
            auto sp = c.field(dirs[i]["spacing"].get<std::string>(), expr::LENGTH, sub + "/spacing");
            if (sp && *sp <= 0) {
                c.badValue("spacing", *sp, sub + "/spacing");
                sp.reset();
            }
            if (!l || !cnt || !sp) continue;
            const bool rev = dirs[i].contains("reverse") && dirs[i]["reverse"].get<bool>();
            step.push_back(l->dir * (rev ? -*sp : *sp));
            n.push_back(*cnt);
        }
        if (c.hasError()) return std::nullopt;
        const int n2 = n.size() > 1 ? n[1] : 1;
        for (int j = 0; j < n2; ++j)
            for (int i = 0; i < n[0]; ++i) {
                if (i == 0 && j == 0) continue;
                PatternInstance x;
                x.m.t = double(i) * step[0] + (n.size() > 1 ? Vec3(double(j) * step[1]) : Vec3::Zero());
                x.label = n.size() > 1 ? std::to_string(i) + "_" + std::to_string(j) : std::to_string(i);
                inst.push_back(x);
            }
    } else if (mode == "points" || mode == "table" || mode == "curve" || mode == "fill") {
        Point3 ref = Point3::Zero();
        bool found = false;
        for (const auto& [id, i] : patternSourceIds(c))
            if (auto it = in.tools.find(id); it != in.tools.end()) {
                const BBox3 b = kernel::measure(c.k).bbox(it->second.shape);
                if (!b.isEmpty()) ref = b.center();
                found = true;
                break;
            }
        if (!found && d.value("body", false)) {
            BBox3 b;
            for (const Body& x : in.bodies) b.extend(kernel::measure(c.k).bbox(x.shape));
            if (!b.isEmpty()) ref = b.center();
        }
        if (mode == "curve" || mode == "fill") {
            auto r = curveFillInstances(c, in, ref);
            if (!r) return std::nullopt;
            inst = std::move(*r);
        } else if (mode == "points") {
            std::vector<Point3> taken;
            const std::string sk = d.value("sketch", std::string());
            auto it = in.sketches.find(sk);
            const doc::FeaturePtr skf = sk.empty() ? nullptr : c.d.active().find(sk);
            if (!sk.empty() && (it == in.sketches.end() || !skf || !skf->sketchData())) {
                c.error(Error("REGEN_INPUT_ERROR").with("id", sk), "/sketch");
                return std::nullopt;
            }
            if (d.contains("refPoints"))
                for (size_t ri = 0; ri < d["refPoints"].size(); ++ri) {
                    const std::string pid = d["refPoints"][ri];
                    const auto pt = in.points.find(pid);
                    if (pt == in.points.end()) {
                        c.error(Error("REGEN_INPUT_ERROR").with("id", pid), "/refPoints/" + std::to_string(ri));
                        return std::nullopt;
                    }
                    const Point3& p = pt->second;
                    const double tol = PATTERN_POINT_TOL * std::max(1.0, p.norm());
                    bool dup = (p - ref).norm() <= tol;
                    for (const auto& q : taken) dup = dup || (q - p).norm() <= tol;
                    if (dup) continue;
                    taken.push_back(p);
                    PatternInstance x;
                    x.m.t = p - ref;
                    x.label = pid;
                    inst.push_back(x);
                }
            if (!sk.empty()) {
            const auto& fr = it->second.frame;
            const auto& pts = it->second.result.state.points;
            const Vec3 n = fr.normal.normalized();
            for (const auto& e : skf->sketchData()->entities) {
                if (e.type != sketch::EntityType::Point || e.construction || !pts.count(e.id)) continue;
                const Point3 p = fr.toWorld(pts.at(e.id));
                Vec3 t = p - ref;
                t -= t.dot(n) * n;
                const double tol = PATTERN_POINT_TOL * std::max(1.0, p.norm());
                if (t.norm() <= tol) continue;
                bool dup = false;
                for (const auto& q : taken) dup = dup || (q - p).norm() <= tol;
                if (dup) continue;
                taken.push_back(p);
                PatternInstance x;
                x.m.t = t;
                x.label = e.id;
                inst.push_back(x);
            }
            }
        } else {
            const auto pl = refPlane(c, in, d["plane"], "/plane");
            if (!pl) return std::nullopt;
            const Vec3 X = pl->x.normalized(), Y = pl->y.normalized(), N = pl->normal.normalized();
            const Vec3 rl = ref - pl->origin;
            const double u = rl.dot(X), v = rl.dot(Y), w = rl.dot(N);
            const Json& rows = d["rows"];
            for (size_t i = 0; i < rows.size(); ++i) {
                const std::string sub = "/rows/" + std::to_string(i);
                const Json& r = rows[i];
                auto val = [&](const char* key, expr::Expected e) -> std::optional<double> {
                    if (!r.contains(key)) return std::nullopt;
                    return c.field(r[key].get<std::string>(), e, sub + "/" + key);
                };
                const bool blank = [&] {
                    for (const char* key : {"x", "y"})
                        if (!r.contains(key) || r[key].get<std::string>().find_first_not_of(" \t") == std::string::npos) return true;
                    return false;
                }();
                if (blank) {
                    c.error(Error("REGEN_BAD_VALUE").with("name", std::string("rows")).with("index", double(i + 1)), sub);
                    return std::nullopt;
                }
                const auto x = val("x", expr::LENGTH), y = val("y", expr::LENGTH);
                const auto z = val("z", expr::LENGTH);
                const auto a = val("angle", expr::ANGLE);
                if (c.hasError()) return std::nullopt;
                const double th = a.value_or(0.0);
                Eigen::Matrix3d K;
                K << 0, -N.z(), N.y(), N.z(), 0, -N.x(), -N.y(), N.x(), 0;
                const Eigen::Matrix3d R = Eigen::Matrix3d::Identity() * std::cos(th) + K * std::sin(th) + (1 - std::cos(th)) * N * N.transpose();
                PatternInstance pi;
                for (int rr = 0; rr < 3; ++rr)
                    for (int q = 0; q < 3; ++q) pi.m.r[rr * 3 + q] = R(rr, q);
                const Vec3 move = (*x - u) * X + (*y - v) * Y + (z ? (*z - w) : 0.0) * N;
                pi.m.t = ref - R * ref + move;
                pi.label = std::to_string(i + 1);
                inst.push_back(pi);
            }
        }
    } else {
        const std::optional<RefAxis> ax = resolveAxis(c, in, d["axis"], "/axis", AxisField{});
        const auto cnt = count(d["count"], "/count");
        auto ang = c.field(d["angle"].get<std::string>(), expr::ANGLE, "/angle");
        if (ang && (*ang <= 0 || *ang > 2 * PI + PATTERN_INT_TOL)) {
            c.badValue("angle", *ang, "/angle");
            ang.reset();
        }
        if (!ax || !cnt || !ang) return std::nullopt;
        const bool full = std::abs(*ang - 2 * PI) <= PATTERN_INT_TOL;
        const double delta = full ? *ang / *cnt : (*cnt > 1 ? *ang / (*cnt - 1) : 0.0);
        const bool rev = d.contains("reverse") && d["reverse"].get<bool>();
        const Vec3 k = ax->dir;
        for (int i = 1; i < *cnt; ++i) {
            const double th = (rev ? -1.0 : 1.0) * i * delta;
            Eigen::Matrix3d K;
            K << 0, -k.z(), k.y(), k.z(), 0, -k.x(), -k.y(), k.x(), 0;
            const Eigen::Matrix3d R = Eigen::Matrix3d::Identity() * std::cos(th) + K * std::sin(th) + (1 - std::cos(th)) * k * k.transpose();
            PatternInstance x;
            for (int r = 0; r < 3; ++r)
                for (int q = 0; q < 3; ++q) x.m.r[r * 3 + q] = R(r, q);
            x.m.t = ax->point - R * ax->point;
            x.label = std::to_string(i);
            inst.push_back(x);
        }
    }
    if (!mirror && d.contains("skip") && d["skip"].is_array()) {
        std::set<std::string> skip;
        for (const auto& x : d["skip"])
            if (x.is_string()) skip.insert(x.get<std::string>());
        std::erase_if(inst, [&](const PatternInstance& x) { return skip.count(x.label) > 0; });
    }
    if (inst.empty()) {
        c.warning(Error("REGEN_NO_EFFECT").with("name", std::string("pattern")));
        return std::nullopt;
    }
    return inst;
}

bool rebuildsCopies(const doc::Feature& f) {
    if (f.suppressed()) return false;
    if (const auto* x = f.extrude()) {
        auto bodyEnd = [](const std::string& t) { return t == "throughAll" || t == "throughAllBoth" || t == "upTo" || t == "upToNext"; };
        return x->startFrom().is_null() && x->targets().empty() && (bodyEnd(x->endType()) || bodyEnd(x->end2Type()));
    }
    if (f.type() == doc::FeatureType::Hole && f.pattern()) {
        const Json& d = f.pattern()->def();
        return d.contains("end") && d["end"].value("type", std::string()) == "throughAll" && !d.contains("targets") && !d.contains("cut");
    }
    return false;
}

std::string rebuildSketch(const doc::Feature& f) {
    if (const auto* x = f.extrude()) return x->sketch();
    if (f.pattern()) return f.pattern()->def().value("sketch", std::string());
    return {};
}

void moveSketch(SketchEntry& se, const kernel::Motion& m) {
    const Eigen::Matrix3d R = rotationOf(m);
    const bool reflected = R.determinant() < 0;
    se.frame.origin = applyMotion(m, se.frame.origin);
    se.frame.x = R * se.frame.x, se.frame.y = R * se.frame.y, se.frame.normal = R * se.frame.normal;
    for (auto& w : se.curves) {
        w.a = applyMotion(m, w.a), w.b = applyMotion(m, w.b), w.center = applyMotion(m, w.center);
        w.axis = reflected ? Vec3(-(R * w.axis)) : Vec3(R * w.axis);
    }
}

namespace {

kernel::Motion composed(const kernel::Motion& m2, const kernel::Motion& m1) {
    const Eigen::Matrix3d R = rotationOf(m2) * rotationOf(m1);
    kernel::Motion out;
    for (int i = 0; i < 9; ++i) out.r[size_t(i)] = R(i / 3, i % 3);
    out.t = rotationOf(m2) * m1.t + m2.t;
    return out;
}

}

namespace {

std::optional<ThreadEntry> threadOnWall(const kernel::Kernel& k, const PartState& p, const std::string& feature, const ThreadEntry& t) {
    const std::string prefix = feature + ".";
    double t0 = 1e300, t1 = -1e300;
    for (const auto& fe : p.names.faces) {
        if (fe.full.rfind(prefix, 0) != 0) continue;
        const auto& sh = p.bodies.at(fe.body).shape;
        const auto si = kernel::geometry(k).faceSurface(sh, fe.face);
        if (si.kind != kernel::SurfaceInfo::Kind::Cylinder || std::abs(si.radius - t.radius) > 1e-6) continue;
        if (si.dir.cross(t.dir).norm() > 1e-9 || (t.origin - si.point).cross(si.dir).norm() > 1e-6) continue;
        if (auto rg = kernel::axialRange(k, sh, fe.face, t.origin, t.dir)) t0 = std::min(t0, rg->first), t1 = std::max(t1, rg->second);
    }
    if (!(t1 > t0)) return std::nullopt;
    ThreadEntry out = t;
    out.origin = t.origin + t0 * t.dir;
    out.length = t1 - t0;
    return out;
}

}

namespace {

std::set<std::string> toolThreadFeatures(Ctx& c, const PartState& in, const std::string& src) {
    std::set<std::string> bases;
    for (int k = 1;; ++k) {
        const auto it = in.tools.find(k == 1 ? src : src + "#" + std::to_string(k));
        if (it == in.tools.end()) break;
        bases.insert(it->second.bases.begin(), it->second.bases.end());
    }
    std::set<std::string> out;
    if (bases.empty()) return out;
    const doc::Element& el = c.d.active();
    const int self = el.indexOf(c.f.id());
    for (int i = 0; i < self && i < int(el.features().size()); ++i) {
        const doc::Feature& f = *el.features()[size_t(i)];
        if (f.type() != doc::FeatureType::Thread || f.suppressed() || !f.pattern()) continue;
        const Json& d = f.pattern()->def();
        if (!d.contains("face") || !d["face"].is_string()) continue;
        const auto r = resolveRef(c.k, in, d["face"].get<std::string>(), naming::EntityKind::Face, SplitPolicy::None);
        if (r.fate != naming::RefFate::Resolved) continue;
        bool onTool = false;
        for (const auto& e : r.entities) onTool = onTool || bases.count(in.names.faces.at(size_t(e.index)).base) > 0;
        if (onTool) out.insert(f.id());
    }
    return out;
}

}

void copyFeatureState(Ctx& c, const PartState& in, PartState& st, const std::string& src, const std::string& dst,
                      const std::vector<PatternInstance>& inst, bool mirrored) {
    if (!st.assemblyParts.empty()) {
        for (auto& part : st.assemblyParts) {
            std::vector<ThreadEntry> add;
            const Motion3 toLocal = inverse(part.world);
            for (const auto& from : in.assemblyParts)
                for (const auto& t : from.local->threads) {
                    if (t.feature != src) continue;
                    for (const PatternInstance& x : inst) {
                        const Eigen::Matrix3d R = rotationOf(x.m);
                        ThreadEntry tc = t;
                        tc.feature = dst;
                        tc.origin = toLocal.apply(R * from.world.apply(t.origin) + x.m.t);
                        tc.dir = toLocal.applyDir(R * from.world.applyDir(t.dir));
                        if (mirrored) tc.left = !t.left;
                        auto on = threadOnWall(c.k, *part.local, dst, tc);
                        if (!on) continue;
                        const bool seen = std::any_of(add.begin(), add.end(), [&](const ThreadEntry& e) {
                            return (e.origin - on->origin).norm() < 1e-6 && e.dir.dot(on->dir) > 0;
                        });
                        if (!seen) add.push_back(std::move(*on));
                    }
                }
            if (add.empty()) continue;
            auto local = std::make_shared<PartState>(*part.local);
            for (auto& t : add) local->threads.push_back(std::move(t));
            part.local = local;
        }
        return;
    }
    std::vector<ThreadEntry> threads;
    std::vector<GearEntry> gears;
    std::vector<SpringEntry> springs;
    const std::set<std::string> onTool = toolThreadFeatures(c, in, src);
    for (const PatternInstance& x : inst) {
        const Eigen::Matrix3d R = rotationOf(x.m);
        for (const auto& t : in.threads)
            if (t.feature == src || onTool.count(t.feature)) {
                ThreadEntry tc = t;
                tc.feature = dst;
                tc.origin = R * t.origin + x.m.t;
                tc.dir = R * t.dir;
                if (mirrored) tc.left = !t.left;
                threads.push_back(tc);
            }
        for (const auto& g : in.gears)
            if (g.feature == src) {
                GearEntry gc = g;
                gc.feature = dst;
                gc.origin = R * g.origin + x.m.t;
                gc.dir = R * g.dir;
                gc.ref = R * g.ref;
                if (mirrored && g.form.empty()) {
                    gc.origin += g.width * gc.dir;
                    gc.dir = -gc.dir;
                }
                if (mirrored && g.beta > 0) gc.left = !g.left;
                if (!g.fill.null())
                    if (auto r = kernel::build(c.k).transform(g.fill, x.m, c.cancel)) gc.fill = r->shape;
                gears.push_back(std::move(gc));
            }
        for (const auto& sp : in.springs)
            if (sp.feature == src) {
                SpringEntry sc = sp;
                sc.feature = dst;
                sc.origin = R * sp.origin + x.m.t;
                sc.dir = R * sp.dir;
                springs.push_back(std::move(sc));
            }
    }
    for (auto& t : threads) st.threads.push_back(std::move(t));
    for (auto& g : gears) st.gears.push_back(std::move(g));
    for (auto& sp : springs) st.springs.push_back(std::move(sp));
}

bool restoreWithinCopies(Ctx& c, PartState& st, const ToolEntry& src, const ToolBuild& copies, ToolEntry& entry) {
    if (src.removed.null() || copies.shape.null()) {
        entry.removed = src.removed, entry.removedBases = src.removedBases;
        c.warning(Error("REGEN_NO_EFFECT").with("name", src.operation));
        return true;
    }
    auto back = kernel::booleans(c.k).boolean(kernel::BoolKind::Intersect, src.removed, copies.shape, c.cancel);
    auto rest = kernel::booleans(c.k).boolean(kernel::BoolKind::Subtract, src.removed, copies.shape, c.cancel);
    if (!back || !rest) {
        c.kernelError(!back ? back.error() : rest.error());
        return false;
    }
    c.kernelWarnings(back->warnings);
    const std::vector<naming::InputNames> ins = {inputOf(src.removedBases), inputOf(copies.bases)};
    if (!kernel::booleans(c.k).components(rest->shape).empty()) {
        entry.removed = rest->shape;
        entry.removedBases = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *rest, ins);
    }
    if (kernel::booleans(c.k).components(back->shape).empty()) {
        c.warning(Error("REGEN_NO_EFFECT").with("name", src.operation));
        return true;
    }
    std::vector<Error> nw;
    ToolBuild add;
    add.shape = back->shape;
    add.bases = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *back, ins, &nw);
    add.ok = true;
    for (auto& w : nw) c.warning(w);
    return applyOperation(c, st, "add", add);
}

bool evalPattern(Ctx& c, const PartState& in, PartState& st, kernel::Shape& preview, const RebuildTool& rebuild) {
    const bool mirror = c.f.type() == doc::FeatureType::Mirror;
    const auto ids = patternSourceIds(c);
    std::vector<const ToolEntry*> sources;
    std::vector<std::string> threadKeys;
    std::vector<std::string> sourceIds;
    std::vector<std::string> dressIds;
    struct Step {
        bool dress = false;
        size_t index = 0;
    };
    std::vector<Step> steps;
    const doc::Element& el = c.d.active();
    for (const auto& [id, i] : ids) {
        auto it = in.tools.find(id);
        if (it != in.tools.end()) {
            steps.push_back({false, sources.size()});
            sources.push_back(&it->second);
            threadKeys.push_back(id);
            sourceIds.push_back(id);
            for (int k = 2;; ++k) {
                auto more = in.tools.find(id + "#" + std::to_string(k));
                if (more == in.tools.end()) break;
                steps.push_back({false, sources.size()});
                sources.push_back(&more->second);
                threadKeys.push_back({});
                sourceIds.push_back(id);
            }
        }
        const size_t dressBefore = dressIds.size();
        if (in.dresses.count(id)) dressIds.push_back(id);
        for (int k = 2; in.dresses.count(id + "#d" + std::to_string(k)); ++k) dressIds.push_back(id + "#d" + std::to_string(k));
        for (size_t j = dressBefore; j < dressIds.size(); ++j) steps.push_back({true, j});
        if (it != in.tools.end() || dressIds.size() > dressBefore) continue;
        const int at = el.indexOf(id), self = el.indexOf(c.f.id());
        const doc::Feature* sf = at >= 0 ? el.features()[size_t(at)].get() : nullptr;
        if (sf && !sf->suppressed() && at < self)
            c.error(Error("REGEN_PATTERN_SOURCE_NOT_REPEATED").with("id", id), "/features/" + std::to_string(i));
        else
            c.error(Error("REGEN_INPUT_ERROR").with("id", id), "/features/" + std::to_string(i));
    }
    std::vector<ToolEntry> bodySources;
    if (c.f.pattern()->def().value("body", false)) {
        bodySources.reserve(in.bodies.size());
        for (const Body& b : in.bodies) bodySources.push_back({b.shape, b.bases, "add"});
        for (const auto& b : bodySources) {
            steps.push_back({false, sources.size()});
            sources.push_back(&b);
            threadKeys.push_back({});
            sourceIds.push_back("body");
        }
        if (sources.empty()) {
            c.warning(Error("REGEN_NO_EFFECT").with("name", std::string("pattern")));
            return false;
        }
    }
    if (c.hasError()) return false;
    const auto instances = patternInstances(c, in);
    if (!instances) return false;
    const std::vector<PatternInstance>& inst = *instances;
    std::vector<kernel::Shape> previews;
    std::vector<std::string> noEffect;
    std::string noEffectOp;
    std::vector<char> cutHit(inst.size(), 0);
    bool anyCut = false;
    auto copyHits = [&](const kernel::Shape& copy) {
        const BBox3 cb = kernel::measure(c.k).bbox(copy);
        const double cv = kernel::mass(c.k).volume(copy);
        for (const Body& b : in.bodies) {
            if (!cb.intersects(kernel::measure(c.k).bbox(b.shape))) continue;
            auto r = kernel::booleans(c.k).boolean(kernel::BoolKind::Intersect, b.shape, copy, c.cancel);
            if (!r) return true;
            if (kernel::mass(c.k).volume(r->shape) > PATTERN_MISS_VOLUME_TOL * std::max(cv, 1e-300)) return true;
        }
        return false;
    };
    if (mirror && c.f.pattern()->def().value("mirrorOnly", false)) {
        st.bodies.clear();
        st.threads.clear(), st.gears.clear(), st.sprockets.clear(), st.pulleys.clear(), st.springs.clear(), st.dresses.clear();
    }
    std::vector<std::pair<std::string, kernel::Motion>> motions;
    for (const PatternInstance& x : inst) motions.emplace_back(x.label, x.m);
    auto repeatDressSource = [&](size_t j) {
        const std::string& id = dressIds[j];
        const std::string shown = id.substr(0, id.find("#d"));
        std::vector<std::string> skipped;
        if (!repeatDress(c, st, c.f.id(), in.dresses.at(id), motions, skipped)) return false;
        if (!skipped.empty()) c.warning(Error("REGEN_PATTERN_DRESS_SKIPPED").with("id", shown).with("actual", double(skipped.size())).with("ids", skipped));
        DressEntry moved = in.dresses.at(id);
        moved.edges.clear();
        for (const auto& [label, m] : motions)
            for (auto e : in.dresses.at(id).edges) {
                const Point3 k0 = e.key;
                for (int r = 0; r < 3; ++r)
                    e.key[r] = m.r[size_t(3 * r)] * k0.x() + m.r[size_t(3 * r + 1)] * k0.y() + m.r[size_t(3 * r + 2)] * k0.z() + m.t[r];
                moved.edges.push_back(e);
            }
        st.dresses[j == 0 ? c.f.id() : c.f.id() + "#d" + std::to_string(j + 1)] = std::move(moved);
        return true;
    };
    for (const Step& step : steps) {
        if (step.dress) {
            if (!repeatDressSource(step.index)) return false;
            continue;
        }
        const size_t nth = step.index;
        const ToolEntry* src = sources[nth];
        ToolBuild tb;
        const bool cut = !mirror && src->operation == "cut";
        anyCut = anyCut || cut;
        std::vector<kernel::Shape> copies;
        std::vector<std::vector<std::string>> copyBases;
        copies.reserve(inst.size()), copyBases.reserve(inst.size());
        std::string rebuildId;
        std::vector<ToolEntry::RebuildCopy> baseCopies;
        if (rebuild && !src->rebuild.empty()) {
            rebuildId = src->rebuild, baseCopies = src->copies;
        } else if (rebuild && !threadKeys[nth].empty()) {
            const doc::FeaturePtr sf = el.find(threadKeys[nth]);
            if (sf && rebuildsCopies(*sf)) rebuildId = sf->id(), baseCopies = {ToolEntry::RebuildCopy{}};
        }
        std::vector<ToolEntry::RebuildCopy> madeCopies;
        bool upToNextSource = false;
        if (!rebuildId.empty())
            if (const doc::FeaturePtr sf = el.find(rebuildId); sf && sf->extrude())
                upToNextSource = sf->extrude()->endType() == "upToNext" || sf->extrude()->end2Type() == "upToNext";
        for (size_t xi = 0; !rebuildId.empty() && xi < inst.size(); ++xi) {
            const PatternInstance& x = inst[xi];
            for (const auto& bc : baseCopies) {
                const kernel::Motion m = composed(x.m, bc.m);
                Error err;
                auto t = rebuild(rebuildId, m, err);
                if (!t) {
                    if (err.code.empty()) {
                        c.cancelled = true;
                        return false;
                    }
                    if (upToNextSource && err.code == "REGEN_UP_TO_NOT_REACHED") continue;
                    err.path.reset();
                    c.error(err.with("label", x.label));
                    return false;
                }
                if (cut && !cutHit[xi] && copyHits(t->shape)) cutHit[xi] = 1;
                std::vector<std::string> bases = t->bases;
                for (auto& b : bases) {
                    if (b.empty()) continue;
                    for (const auto& [pf, label] : bc.names) b = label.empty() ? naming::mirrorBase(pf, b) : naming::copyBase(pf, label, b);
                    b = mirror ? naming::mirrorBase(c.f.id(), b) : naming::copyBase(c.f.id(), x.label, b);
                }
                copies.push_back(t->shape);
                copyBases.push_back(std::move(bases));
                ToolEntry::RebuildCopy made{m, bc.names};
                made.names.emplace_back(c.f.id(), mirror ? std::string() : x.label);
                madeCopies.push_back(std::move(made));
            }
        }
        for (size_t xi = 0; rebuildId.empty() && xi < inst.size(); ++xi) {
            const PatternInstance& x = inst[xi];
            struct Copy {
                kernel::Shape source;
                kernel::OpResult result;
            };
            KeyBytes kb;
            kb.add(std::string_view("copy")).add(static_cast<long long>(REGEN_ALGO_VERSION));
            kb.add(static_cast<long long>(reinterpret_cast<std::uintptr_t>(src->shape.data())));
            for (double v : x.m.r) kb.add(v);
            for (int a = 0; a < 3; ++a) kb.add(x.m.t[a]);
            Error failed;
            const auto copy = subResult<Copy>("copy", kb.hash(), [&]() -> std::shared_ptr<const Copy> {
                auto t = kernel::build(c.k).transform(src->shape, x.m, c.cancel);
                if (!t) {
                    failed = t.error();
                    return nullptr;
                }
                return std::make_shared<const Copy>(Copy{src->shape, std::move(t.value())});
            });
            if (!copy || !(copy->source == src->shape)) {
                c.kernelError(copy ? Error("KERNEL_INVALID_ARGUMENT") : failed);
                return false;
            }
            const kernel::OpResult* r = &copy->result;
            if (cut && !cutHit[xi] && copyHits(r->shape)) cutHit[xi] = 1;
            std::vector<std::string> bases(r->history.faceOrigins.size());
            for (size_t fi = 0; fi < bases.size(); ++fi)
                for (const auto& o : r->history.faceOrigins[fi])
                    if (o.kind == kernel::Origin::Kind::FromFace && o.input.face < static_cast<int>(src->bases.size()))
                        bases[fi] = mirror ? naming::mirrorBase(c.f.id(), src->bases[o.input.face])
                                           : naming::copyBase(c.f.id(), x.label, src->bases[o.input.face]);
            copies.push_back(r->shape);
            copyBases.push_back(std::move(bases));
        }
        if (speculative()) return false;
        if (!copies.empty()) {
            if (!uniteTool(c, copies, copyBases, tb)) return false;
            tb.ok = !tb.shape.null();
        }
        if (copies.empty()) {
            if (noEffectOp.empty()) noEffectOp = src->operation;
            if (std::find(noEffect.begin(), noEffect.end(), sourceIds[nth]) == noEffect.end()) noEffect.push_back(sourceIds[nth]);
            continue;
        }
        previews.push_back(tb.shape);
        const size_t before = c.messages.size();
        ToolEntry entry{tb.shape, tb.bases, src->operation, {}, {}, rebuildId, std::move(madeCopies)};
        if (src->operation == "intersect") {
            if (!restoreWithinCopies(c, st, *src, tb, entry)) return false;
        } else if (!applyOperation(c, st, src->operation, tb)) {
            return false;
        }
        const auto noEff = [](const Message& m) { return !m.error && m.e.code == "REGEN_NO_EFFECT"; };
        const auto from = c.messages.begin() + static_cast<std::ptrdiff_t>(before);
        if (std::any_of(from, c.messages.end(), noEff)) {
            c.messages.erase(std::remove_if(from, c.messages.end(), noEff), c.messages.end());
            if (noEffectOp.empty()) noEffectOp = src->operation;
            if (std::find(noEffect.begin(), noEffect.end(), sourceIds[nth]) == noEffect.end()) noEffect.push_back(sourceIds[nth]);
        }
        st.tools[nth == 0 ? c.f.id() : c.f.id() + "#" + std::to_string(nth + 1)] = std::move(entry);
        if (!threadKeys[nth].empty()) copyFeatureState(c, in, st, threadKeys[nth], c.f.id(), inst, mirror);
    }
    if (!noEffect.empty()) c.warning(Error("REGEN_NO_EFFECT").with("name", noEffectOp).with("ids", noEffect));
    if (anyCut) {
        std::vector<std::string> miss;
        for (size_t xi = 0; xi < inst.size(); ++xi)
            if (!cutHit[xi]) miss.push_back(inst[xi].label);
        if (!miss.empty() && miss.size() < inst.size())
            c.warning(Error("REGEN_PATTERN_MISS").with("actual", double(miss.size())).with("ids", miss));
    }
    if (!mirror) {
        auto& rec = st.patterns[c.f.id()];
        rec.clear();
        for (const PatternInstance& x : inst) rec.push_back({x.label, x.m});
    }
    preview = previews.empty() ? kernel::Shape() : previews.size() == 1 ? previews[0] : kernel::booleans(c.k).combine(previews).shape;
    return true;
}

}

}
