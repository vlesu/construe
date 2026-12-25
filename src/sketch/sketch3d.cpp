// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/sketch3d.h"

#include "solver/equations.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <numbers>
#include <numeric>
#include <set>

namespace construe::sketch3d {

const Entity* Data::entity(const std::string& id) const {
    for (const auto& e : entities)
        if (e.id == id) return &e;
    return nullptr;
}

namespace {

double tsqrt(double a) { return a <= 0 ? 0.0 : std::sqrt(a); }
solver::Term tsqrt(const solver::Term& a) { return solver::sqrt(a); }
double tatan2(double y, double x) { return x * x + y * y <= 0 ? 0.0 : std::atan2(y, x); }
solver::Term tatan2(const solver::Term& y, const solver::Term& x) { return solver::atan2(y, x); }

template <class T>
using V = std::array<T, 3>;
template <class T>
V<T> vsub(const V<T>& a, const V<T>& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
template <class T>
V<T> vadd(const V<T>& a, const V<T>& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
template <class T>
V<T> vscale(const V<T>& a, const T& k) { return {a[0] * k, a[1] * k, a[2] * k}; }
template <class T>
T vdot(const V<T>& a, const V<T>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
template <class T>
V<T> vcross(const V<T>& a, const V<T>& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
template <class T>
T vnorm(const V<T>& a) { return tsqrt(vdot(a, a)); }
template <class T>
V<T> vconst(const Vec3& a) { return {T(a.x()), T(a.y()), T(a.z())}; }

template <class T>
void orthoPair(const V<T>& w, const Vec3& a, V<T>& u, V<T>& v) {
    u = vcross(w, vconst<T>(a));
    u = vscale(u, T(1.0) / vnorm(u));
    v = vcross(w, u);
}
Vec3 leastAligned(const Vec3& w) {
    const Vec3 a = w.cwiseAbs();
    if (a.x() <= a.y() && a.x() <= a.z()) return Vec3::UnitX();
    return a.y() <= a.z() ? Vec3::UnitY() : Vec3::UnitZ();
}

int splineDegree(size_t poles) { return int(std::min<size_t>(3, poles - 1)); }
std::vector<double> splineKnots(size_t n, int p) {
    std::vector<double> U(size_t(p + 1), 0.0);
    const int inner = int(n) - p - 1;
    for (int i = 1; i <= inner; ++i) U.push_back(double(i) / double(inner + 1));
    U.insert(U.end(), size_t(p + 1), 1.0);
    return U;
}
int spanOf(const std::vector<double>& U, int n, int p, double t) {
    if (t >= U[size_t(n)]) return n - 1;
    int k = p;
    while (k + 1 < n && U[size_t(k + 1)] <= t) ++k;
    return k;
}
template <class T, class Pt>
Pt deBoorSpan(const std::vector<Pt>& P, const std::vector<double>& U, int p, int k, const T& t,
              const std::function<Pt(const Pt&, const Pt&, const T&)>& lerp) {
    std::vector<Pt> d;
    for (int j = 0; j <= p; ++j) d.push_back(P[size_t(j + k - p)]);
    for (int r = 1; r <= p; ++r)
        for (int j = p; j >= r; --j) {
            const double den = U[size_t(j + 1 + k - r)] - U[size_t(j + k - p)];
            const T a = den > 0 ? (t - T(U[size_t(j + k - p)])) / T(den) : T(0.0);
            d[size_t(j)] = lerp(d[size_t(j - 1)], d[size_t(j)], a);
        }
    return d[size_t(p)];
}
Point3 deBoor(const std::vector<Point3>& P, const std::vector<double>& U, int p, double t) {
    const int k = spanOf(U, int(P.size()), p, std::clamp(t, 0.0, 1.0));
    return deBoorSpan<double, Point3>(P, U, p, k, t, [](const Point3& A, const Point3& B, const double& a) { return Point3(A + a * (B - A)); });
}
V<solver::Term> deBoorTerm(const std::vector<V<solver::Term>>& P, const std::vector<double>& U, int p, const solver::Term& t) {
    using solver::Term;
    const int n = int(P.size());
    auto at = [&](int k) {
        return deBoorSpan<Term, V<Term>>(P, U, p, k, t, [](const V<Term>& A, const V<Term>& B, const Term& a) { return vadd(A, vscale(vsub(B, A), a)); });
    };
    V<Term> r = at(n - 1);
    for (int k = n - 2; k >= p; --k) {
        const V<Term> b = at(k);
        for (int c = 0; c < 3; ++c) r[size_t(c)] = solver::ifLess(t, Term(U[size_t(k + 1)]), b[size_t(c)], r[size_t(c)]);
    }
    return r;
}

struct Builder {
    const Data& d;
    const Input& in;
    std::map<std::string, int> first;
    std::vector<double> x0;
    std::map<std::string, uint64_t> ownerOf;
    std::vector<std::string> idOf;
    solver::Equations sys;
    double L = 1;
    std::optional<Error> error;

    uint64_t owner(const std::string& id) {
        auto it = ownerOf.find(id);
        if (it != ownerOf.end()) return it->second;
        idOf.push_back(id);
        return ownerOf[id] = idOf.size();
    }
    Vec3 at(const std::string& id) const {
        const int i = first.at(id);
        return {x0[size_t(i)], x0[size_t(i + 1)], x0[size_t(i + 2)]};
    }
    V<solver::Term> pt(const std::string& id) {
        const int i = first.at(id);
        return {sys.param(i), sys.param(i + 1), sys.param(i + 2)};
    }
    void add(const std::string& id, const solver::Term& residual) {
        if (!error && !sys.addEquation(owner(id), residual).ok()) error = Error("SKETCH_SPACE_BAD_REF").with("id", id).with("name", std::string("equation"));
    }
    void dimension(const std::string& id, const std::string& bound, const solver::Term& residual) {
        if (bound.empty()) return add(id, residual);
        const solver::Term g = bound == "min" ? residual : -residual;
        if (!error && !sys.addInequality(owner(id), g).ok()) error = Error("SKETCH_SPACE_BAD_REF").with("id", id).with("name", std::string("equation"));
    }
    std::vector<std::string> ends(const Entity& e) const {
        if (e.type == EntityType::Line) return {e.p1, e.p2};
        if (e.type == EntityType::Arc) return {e.start, e.end};
        if (e.type == EntityType::Spline && !e.poles.empty()) return {e.poles.front(), e.poles.back()};
        return {};
    }
};

struct Joined {
    std::map<std::string, std::string> up;
    std::string root(const std::string& a) {
        auto it = up.find(a);
        if (it == up.end() || it->second == a) return a;
        return it->second = root(it->second);
    }
    void join(const std::string& a, const std::string& b) { up[root(a)] = root(b); }
};

}

std::optional<Error> check(const Data& d) {
    std::set<std::string> ids;
    auto bad = [](const std::string& id, const char* name) { return Error("SKETCH_SPACE_BAD_REF").with("id", id).with("name", std::string(name)); };
    for (const auto& e : d.entities)
        if (!ids.insert(e.id).second) return bad(e.id, "id");
    for (const auto& c : d.constraints)
        if (!ids.insert(c.id).second) return bad(c.id, "id");
    auto isPoint = [&](const std::string& id) {
        const Entity* e = d.entity(id);
        return e && e->type == EntityType::Point;
    };
    auto isType = [&](const std::string& id, EntityType t) {
        const Entity* e = d.entity(id);
        return e && e->type == t;
    };
    auto isCurve = [&](const std::string& id) {
        const Entity* e = d.entity(id);
        return e && e->type != EntityType::Point;
    };
    for (const auto& e : d.entities) {
        if (e.type == EntityType::Line && (!isPoint(e.p1) || !isPoint(e.p2) || e.p1 == e.p2)) return bad(e.id, "p1");
        if (e.type == EntityType::Arc &&
            (!isPoint(e.center) || !isPoint(e.start) || !isPoint(e.end) || e.start == e.end || e.center == e.start || e.center == e.end))
            return bad(e.id, "center");
        if (e.type == EntityType::Spline) {
            if (e.poles.size() < 2) return bad(e.id, "poles");
            for (const auto& p : e.poles)
                if (!isPoint(p)) return bad(e.id, "poles");
        }
    }
    using T = ConstraintType;
    for (const auto& c : d.constraints) {
        const auto& r = c.refs;
        bool ok = true;
        switch (c.type) {
            case T::Coincident:
            case T::Distance: ok = r.size() == 2 && isPoint(r[0]) && isPoint(r[1]) && r[0] != r[1]; break;
            case T::AlongX:
            case T::AlongY:
            case T::AlongZ:
            case T::Length: ok = r.size() == 1 && isType(r[0], EntityType::Line); break;
            case T::Parallel:
            case T::Perpendicular:
            case T::Angle: ok = r.size() == 2 && isType(r[0], EntityType::Line) && isType(r[1], EntityType::Line) && r[0] != r[1]; break;
            case T::Tangent: ok = r.size() == 2 && isCurve(r[0]) && isCurve(r[1]) && r[0] != r[1]; break;
            case T::PointOnCurve: ok = r.size() == 2 && isPoint(r[0]) && isCurve(r[1]); break;
            case T::PointInPlane:
            case T::OnVertex:
            case T::Fix: ok = r.size() == 1 && isPoint(r[0]); break;
            case T::Radius: ok = r.size() == 1 && isType(r[0], EntityType::Arc); break;
        }
        if (!ok) return bad(c.id, "refs");
    }
    return std::nullopt;
}

namespace {

Vec3 arcNormal(const Vec3& c, const Vec3& s, const Vec3& e) {
    const Vec3 n = (s - c).cross(e - c);
    const double scale = std::max((s - c).squaredNorm(), (e - c).squaredNorm());
    return n.norm() <= 1e-9 * scale || scale <= 0 ? Vec3::Zero() : Vec3(n.normalized());
}

}

Point3 curvePoint(const Curve& c, double s) {
    switch (c.type) {
        case EntityType::Line: return c.a + s * (c.b - c.a);
        case EntityType::Arc: {
            const Vec3 r0 = c.a - c.center, r1 = c.b - c.center;
            const double phi = std::atan2(c.normal.dot(r0.cross(r1)), r0.dot(r1));
            const double sweep = phi > 0 ? phi : phi + 2 * std::numbers::pi;
            return c.center + Eigen::AngleAxisd(s * sweep, c.normal) * r0;
        }
        case EntityType::Spline: return approx::eval(c.spline, c.spline.t0() + s * (c.spline.t1() - c.spline.t0()));
        case EntityType::Point: break;
    }
    return c.a;
}

double curveLength(const Curve& c) {
    if (c.type == EntityType::Line) return (c.b - c.a).norm();
    if (c.type == EntityType::Arc) {
        const Vec3 r0 = c.a - c.center, r1 = c.b - c.center;
        const double phi = std::atan2(c.normal.dot(r0.cross(r1)), r0.dot(r1));
        return c.radius * (phi > 0 ? phi : phi + 2 * std::numbers::pi);
    }
    double len = 0;
    Point3 prev = curvePoint(c, 0);
    for (int i = 1; i <= 1000; ++i) {
        const Point3 q = curvePoint(c, i / 1000.0);
        len += (q - prev).norm(), prev = q;
    }
    return len;
}

constexpr double ARC_RADIUS_TOL = 1e-9;

Solution solve(const Data& d, const Input& in, const solver::CancelToken* cancel) {
    Solution res;
    if (auto e = check(d)) {
        res.status = sketch::SketchStatus::Error;
        res.messages.push_back(*e);
        return res;
    }
    Builder b{d, in};
    for (const auto& e : d.entities)
        if (e.type == EntityType::Point) {
            b.first[e.id] = int(b.x0.size());
            for (int c = 0; c < 3; ++c) b.x0.push_back(e.p[c]);
            res.points[e.id] = e.p;
        }
    {
        Vec3 lo = Vec3::Constant(1e300), hi = Vec3::Constant(-1e300);
        for (const auto& [id, p] : res.points) lo = lo.cwiseMin(p), hi = hi.cwiseMax(p);
        b.L = res.points.empty() ? 1.0 : std::max(1.0, (hi - lo).norm());
    }
    const double L = b.L;
    auto degenerate = [&](const std::map<std::string, Point3>& at) {
        std::vector<std::string> out;
        for (const auto& e : d.entities)
            if (e.type == EntityType::Arc && arcNormal(at.at(e.center), at.at(e.start), at.at(e.end)).isZero()) out.push_back(e.id);
        return out;
    };
    if (const auto deg = degenerate(res.points); !deg.empty()) {
        res.status = sketch::SketchStatus::Error;
        res.messages.push_back(Error("SKETCH_SPACE_ARC_DEGENERATE").with("ids", deg));
        return res;
    }
    for (const auto& e : d.entities) {
        if (e.type != EntityType::Arc) continue;
        const Point3 c = res.points.at(e.center), st = res.points.at(e.start), en = res.points.at(e.end);
        const double rs = (st - c).norm(), re = (en - c).norm();
        if (std::abs(re - rs) <= ARC_RADIUS_TOL * L) continue;
        const Point3 moved = c + (en - c) * (rs / re);
        res.points[e.end] = moved;
        const int i = b.first.at(e.end);
        for (int k = 0; k < 3; ++k) b.x0[size_t(i + k)] = moved[k];
        res.messages.push_back(Error("SKETCH_SPACE_ARC_RADIUS").with("id", e.id).with("radius", rs).with("actual", re));
    }
    Joined joined;
    for (const auto& c : d.constraints)
        if (c.type == ConstraintType::Coincident) joined.join(c.refs[0], c.refs[1]);

    using solver::Term;
    b.sys.setLength(L);
    for (double v : b.x0) b.sys.addParam(v);
    auto P = [&](const std::string& id) { return b.pt(id); };
    auto P0 = [&](const std::string& id) {
        const Vec3 v = b.at(id);
        return V<double>{v.x(), v.y(), v.z()};
    };
    auto toVec = [](const V<double>& w) { return Vec3(w[0], w[1], w[2]); };
    for (const auto& e : d.entities) {
        if (e.type != EntityType::Arc) continue;
        const auto C = P(e.center);
        b.add(e.id, (vnorm(vsub(P(e.start), C)) - vnorm(vsub(P(e.end), C))) / Term(L));
    }
    auto tangentAt = [&](auto src, const Entity& e, const std::string& at) {
        if (e.type == EntityType::Line) return vsub(src(at == e.p1 ? e.p2 : e.p1), src(at));
        if (e.type == EntityType::Arc) {
            const auto C = src(e.center), S = src(e.start), E = src(e.end);
            const auto n = vcross(vsub(S, C), vsub(E, C));
            return vcross(n, vsub(at == e.start ? S : E, C));
        }
        const std::string& near = at == e.poles.front() ? e.poles[1] : e.poles[e.poles.size() - 2];
        return vsub(src(near), src(at));
    };
    auto lineDir = [&](auto src, const Entity& e) { return vsub(src(e.p2), src(e.p1)); };
    auto parallel = [&](const std::string& id, const V<Term>& w1, const V<Term>& w2, const Vec3& start) {
        const Vec3 ax = leastAligned(start.normalized());
        V<Term> u, v;
        orthoPair(vscale(w1, Term(1.0) / vnorm(w1)), ax, u, v);
        const V<Term> n2 = vscale(w2, Term(1.0) / vnorm(w2));
        b.add(id, vdot(n2, u));
        b.add(id, vdot(n2, v));
    };
    using T = ConstraintType;
    for (const auto& c : d.constraints) {
        const auto& r = c.refs;
        switch (c.type) {
            case T::Coincident: {
                const auto p = P(r[0]), q = P(r[1]);
                for (int k = 0; k < 3; ++k) b.add(c.id, (q[size_t(k)] - p[size_t(k)]) / Term(L));
                break;
            }
            case T::AlongX:
            case T::AlongY:
            case T::AlongZ: {
                const Entity& e = *d.entity(r[0]);
                const auto p = P(e.p1), q = P(e.p2);
                const int skip = c.type == T::AlongX ? 0 : c.type == T::AlongY ? 1 : 2;
                for (int k = 0; k < 3; ++k)
                    if (k != skip) b.add(c.id, (q[size_t(k)] - p[size_t(k)]) / Term(L));
                break;
            }
            case T::Parallel: {
                const Entity& e1 = *d.entity(r[0]);
                const Entity& e2 = *d.entity(r[1]);
                parallel(c.id, lineDir(P, e1), lineDir(P, e2), toVec(lineDir(P0, e1)));
                break;
            }
            case T::Perpendicular: {
                const auto a1 = lineDir(P, *d.entity(r[0])), a2 = lineDir(P, *d.entity(r[1]));
                b.add(c.id, vdot(a1, a2) / (vnorm(a1) * vnorm(a2)));
                break;
            }
            case T::Tangent: {
                const Entity& e1 = *d.entity(r[0]);
                const Entity& e2 = *d.entity(r[1]);
                std::string at1, at2;
                for (const auto& p : b.ends(e1))
                    for (const auto& q : b.ends(e2))
                        if (at1.empty() && joined.root(p) == joined.root(q)) at1 = p, at2 = q;
                if (at1.empty()) {
                    b.error = Error("SKETCH_SPACE_BAD_REF").with("id", c.id).with("name", std::string("refs"));
                    break;
                }
                parallel(c.id, tangentAt(P, e1, at1), tangentAt(P, e2, at2), toVec(tangentAt(P0, e1, at1)));
                break;
            }
            case T::PointOnCurve: {
                const Entity& e = *d.entity(r[1]);
                const auto p = P(r[0]);
                if (e.type == EntityType::Line) {
                    const auto w = lineDir(P, e);
                    const auto s = P(e.p1);
                    const Vec3 ax = leastAligned(toVec(lineDir(P0, e)).normalized());
                    V<Term> u, v;
                    orthoPair(vscale(w, Term(1.0) / vnorm(w)), ax, u, v);
                    b.add(c.id, vdot(vsub(p, s), u) / Term(L));
                    b.add(c.id, vdot(vsub(p, s), v) / Term(L));
                } else if (e.type == EntityType::Arc) {
                    const auto C = P(e.center), S = P(e.start), E = P(e.end);
                    b.add(c.id, (vnorm(vsub(p, C)) - vnorm(vsub(S, C))) / Term(L));
                    const auto n = vcross(vsub(S, C), vsub(E, C));
                    b.add(c.id, vdot(vsub(p, C), vscale(n, Term(1.0) / vnorm(n))) / Term(L));
                } else {
                    const int deg = splineDegree(e.poles.size());
                    const auto U = splineKnots(e.poles.size(), deg);
                    std::vector<Point3> P3;
                    std::vector<V<Term>> Pv;
                    for (const auto& q : e.poles) P3.push_back(b.at(q)), Pv.push_back(P(q));
                    const Point3 at = b.at(r[0]);
                    double best = 1e300, t0 = 0;
                    for (int i = 0; i <= 200; ++i) {
                        const double tt = i / 200.0;
                        const Point3 q = deBoor(P3, U, deg, tt);
                        if ((q - at).norm() < best) best = (q - at).norm(), t0 = tt;
                    }
                    const Term tp = b.sys.param(b.sys.addParam(t0));
                    const V<Term> B = deBoorTerm(Pv, U, deg, tp);
                    for (int k = 0; k < 3; ++k) b.add(c.id, (p[size_t(k)] - B[size_t(k)]) / Term(L));
                }
                break;
            }
            case T::PointInPlane: {
                const auto it = in.planes.find(c.id);
                if (it == in.planes.end()) {
                    b.error = Error("SKETCH_SPACE_BAD_REF").with("id", c.id).with("name", std::string("plane"));
                    break;
                }
                const auto O = vconst<Term>(it->second.origin), N = vconst<Term>(it->second.normal.normalized());
                b.add(c.id, vdot(vsub(P(r[0]), O), N) / Term(L));
                break;
            }
            case T::OnVertex:
            case T::Fix: {
                Point3 target = b.at(r[0]);
                if (c.type == T::OnVertex) {
                    const auto it = in.vertices.find(c.id);
                    if (it == in.vertices.end()) {
                        b.error = Error("SKETCH_SPACE_BAD_REF").with("id", c.id).with("name", std::string("vertex"));
                        break;
                    }
                    target = it->second;
                } else if (c.target) {
                    target = *c.target;
                }
                const auto p = P(r[0]);
                for (int k = 0; k < 3; ++k) b.add(c.id, (p[size_t(k)] - Term(target[k])) / Term(L));
                break;
            }
            case T::Distance:
            case T::Length:
            case T::Radius: {
                const auto vit = in.values.find(c.id);
                if (vit == in.values.end()) {
                    b.error = Error("SKETCH_SPACE_BAD_REF").with("id", c.id).with("name", std::string("value"));
                    break;
                }
                const double v = vit->second;
                std::string p1 = r[0], p2 = r.size() > 1 ? r[1] : std::string();
                if (c.type == T::Length) p1 = d.entity(r[0])->p1, p2 = d.entity(r[0])->p2;
                if (c.type == T::Radius) p1 = d.entity(r[0])->center, p2 = d.entity(r[0])->start;
                b.dimension(c.id, c.bound, (vnorm(vsub(P(p2), P(p1))) - Term(v)) / Term(L));
                break;
            }
            case T::Angle: {
                const auto vit = in.values.find(c.id);
                if (vit == in.values.end()) {
                    b.error = Error("SKETCH_SPACE_BAD_REF").with("id", c.id).with("name", std::string("value"));
                    break;
                }
                const double th = vit->second;
                const auto a1 = lineDir(P, *d.entity(r[0])), a2 = lineDir(P, *d.entity(r[1]));
                b.dimension(c.id, c.bound, tatan2(vnorm(vcross(a1, a2)), vdot(a1, a2)) - Term(th));
                break;
            }
        }
        if (b.error) break;
    }
    if (b.error) {
        res.status = sketch::SketchStatus::Error;
        res.messages.push_back(*b.error);
        return res;
    }
    const solver::EquationsResult R = b.sys.solve(cancel);
    res.dof = R.dof;
    auto idsOf = [&](const std::vector<solver::ConstraintId>& v) {
        std::set<std::string> out;
        for (auto o : v)
            if (o >= 1 && o <= b.idOf.size()) out.insert(b.idOf[size_t(o - 1)]);
        return std::vector<std::string>(out.begin(), out.end());
    };
    bool solved = false;
    switch (R.status) {
        case solver::EquationsStatus::Converged:
            res.status = R.dof == 0 ? sketch::SketchStatus::FullyConstrained : sketch::SketchStatus::UnderConstrained;
            solved = true;
            break;
        case solver::EquationsStatus::Redundant:
            res.status = sketch::SketchStatus::OverConstrainedRedundant;
            solved = true;
            break;
        case solver::EquationsStatus::Conflict: res.status = sketch::SketchStatus::Conflict; break;
        case solver::EquationsStatus::NotConverged:
        case solver::EquationsStatus::Cancelled: res.status = sketch::SketchStatus::NotConverged; break;
    }
    if (R.diagnosis) {
        for (const auto& g : R.diagnosis->groups) {
            if (g.kind == solver::GroupKind::Redundant) continue;
            sketch::ConflictGroup cg;
            cg.ids = idsOf(g.constraints);
            if (g.suggested >= 1 && g.suggested <= b.idOf.size()) cg.suggested = b.idOf[size_t(g.suggested - 1)];
            cg.undetermined = g.kind == solver::GroupKind::Undetermined;
            res.conflicts.push_back(cg);
        }
        res.redundant = idsOf(R.diagnosis->redundant);
        if (!res.conflicts.empty() && res.status != sketch::SketchStatus::Conflict) {
            res.status = sketch::SketchStatus::Conflict;
            solved = false;
        }
    }
    if (solved)
        for (const auto& [id, i] : b.first) res.points[id] = Point3(R.x[size_t(i)], R.x[size_t(i + 1)], R.x[size_t(i + 2)]);
    for (const auto& cg : res.conflicts) res.messages.push_back(Error("SKETCH_CONFLICT").with("ids", cg.ids).with("suggested", cg.suggested));
    if (!res.redundant.empty()) res.messages.push_back(Error("SKETCH_REDUNDANT").with("ids", res.redundant));
    if (res.status == sketch::SketchStatus::NotConverged) res.messages.push_back(Error("SKETCH_NOT_CONVERGED"));
    if (const auto deg = degenerate(res.points); !deg.empty()) {
        res.status = sketch::SketchStatus::Error;
        res.messages.push_back(Error("SKETCH_SPACE_ARC_DEGENERATE").with("ids", deg));
    }
    for (const auto& e : d.entities) {
        Curve cv;
        cv.id = e.id;
        cv.type = e.type;
        cv.construction = e.construction;
        if (e.type == EntityType::Point) continue;
        if (e.type == EntityType::Line) {
            cv.a = res.points.at(e.p1), cv.b = res.points.at(e.p2);
        } else if (e.type == EntityType::Arc) {
            cv.center = res.points.at(e.center), cv.a = res.points.at(e.start), cv.b = res.points.at(e.end);
            cv.normal = arcNormal(cv.center, cv.a, cv.b);
            cv.radius = (cv.a - cv.center).norm();
        } else {
            std::vector<Point3> P;
            for (const auto& q : e.poles) P.push_back(res.points.at(q));
            cv.spline.p = splineDegree(P.size());
            cv.spline.U = splineKnots(P.size(), cv.spline.p);
            cv.spline.P = P;
            cv.a = P.front(), cv.b = P.back();
        }
        res.curves.push_back(std::move(cv));
    }
    return res;
}

}
