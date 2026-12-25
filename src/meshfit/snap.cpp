// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "meshfit/meshfit_internal.h"

#include "base_geom/constants.h"
#include "kernel/operation_params.h"

#include <Eigen/Dense>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <set>

namespace construe::meshfit {

namespace {

double gridRound(double v) { return std::round(v / MESHFIT_SNAP_GRID) * MESHFIT_SNAP_GRID; }

bool hasAxis(Kind k) { return k == Kind::Cylinder || k == Kind::Cone || k == Kind::Torus; }
bool hasDir(Kind k) { return k != Kind::Sphere; }

Vec3 zeroSmall(const Vec3& d) {
    Vec3 r = d;
    for (int i = 0; i < 3; ++i)
        if (std::abs(r[i]) <= MESHFIT_SNAP_ANGLE) r[i] = 0;
    return r.norm() > 0 ? Vec3(r.normalized()) : d;
}

Vec3 snapDir(const Vec3& d) {
    Vec3 r = zeroSmall(d);
    int zero = -1, zeros = 0;
    for (int i = 0; i < 3; ++i)
        if (r[i] == 0) zero = i, ++zeros;
    if (zeros != 1) return r;
    const int i1 = (zero + 1) % 3, i2 = (zero + 2) % 3;
    const double th = std::atan2(r[i2], r[i1]);
    const double step = MESHFIT_ANGLE_GRID * PI / 180;
    const double ts = std::round(th / step) * step;
    if (std::abs(ts - th) > MESHFIT_SNAP_ANGLE) return r;
    Vec3 q = Vec3::Zero();
    q[i1] = std::cos(ts);
    q[i2] = std::sin(ts);
    for (int i = 0; i < 3; ++i)
        if (std::abs(q[i]) < 1e-15) q[i] = 0;
    return q.normalized();
}

int worldAxis(const Vec3& d) {
    for (int i = 0; i < 3; ++i)
        if (std::abs(std::abs(d[i]) - 1) < 1e-15) return i;
    return -1;
}

struct Snapper {
    const FitContext& c;
    std::vector<Seg>& regs;
    std::vector<std::vector<Point3>> pts;
    double limit;
    std::vector<double> allowed;

    Snapper(const FitContext& ctx, std::vector<Seg>& r) : c(ctx), regs(r), limit(MESHFIT_SNAP_CHECK * ctx.eps) {
        for (const auto& g : regs) {
            std::vector<Point3> p;
            for (int v : regionVertices(*c.topo, g.tris)) p.push_back(c.topo->mesh->vertices[size_t(v)]);
            pts.push_back(std::move(p));
        }
        const double quant = MESHFIT_SNAP_QUANT_REL * ctx.topo->maxCoord;
        for (size_t i = 0; i < regs.size(); ++i)
            allowed.push_back(std::min(limit, std::max(MESHFIT_SNAP_NOISE * dev(i, regs[i].surface), quant)));
    }
    double dev(size_t i, const SurfaceSpec& s) const {
        double m = 0;
        for (const auto& p : pts[i]) m = std::max(m, std::abs(signedDistance(s, p)));
        return m;
    }
    bool tryApply(const std::map<size_t, SurfaceSpec>& next, double floor = 0) {
        for (const auto& [i, s] : next)
            if (!(dev(i, s) <= std::max(allowed[i], floor))) return false;
        for (const auto& [i, s] : next) regs[i].surface = s;
        return true;
    }
    double area(size_t i) const {
        double a = 0;
        for (int t : regs[i].tris) a += c.topo->area[size_t(t)];
        return a;
    }
};

SurfaceSpec withDir(const SurfaceSpec& s, const Vec3& d, const std::vector<Point3>& pts) {
    SurfaceSpec t = s;
    Point3 m = Point3::Zero();
    for (const auto& p : pts) m += p;
    if (!pts.empty()) m /= double(pts.size());
    if (s.kind == Kind::Plane) t.point = m - signedDistance(s, m) * s.dir;
    else if (s.kind == Kind::Cylinder) t.point = s.point + (m - s.point).dot(s.dir) * s.dir;
    t.dir = s.dir.dot(d) >= 0 ? d : Vec3(-d);
    auto f = refineLocked(t, pts, Lock::Dir);
    return f.ok ? f.surface : t;
}

void restoreTangency(const FitContext& c, std::vector<Seg>& regs, Snapper& sn, bool grid) {
    const Topo& t = *c.topo;
    const size_t n = regs.size();
    std::vector<int> regionOf(t.nbr.size(), -1);
    for (size_t i = 0; i < n; ++i)
        for (int tri : regs[i].tris) regionOf[size_t(tri)] = int(i);
    auto usable = [&](size_t i) {
        const Kind k = regs[i].surface.kind;
        return !regs[i].mesh && (k == Kind::Cylinder || k == Kind::Plane);
    };
    std::map<std::pair<int, int>, std::set<uint32_t>> common;
    for (size_t tri = 0; tri < t.nbr.size(); ++tri) {
        const int a = regionOf[tri];
        if (a < 0 || !usable(size_t(a))) continue;
        for (int k = 0; k < 3; ++k) {
            const int u = t.nbr[tri][size_t(k)];
            if (u < 0) continue;
            const int b = regionOf[size_t(u)];
            if (b <= a || !usable(size_t(b))) continue;
            const auto& tv = t.mesh->triangles[tri];
            common[{a, b}].insert(tv[size_t(k)]);
            common[{a, b}].insert(tv[size_t((k + 1) % 3)]);
        }
    }
    struct Pair {
        int a, b;
        double sign;
    };
    std::vector<Pair> pairs;
    for (const auto& [ab, verts] : common) {
        const SurfaceSpec &A = regs[size_t(ab.first)].surface, &B = regs[size_t(ab.second)].surface;
        if (A.kind == Kind::Plane && B.kind == Kind::Plane) continue;
        const SurfaceSpec& cyl = A.kind == Kind::Cylinder ? A : B;
        const SurfaceSpec& other = A.kind == Kind::Cylinder ? B : A;
        if (other.kind == Kind::Cylinder ? std::abs(std::abs(cyl.dir.dot(other.dir)) - 1) > 1e-12 : std::abs(cyl.dir.dot(other.dir)) > 1e-12)
            continue;
        bool tangent = !verts.empty();
        for (uint32_t v : verts) {
            const Point3& p = t.mesh->vertices[v];
            if (surfaceNormal(A, p).cross(surfaceNormal(B, p)).norm() > MESHFIT_BAND_TANGENT) tangent = false;
        }
        if (!tangent) continue;
        double sign;
        if (other.kind == Kind::Cylinder) {
            Vec3 w = other.point - cyl.point;
            const double d = (w - w.dot(cyl.dir) * cyl.dir).norm();
            sign = std::abs(d - (cyl.radius + other.radius)) <= std::abs(d - std::abs(cyl.radius - other.radius)) ? 1 : -1;
        } else {
            sign = (cyl.point - other.point).dot(other.dir) >= 0 ? 1 : -1;
        }
        pairs.push_back({ab.first, ab.second, sign});
    }
    if (pairs.empty()) return;
    std::vector<int> parent(n);
    for (size_t i = 0; i < n; ++i) parent[i] = int(i);
    std::function<int(int)> root = [&](int x) { return parent[size_t(x)] == x ? x : parent[size_t(x)] = root(parent[size_t(x)]); };
    for (const auto& pr : pairs) parent[size_t(root(pr.a))] = root(pr.b);
    std::map<int, std::vector<Pair>> groups;
    for (const auto& pr : pairs) groups[root(pr.a)].push_back(pr);
    auto solve = [&](const std::vector<Pair>& gp) -> bool {
        std::map<int, int> at;
        int m = 0;
        std::set<int> members;
        for (const auto& pr : gp) members.insert(pr.a), members.insert(pr.b);
        std::map<int, bool> radiusFree;
        for (int i : members) {
            at[i] = m;
            const SurfaceSpec& S = regs[size_t(i)].surface;
            if (S.kind == Kind::Cylinder) {
                radiusFree[i] = !(grid && std::abs(S.radius - gridRound(S.radius)) < 1e-12);
                m += radiusFree[i] ? 3 : 2;
            } else {
                m += 1;
            }
        }
        std::map<int, SurfaceSpec> cur;
        for (int i : members) cur[i] = regs[size_t(i)].surface;
        auto frame = [](const Vec3& d) {
            const Vec3 e1 = d.unitOrthogonal();
            return std::pair<Vec3, Vec3>(e1, d.cross(e1));
        };
        auto apply = [&](const Eigen::VectorXd& dx) {
            for (int i : members) {
                SurfaceSpec& S = cur[i];
                const int k = at[i];
                if (S.kind == Kind::Cylinder) {
                    const auto [e1, e2] = frame(S.dir);
                    S.point += dx[k] * e1 + dx[k + 1] * e2;
                    if (radiusFree[i]) S.radius += dx[k + 2];
                } else {
                    S.point += dx[k] * S.dir;
                }
            }
        };
        auto residuals = [&](Eigen::VectorXd& r, Eigen::MatrixXd* J) {
            r.resize(Eigen::Index(gp.size()));
            if (J) *J = Eigen::MatrixXd::Zero(Eigen::Index(gp.size()), m);
            for (size_t q = 0; q < gp.size(); ++q) {
                const Pair& pr = gp[q];
                const int ia = regs[size_t(pr.a)].surface.kind == Kind::Cylinder ? pr.a : pr.b;
                const int ib = ia == pr.a ? pr.b : pr.a;
                const SurfaceSpec &C = cur[ia], &O = cur[ib];
                const auto [e1, e2] = frame(C.dir);
                if (O.kind == Kind::Cylinder) {
                    const Vec3 w0 = O.point - C.point;
                    const Vec3 w = w0 - w0.dot(C.dir) * C.dir;
                    const double d = w.norm();
                    const Vec3 u = d > 0 ? Vec3(w / d) : e1;
                    const double want = pr.sign > 0 ? C.radius + O.radius : std::abs(C.radius - O.radius);
                    r[Eigen::Index(q)] = d - want;
                    if (!J) continue;
                    const auto [f1, f2] = frame(O.dir);
                    (*J)(Eigen::Index(q), at[ia]) = -u.dot(e1);
                    (*J)(Eigen::Index(q), at[ia] + 1) = -u.dot(e2);
                    (*J)(Eigen::Index(q), at[ib]) = u.dot(f1);
                    (*J)(Eigen::Index(q), at[ib] + 1) = u.dot(f2);
                    const double s = pr.sign > 0 ? 1 : (C.radius >= O.radius ? 1 : -1);
                    if (radiusFree[ia]) (*J)(Eigen::Index(q), at[ia] + 2) = -s;
                    if (radiusFree[ib]) (*J)(Eigen::Index(q), at[ib] + 2) = pr.sign > 0 ? -1 : s;
                } else {
                    const double h = (C.point - O.point).dot(O.dir);
                    r[Eigen::Index(q)] = h - pr.sign * C.radius;
                    if (!J) continue;
                    (*J)(Eigen::Index(q), at[ia]) = e1.dot(O.dir);
                    (*J)(Eigen::Index(q), at[ia] + 1) = e2.dot(O.dir);
                    if (radiusFree[ia]) (*J)(Eigen::Index(q), at[ia] + 2) = -pr.sign;
                    (*J)(Eigen::Index(q), at[ib]) = -1;
                }
            }
        };
        Eigen::VectorXd r;
        Eigen::MatrixXd J;
        for (int it = 0; it < 20; ++it) {
            residuals(r, &J);
            if (r.lpNorm<Eigen::Infinity>() < 1e-13) break;
            const Eigen::VectorXd dx = J.completeOrthogonalDecomposition().solve(-r);
            apply(dx);
        }
        residuals(r, nullptr);
        if (!(r.lpNorm<Eigen::Infinity>() < 1e-11)) return false;
        std::map<size_t, SurfaceSpec> next;
        for (int i : members) next[size_t(i)] = cur[i];
        return sn.tryApply(next, MESHFIT_SNAP_NOISE * MESHFIT_SNAP_QUANT_REL * t.maxCoord);
    };
    for (const auto& [g, gp] : groups) {
        std::vector<Pair> kept;
        for (const auto& pr : gp) {
            kept.push_back(pr);
            if (!solve(kept)) kept.pop_back();
        }
    }
}

}

void snapRegions(const FitContext& c, std::vector<Seg>& regs, bool grid) {
    Snapper sn(c, regs);
    const size_t n = regs.size();
    std::vector<size_t> byArea(n);
    for (size_t i = 0; i < n; ++i) byArea[i] = i;
    std::stable_sort(byArea.begin(), byArea.end(), [&](size_t a, size_t b) { return sn.area(a) > sn.area(b); });

    std::vector<char> done(n, 0);
    const double cosTol = std::cos(MESHFIT_SNAP_ANGLE);
    for (size_t ii : byArea) {
        if (done[ii] || !hasDir(regs[ii].surface.kind)) continue;
        std::vector<size_t> cl;
        const Vec3 d0 = regs[ii].surface.dir;
        for (size_t j : byArea)
            if (!done[j] && hasDir(regs[j].surface.kind) && std::abs(regs[j].surface.dir.dot(d0)) >= cosTol) cl.push_back(j);
        Vec3 sum = Vec3::Zero();
        for (size_t j : cl) sum += sn.area(j) * (regs[j].surface.dir.dot(d0) >= 0 ? regs[j].surface.dir : Vec3(-regs[j].surface.dir));
        const Vec3 rep = snapDir(sum.normalized());
        std::map<size_t, SurfaceSpec> next;
        for (size_t j : cl) next[j] = withDir(regs[j].surface, rep, sn.pts[j]);
        if (!sn.tryApply(next))
            for (size_t j : cl) {
                std::map<size_t, SurfaceSpec> one{{j, withDir(regs[j].surface, snapDir(regs[j].surface.dir), sn.pts[j])}};
                sn.tryApply(one);
            }
        for (size_t j : cl) done[j] = 1;
    }

    std::fill(done.begin(), done.end(), 0);
    for (size_t ii : byArea) {
        if (done[ii] || !hasAxis(regs[ii].surface.kind)) continue;
        const Vec3 d = regs[ii].surface.dir;
        auto perp = [&](const Point3& p) { return Point3(p - p.dot(d) * d); };
        const Point3 o0 = perp(regs[ii].surface.point);
        std::vector<size_t> cl;
        for (size_t j : byArea)
            if (!done[j] && hasAxis(regs[j].surface.kind) && std::abs(std::abs(regs[j].surface.dir.dot(d)) - 1) < 1e-12 &&
                (perp(regs[j].surface.point) - o0).norm() <= sn.limit)
                cl.push_back(j);
        Point3 o = Point3::Zero();
        double w = 0;
        for (size_t j : cl) o += sn.area(j) * perp(regs[j].surface.point), w += sn.area(j);
        o /= w;
        const int ax = worldAxis(d);
        Point3 og = o;
        if (ax >= 0 && grid)
            for (int k = 0; k < 3; ++k)
                if (k != ax) og[k] = gridRound(o[k]);
        for (const Point3& target : {og, o}) {
            std::map<size_t, SurfaceSpec> next;
            for (size_t j : cl) {
                SurfaceSpec s = regs[j].surface;
                s.point = target + s.point.dot(d) * d;
                auto f = refineLocked(s, sn.pts[j], Lock::Axis);
                next[j] = f.ok ? f.surface : s;
            }
            if (sn.tryApply(next)) break;
        }
        for (size_t j : cl) done[j] = 1;
    }

    for (size_t i = 0; grid && i < n; ++i) {
        SurfaceSpec s = regs[i].surface;
        switch (s.kind) {
            case Kind::Plane: {
                const double o = s.point.dot(s.dir);
                std::array<int, 3> ks{0, 1, 2};
                std::stable_sort(ks.begin(), ks.end(), [&](int a, int b) { return std::abs(s.dir[a]) > std::abs(s.dir[b]); });
                for (int k : ks) {
                    if (std::abs(s.dir[k]) < 1e-6) break;
                    const double x = o / s.dir[k];
                    SurfaceSpec t = s;
                    t.point += (gridRound(x) * s.dir[k] - o) * s.dir;
                    if (sn.tryApply({{i, t}})) break;
                }
                break;
            }
            case Kind::Cylinder: {
                s.radius = gridRound(s.radius);
                sn.tryApply({{i, s}});
                break;
            }
            case Kind::Sphere: {
                for (size_t j = 0; j < n; ++j) {
                    if (!hasAxis(regs[j].surface.kind)) continue;
                    const SurfaceSpec& a = regs[j].surface;
                    const Vec3 w = s.point - a.point;
                    const Vec3 off = w - w.dot(a.dir) * a.dir;
                    if (off.norm() <= sn.limit) {
                        SurfaceSpec t = s;
                        t.point = s.point - off;
                        if (sn.tryApply({{i, t}})) s = t;
                        break;
                    }
                }
                SurfaceSpec t = s;
                for (int k = 0; k < 3; ++k) t.point[k] = gridRound(t.point[k]);
                auto f = refineLocked(t, sn.pts[i], Lock::Axis);
                if (f.ok) t = f.surface;
                if (sn.tryApply({{i, t}})) s = t;
                t = s;
                t.radius = gridRound(t.radius);
                sn.tryApply({{i, t}});
                break;
            }
            case Kind::Torus: {
                const double h = s.point.dot(s.dir);
                SurfaceSpec t = s;
                t.point += (gridRound(h) - h) * s.dir;
                auto f = refineLocked(t, sn.pts[i], Lock::Axis);
                if (f.ok) {
                    t = f.surface;
                    const double h2 = t.point.dot(t.dir);
                    t.point += (gridRound(h2) - h2) * t.dir;
                }
                if (sn.tryApply({{i, t}})) s = t;
                t = s;
                t.radius = gridRound(t.radius);
                t.minorRadius = gridRound(t.minorRadius);
                sn.tryApply({{i, t}});
                break;
            }
            case Kind::Cone: {
                const double step = MESHFIT_ANGLE_GRID * PI / 180;
                SurfaceSpec t = s;
                t.halfAngle = std::round(s.halfAngle / step) * step;
                auto f = refineLocked(t, sn.pts[i], Lock::AxisAngle);
                if (f.ok) t = f.surface;
                if (sn.tryApply({{i, t}})) s = t;
                std::set<size_t> nbs;
                for (int tri : regs[i].tris)
                    for (int nb : c.topo->nbr[size_t(tri)])
                        for (size_t j = 0; j < n; ++j)
                            if (j != i && std::binary_search(regs[j].tris.begin(), regs[j].tris.end(), nb)) nbs.insert(j);
                const Vec3 d = s.dir;
                const double ta = std::tan(s.halfAngle);
                const double ha = s.point.dot(d);
                std::vector<double> apexes;
                for (size_t j : nbs) {
                    const SurfaceSpec& q = regs[j].surface;
                    if (q.kind == Kind::Plane && std::abs(std::abs(q.dir.dot(d)) - 1) < 1e-12) {
                        const double hp = q.point.dot(d);
                        const double r = gridRound(std::abs(hp - ha) * ta);
                        apexes.push_back(hp - (hp >= ha ? 1 : -1) * r / ta);
                    }
                    if (q.kind == Kind::Cylinder && std::abs(std::abs(q.dir.dot(d)) - 1) < 1e-12) {
                        const double hc = gridRound(ha + q.radius / ta);
                        apexes.push_back(hc - q.radius / ta);
                    }
                }
                apexes.push_back(gridRound(ha));
                for (double a : apexes) {
                    SurfaceSpec u = s;
                    u.point += (a - ha) * d;
                    if (sn.tryApply({{i, u}})) break;
                }
                break;
            }
            default: break;
        }
    }
    restoreTangency(c, regs, sn, grid);
    for (auto& g : regs) g.surface = canonical(g.surface);
}

}
