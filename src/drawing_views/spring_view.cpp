// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/primitive_builders.h"
#include "drawing_views/view_parts.h"
#include "drawing_views/spring_coils.h"
#include "regen/assembly_model.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_measure.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <sstream>
#include <limits>
#include <numbers>
#include <optional>

namespace construe::drawing::detail {

namespace {

struct SpringCache {
    std::mutex mu;
    std::map<std::string, kernel::Shape> tubes;
    std::map<std::pair<const void*, const void*>, std::pair<std::pair<kernel::Shape, kernel::Shape>, kernel::Shape>> bodies;
};
SpringCache& springCache() {
    static SpringCache c;
    return c;
}

std::string springKey(const regen::SpringEntry& s) {
    std::ostringstream o;
    o.precision(17);
    o << s.origin.transpose() << ' ' << s.dir.transpose() << ' ' << s.pitch << ' ' << s.turns << ' ' << s.radius << ' ' << s.wire << ' ' << s.height;
    return o.str();
}

std::optional<kernel::Shape> tubeOver(const kernel::Kernel& k, const regen::SpringEntry& s, double t0, double t1) {
    const double margin = SPRING_TUBE_MARGIN * s.wire;
    const double r0 = s.radius - s.wire / 2 - margin, r1 = s.radius + s.wire / 2 + margin;
    if (!(t1 - t0 > 0) || !(r1 > r0)) return std::nullopt;
    const Vec3 a = s.dir.normalized();
    kernel::Profile p;
    p.plane.origin = s.origin + t0 * a;
    p.plane.normal = a;
    p.plane.x = (std::abs(a.x()) < 0.9 ? Vec3::UnitX() : Vec3::UnitY()).cross(a).normalized();
    p.plane.y = a.cross(p.plane.x);
    auto circle = [&](const char* id, double r) {
        kernel::Segment3 c;
        c.id = id;
        c.kind = kernel::Segment3::Kind::Circle;
        c.center = p.plane.origin;
        c.radius = r;
        kernel::Loop3 l;
        l.segments.push_back(c);
        return l;
    };
    p.outer = circle("c1", r1);
    if (r0 > 0) p.holes.push_back(circle("c2", r0));
    kernel::Extent e;
    e.depth = t1 - t0;
    auto r = kernel::build(k).extrude(p, e, false);
    if (!r) return std::nullopt;
    return r->shape;
}
std::optional<kernel::Shape> middleTube(const kernel::Kernel& k, const regen::SpringEntry& s) {
    return tubeOver(k, s, SPRING_END_TURNS * s.pitch, (s.turns - SPRING_END_TURNS) * s.pitch);
}

kernel::Motion inverseMotion(const kernel::Motion& m) {
    const Eigen::Matrix3d Rt = regen::rotationOf(m).transpose();
    kernel::Motion out;
    for (int r = 0; r < 3; ++r)
        for (int q = 0; q < 3; ++q) out.r[size_t(r * 3 + q)] = Rt(r, q);
    out.t = -(Rt * m.t);
    return out;
}

}

std::vector<regen::SpringEntry> viewSprings(const regen::PartState& st) {
    if (!st.springs.empty() || st.assemblyParts.empty()) return st.springs;
    std::vector<regen::SpringEntry> out;
    for (const auto& p : st.assemblyParts) {
        if (!p.local) continue;
        for (const auto& s : p.local->springs) {
            regen::SpringEntry w = s;
            w.feature = p.path + "/" + s.feature;
            w.origin = p.world.apply(s.origin);
            w.dir = p.world.applyDir(s.dir);
            out.push_back(std::move(w));
        }
    }
    return out;
}

std::vector<kernel::PlacedShape> springConventionalBodies(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                                          const std::vector<regen::SpringEntry>& springs) {
    std::vector<kernel::PlacedShape> out = bodies;
    for (const auto& s : springs) {
        if (!(s.turns > SPRING_FULL_TURNS)) continue;
        SpringCache& c = springCache();
        const std::string key = springKey(s);
        kernel::Shape tube;
        {
            std::lock_guard<std::mutex> lock(c.mu);
            if (auto it = c.tubes.find(key); it != c.tubes.end()) tube = it->second;
        }
        if (tube.null()) {
            auto t = middleTube(k, s);
            if (!t) continue;
            tube = *t;
            std::lock_guard<std::mutex> lock(c.mu);
            if (c.tubes.size() >= SPRING_CACHE) c.tubes.clear(), c.bodies.clear();
            c.tubes[key] = tube;
        }
        BBox3 tb = kernel::measure(k).bbox(tube);
        for (auto& b : out) {
            BBox3 bb;
            regen::extendPlaced(bb, kernel::measure(k).bbox(b.shape), b.motion);
            if (bb.isEmpty() || tb.isEmpty() || !bb.intersects(tb)) continue;
            const auto bkey = std::make_pair(static_cast<const void*>(b.shape.data()), static_cast<const void*>(tube.data()));
            {
                std::lock_guard<std::mutex> lock(c.mu);
                if (auto it = c.bodies.find(bkey); it != c.bodies.end()) {
                    b.shape = it->second.second;
                    continue;
                }
            }
            auto local = kernel::build(k).transform(tube, inverseMotion(b.motion));
            if (!local) continue;
            auto cut = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, b.shape, local->shape);
            if (!cut) continue;
            std::lock_guard<std::mutex> lock(c.mu);
            if (c.bodies.size() >= SPRING_CACHE) c.bodies.clear();
            c.bodies[bkey] = {{b.shape, tube}, cut->shape};
            b.shape = cut->shape;
        }
    }
    return out;
}

void appendSprings(const std::vector<regen::SpringEntry>& springs, const Frame& f, const ToSheet& toSheet,
                   const std::optional<Cut>& cut, const std::string& role, std::vector<Primitive>& out) {
    for (const auto& s : springs) {
        if (!(s.turns > SPRING_FULL_TURNS)) continue;
        const Vec3 a = s.dir.normalized();
        if (std::abs(a.dot(f.n)) > AXIS_PARALLEL_TOL) continue;
        const Vec3 w = f.n.cross(a).normalized();
        for (const double side : {1.0, -1.0}) {
            const Point3 P0 = s.origin + side * s.radius * w, P1 = P0 + s.turns * s.pitch * a;
            if (cut && (P0 - cut->origin).dot(cut->normal) > s.wire / 2 && (P1 - cut->origin).dot(cut->normal) > s.wire / 2) continue;
            const Point2 q0(P0.dot(f.r), P0.dot(f.u)), q1(P1.dot(f.r), P1.dot(f.u));
            out.push_back(makeLine(toSheet(q0), toSheet(q1), LineType::DashDot, Weight::Thin, role));
        }
    }
}

namespace {

bool sideOn(const regen::SpringEntry& s, const Frame& f) { return std::abs(s.dir.normalized().dot(f.n)) <= AXIS_PARALLEL_TOL; }

Point3 toLocal(const kernel::Motion& m, const Point3& p) { return regen::rotationOf(m).transpose() * (p - m.t); }

std::pair<double, int> outlineDistance(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                       const regen::SpringEntry& s, const Vec3& e, double t) {
    const Vec3 a = s.dir.normalized();
    const Point3 P = s.origin + (s.radius + s.wire / 2) * e + t * a;
    std::pair<double, int> best{std::numeric_limits<double>::infinity(), -1};
    for (size_t i = 0; i < bodies.size(); ++i) {
        const double d = kernel::measure(k).distanceToShape(bodies[i].shape, toLocal(bodies[i].motion, P));
        if (d < best.first) best = {d, int(i)};
    }
    return best;
}

std::optional<std::pair<double, int>> crossing(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                               const regen::SpringEntry& s, const Vec3& e) {
    const double p = s.pitch;
    const double from = s.turns >= 2 ? p : 0;
    constexpr int N = SPRING_PHASE_SAMPLES;
    double bt = from, bd = std::numeric_limits<double>::infinity();
    int item = -1;
    for (int i = 0; i < N; ++i) {
        const double t = from + p * i / N;
        const auto [d, it] = outlineDistance(k, bodies, s, e, t);
        if (d < bd) bd = d, bt = t, item = it;
    }
    double lo = bt - p / N, hi = bt + p / N;
    for (int i = 0; i < SPRING_PHASE_REFINE; ++i) {
        const double m1 = lo + (hi - lo) / 3, m2 = hi - (hi - lo) / 3;
        if (outlineDistance(k, bodies, s, e, m1).first < outlineDistance(k, bodies, s, e, m2).first) hi = m2;
        else lo = m1;
    }
    bt = (lo + hi) / 2;
    if (!(outlineDistance(k, bodies, s, e, bt).first <= SPRING_PHASE_TOL * s.wire)) return std::nullopt;
    return std::make_pair(std::fmod(std::fmod(bt, p) + p, p), item);
}

struct Coil {
    Vec3 a, w;
    double sigma = 1, c = 0, T = 0;
};
Coil coilOf(const regen::SpringEntry& s, const SpringPhase& ph, const Frame& f) {
    Coil o;
    o.a = s.dir.normalized();
    o.w = f.n.cross(o.a).normalized();
    const double d = std::fmod(ph.front - ph.side + 2 * s.pitch, s.pitch);
    o.sigma = d < s.pitch / 2 ? 1 : -1;
    o.c = s.wire / 2;
    o.T = s.turns * s.pitch;
    return o;
}

bool turnDrawn(const regen::SpringEntry& s, const Coil& o, double t) {
    const double eps = SPRING_END_TOL * s.pitch;
    if (t < -eps || t > o.T + eps) return false;
    if (!(s.turns > SPRING_FULL_TURNS)) return true;
    return t <= SPRING_END_TURNS * s.pitch + eps || t >= o.T - SPRING_END_TURNS * s.pitch - eps;
}

enum class CoilCut { None, Along, Removed };
CoilCut coilCut(const regen::SpringEntry& s, const Coil& o, const std::optional<Cut>& cut) {
    if (!cut) return CoilCut::None;
    const double g0 = (s.origin - cut->origin).dot(cut->normal);
    if (std::abs(o.a.dot(cut->normal)) > AXIS_PARALLEL_TOL) return CoilCut::None;
    if (std::abs(g0) < s.radius) return CoilCut::Along;
    return g0 > 0 ? CoilCut::Removed : CoilCut::None;
}

std::vector<double> crossings(const regen::SpringEntry& s, const SpringPhase& ph, const Coil& o, double sideSign) {
    std::vector<double> out;
    const double first = ph.side + (sideSign > 0 ? 0 : s.pitch / 2);
    for (double t = first - s.pitch; t <= o.T + s.pitch; t += s.pitch)
        if (turnDrawn(s, o, t)) out.push_back(t);
    return out;
}

}

std::vector<SpringPhase> springPhases(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                      const std::vector<regen::SpringEntry>& springs, const Frame& f) {
    std::vector<SpringPhase> out(springs.size());
    static std::mutex mu;
    static std::map<std::string, SpringPhase> cache;
    std::ostringstream bk;
    for (const auto& b : bodies) bk << b.shape.data() << ' ' << b.motion.t.transpose() << ' ';
    bk.precision(17);
    bk << f.n.transpose();
    for (size_t i = 0; i < springs.size(); ++i) {
        const auto& s = springs[i];
        if (!sideOn(s, f) || !(s.pitch > 0) || !(s.turns > 0) || !(s.wire > 0) || !(s.radius > s.wire / 2)) continue;
        const std::string key = springKey(s) + " | " + bk.str();
        {
            std::lock_guard<std::mutex> lock(mu);
            if (auto it = cache.find(key); it != cache.end()) {
                out[i] = it->second;
                continue;
            }
        }
        const Vec3 a = s.dir.normalized(), w = f.n.cross(a).normalized();
        const auto side = crossing(k, bodies, s, w);
        const auto front = side ? crossing(k, bodies, s, f.n.normalized()) : std::nullopt;
        if (!side || !front) continue;
        out[i].ok = true, out[i].side = side->first, out[i].front = front->first, out[i].item = side->second;
        std::lock_guard<std::mutex> lock(mu);
        if (cache.size() >= SPRING_CACHE) cache.clear();
        cache[key] = out[i];
    }
    return out;
}

std::vector<regen::SpringEntry> springsAsBodies(const std::vector<regen::SpringEntry>& springs, const std::vector<SpringPhase>& phases) {
    std::vector<regen::SpringEntry> out;
    for (size_t i = 0; i < springs.size(); ++i)
        if (i >= phases.size() || !phases[i].ok) out.push_back(springs[i]);
    return out;
}

std::vector<kernel::PlacedShape> springCoilsRemoved(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                                    const std::vector<regen::SpringEntry>& springs, const std::vector<SpringPhase>& phases) {
    std::vector<kernel::PlacedShape> out = bodies;
    for (size_t i = 0; i < springs.size() && i < phases.size(); ++i) {
        if (!phases[i].ok) continue;
        const auto& s = springs[i];
        const double h = s.height / 2 + SPRING_TUBE_MARGIN * s.wire;
        const auto tube = tubeOver(k, s, -h, s.turns * s.pitch + h);
        if (!tube) continue;
        const BBox3 tb = kernel::measure(k).bbox(*tube);
        for (auto& b : out) {
            BBox3 bb;
            regen::extendPlaced(bb, kernel::measure(k).bbox(b.shape), b.motion);
            if (bb.isEmpty() || tb.isEmpty() || !bb.intersects(tb)) continue;
            auto local = kernel::build(k).transform(*tube, inverseMotion(b.motion));
            if (!local) continue;
            auto cut = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, b.shape, local->shape);
            if (cut && !cut->shape.null()) b.shape = cut->shape;
        }
    }
    return out;
}

void appendSpringCoils(const std::vector<regen::SpringEntry>& springs, const std::vector<SpringPhase>& phases, const Frame& f,
                       const ToSheet& toSheet, double scale, const std::optional<Cut>& cut, bool hiddenLines, const std::string& prefix,
                       std::vector<Primitive>& out) {
    auto at = [&](const regen::SpringEntry& s, const Coil& o, double sideSign, double t) {
        const Point3 P = s.origin + sideSign * s.radius * o.w + t * o.a;
        return Point2(P.dot(f.r), P.dot(f.u));
    };
    for (size_t i = 0; i < springs.size() && i < phases.size(); ++i) {
        if (!phases[i].ok) continue;
        const auto& s = springs[i];
        const Coil o = coilOf(s, phases[i], f);
        const CoilCut cc = coilCut(s, o, cut);
        if (cc == CoilCut::Removed) continue;
        auto halfTurn = [&](double t, double dt, LineType lt, Weight wt, const std::string& role) {
            if (!turnDrawn(s, o, t + dt)) return;
            const Point2 q1 = at(s, o, 1, t), q2 = at(s, o, -1, t + dt);
            const Point2 d = (q2 - q1).normalized(), m(-d.y(), d.x());
            for (double sg : {1.0, -1.0}) out.push_back(makeLine(toSheet(q1 + sg * o.c * m), toSheet(q2 + sg * o.c * m), lt, wt, role));
        };
        for (const double t : crossings(s, phases[i], o, 1)) {
            const double front = o.sigma * s.pitch / 2;
            if (cc == CoilCut::None) {
                halfTurn(t, front, LineType::Solid, Weight::Thick, prefix + "visible");
                if (hiddenLines) halfTurn(t, -front, LineType::Dashed, Weight::Thin, prefix + "hidden");
            } else {
                halfTurn(t, -front, LineType::Solid, Weight::Thick, prefix + "visible");
            }
        }
        for (const double sideSign : {1.0, -1.0})
            for (const double t : crossings(s, phases[i], o, sideSign)) {
                const Point2 q = at(s, o, sideSign, t);
                Primitive p;
                p.center = toSheet(q);
                p.radius = scale * o.c;
                p.lineType = LineType::Solid;
                p.weight = Weight::Thick;
                p.role = prefix + "visible";
                if (cc == CoilCut::Along) {
                    p.kind = PrimitiveKind::Circle;
                } else {
                    const Point2 Ws = toSheet(q + sideSign * Point2(o.w.dot(f.r), o.w.dot(f.u))) - p.center;
                    const double th = std::atan2(Ws.y(), Ws.x());
                    p.kind = PrimitiveKind::Arc;
                    p.start = th - std::numbers::pi / 2;
                    p.end = th + std::numbers::pi / 2;
                }
                out.push_back(std::move(p));
            }
    }
}

void addSpringSections(const std::vector<regen::SpringEntry>& springs, const std::vector<SpringPhase>& phases, const Frame& f,
                       const std::optional<Cut>& cut, std::vector<kernel::SectionRegion>& regions) {
    for (size_t i = 0; i < springs.size() && i < phases.size(); ++i) {
        if (!phases[i].ok) continue;
        const auto& s = springs[i];
        const Coil o = coilOf(s, phases[i], f);
        if (coilCut(s, o, cut) != CoilCut::Along) continue;
        for (const double sideSign : {1.0, -1.0})
            for (const double t : crossings(s, phases[i], o, sideSign)) {
                const Point3 P = s.origin + sideSign * s.radius * o.w + t * o.a;
                const Point2 q(P.dot(f.r), P.dot(f.u));
                kernel::SectionRegion r;
                r.item = std::max(0, phases[i].item);
                std::vector<Point2> loop;
                for (int j = 0; j < SPRING_SECTION_SEGMENTS; ++j) {
                    const double a = 2 * std::numbers::pi * j / SPRING_SECTION_SEGMENTS;
                    loop.push_back(q + o.c * Point2(std::cos(a), std::sin(a)));
                }
                r.loops.push_back(std::move(loop));
                regions.push_back(std::move(r));
            }
    }
}

}
