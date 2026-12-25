// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cutsim/stock.h"
#include "cutsim/cutsim_internal.h"

#include "toolpath/operations.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace construe::cutsim {

namespace {

constexpr double INF = std::numeric_limits<double>::infinity();

const Intervals EMPTY;

void removeSpan(Intervals& iv, double lo, double hi) {
    if (!(hi > lo) || iv.empty()) return;
    Intervals out;
    out.reserve(iv.size() + 1);
    for (const auto& [a, b] : iv) {
        if (b <= lo || a >= hi) {
            out.emplace_back(a, b);
            continue;
        }
        if (a < lo) out.emplace_back(a, lo);
        if (b > hi) out.emplace_back(hi, b);
    }
    iv.swap(out);
}

struct RadiusTable {
    const toolpath::ToolShape& t;
    double R, hMax;
    std::vector<double> table;
    explicit RadiusTable(const toolpath::ToolShape& tool) : t(tool), R(tool.diameter / 2), hMax(toolpath::cutterHeightAt(tool, tool.diameter / 2)) {
        table.resize(CUTSIM_RADIUS_TABLE);
        for (size_t k = 0; k < table.size(); ++k) {
            const double dz = hMax * double(k) / double(table.size() - 1);
            double lo = 0, hi = R;
            if (toolpath::cutterHeightAt(t, R) <= dz) {
                table[k] = R;
                continue;
            }
            for (int i = 0; i < 50; ++i) {
                const double mid = (lo + hi) / 2;
                (toolpath::cutterHeightAt(t, mid) <= dz ? lo : hi) = mid;
            }
            table[k] = lo;
        }
    }
    double at(double dz) const {
        if (dz < 0) return -1;
        if (dz >= hMax || hMax <= 0) return R;
        const double f = dz / hMax * double(table.size() - 1);
        const size_t k = size_t(f);
        if (k + 1 >= table.size()) return R;
        return table[k];
    }
};

bool rayTriangle(const Point3& o, int axis, const Point3& A, const Point3& B, const Point3& C, double& t) {
    Vec3 d = Vec3::Zero();
    d[axis] = 1;
    const Vec3 e1 = B - A, e2 = C - A;
    const Vec3 p = d.cross(e2);
    const double det = e1.dot(p);
    if (std::abs(det) < 1e-14) return false;
    const Vec3 s = o - A;
    const double u = s.dot(p) / det;
    if (u < 0 || u > 1) return false;
    const Vec3 q = s.cross(e1);
    const double v = d.dot(q) / det;
    if (v < 0 || u + v > 1) return false;
    t = e2.dot(q) / det;
    return true;
}

}

Stock Stock::box(const BBox3& b, double step) {
    Stock s;
    s.box_ = b;
    s.step_ = step;
    for (int a = 0; a < 3; ++a) s.n_[a] = std::max(1, int(std::ceil(b.sizes()[a] / step - 1e-9)));
    for (int a = 0; a < 3; ++a) {
        const auto r = s.rays(a);
        s.rays_[a].assign(size_t(r[0]) * size_t(r[1]), Intervals{{b.min()[a], b.max()[a]}});
    }
    return s;
}

Result<Stock> Stock::fromBody(const kernel::Kernel& k, const kernel::Shape& body, const BBox3& grid, double step, double chord, const Cancel* cancel) {
    auto mesh = toolpath::meshOf(k, body, chord, cancel);
    if (!mesh) return mesh.error();
    Stock s = box(grid, step);
    for (int a = 0; a < 3; ++a) {
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        const auto r = s.rays(a);
        std::vector<std::vector<int>> bins(static_cast<size_t>(r[0]) * static_cast<size_t>(r[1]));
        for (size_t ti = 0; ti < mesh->triangles.size(); ++ti) {
            const auto& t = mesh->triangles[ti];
            double lo[2] = {INF, INF}, hi[2] = {-INF, -INF};
            for (int c = 0; c < 3; ++c) {
                const Point3& p = mesh->vertices[size_t(t[size_t(c)])];
                lo[0] = std::min(lo[0], p[u]), hi[0] = std::max(hi[0], p[u]);
                lo[1] = std::min(lo[1], p[v]), hi[1] = std::max(hi[1], p[v]);
            }
            const int i0 = std::max(0, int(std::floor((lo[0] - grid.min()[u]) / step - 0.5))), i1 = std::min(r[0] - 1, int(std::ceil((hi[0] - grid.min()[u]) / step - 0.5)));
            const int j0 = std::max(0, int(std::floor((lo[1] - grid.min()[v]) / step - 0.5))), j1 = std::min(r[1] - 1, int(std::ceil((hi[1] - grid.min()[v]) / step - 0.5)));
            for (int i = i0; i <= i1; ++i)
                for (int j = j0; j <= j1; ++j) bins[size_t(i) * size_t(r[1]) + size_t(j)].push_back(int(ti));
        }
        for (int i = 0; i < r[0]; ++i) {
            if (cancelled(cancel)) return Error("CUTSIM_CANCELLED");
            for (int j = 0; j < r[1]; ++j) {
                const Point2 c = s.rayCentre(a, i, j);
                Point3 o = Point3::Zero();
                o[u] = c.x(), o[v] = c.y(), o[a] = grid.min()[a] - 1;
                std::vector<double> ts;
                for (int ti : bins[size_t(i) * size_t(r[1]) + size_t(j)]) {
                    const auto& t = mesh->triangles[size_t(ti)];
                    double h = 0;
                    if (rayTriangle(o, a, mesh->vertices[size_t(t[0])], mesh->vertices[size_t(t[1])], mesh->vertices[size_t(t[2])], h)) ts.push_back(o[a] + h);
                }
                std::sort(ts.begin(), ts.end());
                ts.erase(std::unique(ts.begin(), ts.end(), [](double x, double y) { return std::abs(x - y) < CUTSIM_HIT_MERGE; }), ts.end());
                Intervals iv;
                for (size_t q = 0; q + 1 < ts.size(); q += 2) {
                    const double x0 = std::max(ts[q], grid.min()[a]), x1 = std::min(ts[q + 1], grid.max()[a]);
                    if (x1 > x0) iv.emplace_back(x0, x1);
                }
                s.ray(a, i, j) = std::move(iv);
            }
        }
    }
    return s;
}

std::array<int, 2> Stock::rays(int axis) const { return {n_[size_t((axis + 1) % 3)], n_[size_t((axis + 2) % 3)]}; }

const Intervals& Stock::ray(int axis, int i, int j) const {
    const auto r = rays(axis);
    if (i < 0 || j < 0 || i >= r[0] || j >= r[1]) return EMPTY;
    return rays_[size_t(axis)][size_t(i) * size_t(r[1]) + size_t(j)];
}

Intervals& Stock::ray(int axis, int i, int j) { return rays_[size_t(axis)][size_t(i) * size_t(rays(axis)[1]) + size_t(j)]; }

Point2 Stock::rayCentre(int axis, int i, int j) const {
    const int u = (axis + 1) % 3, v = (axis + 2) % 3;
    return Point2(box_.min()[u] + (i + 0.5) * step_, box_.min()[v] + (j + 0.5) * step_);
}

double Stock::volume() const {
    double sum = 0;
    for (int a = 0; a < 3; ++a) {
        double l = 0;
        for (const auto& iv : rays_[size_t(a)])
            for (const auto& [x0, x1] : iv) l += x1 - x0;
        sum += l * step_ * step_;
    }
    return sum / 3;
}

bool Stock::inside(const Point3& p) const {
    if (!box_.contains(p)) return false;
    const int i = std::clamp(int(std::floor((p.x() - box_.min().x()) / step_)), 0, n_[0] - 1);
    const int j = std::clamp(int(std::floor((p.y() - box_.min().y()) / step_)), 0, n_[1] - 1);
    for (const auto& [a, b] : ray(2, i, j))
        if (p.z() >= a && p.z() <= b) return true;
    return false;
}

Stock Stock::moved(const Mat3& R, const Vec3& t) const {
    BBox3 nb;
    for (int c = 0; c < 8; ++c)
        nb.extend(Point3(R * Point3((c & 1) ? box_.max().x() : box_.min().x(), (c & 2) ? box_.max().y() : box_.min().y(), (c & 4) ? box_.max().z() : box_.min().z()) + t));
    Stock s = box(nb, step_);
    const Mat3 Ri = R.transpose();
    const double ds = step_ * CUTSIM_RESAMPLE_SHARE;
    for (int a = 0; a < 3; ++a) {
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        const auto r = s.rays(a);
        for (int i = 0; i < r[0]; ++i)
            for (int j = 0; j < r[1]; ++j) {
                const Point2 c = s.rayCentre(a, i, j);
                Intervals iv;
                bool in = false;
                double start = 0;
                const int n = int(std::ceil((nb.max()[a] - nb.min()[a]) / ds));
                for (int k = 0; k <= n; ++k) {
                    const double x = std::min(nb.min()[a] + k * ds, nb.max()[a]);
                    Point3 q = Point3::Zero();
                    q[u] = c.x(), q[v] = c.y(), q[a] = x;
                    const bool here = inside(Point3(Ri * (q - t)));
                    if (here && !in) start = x;
                    if (!here && in) iv.emplace_back(start, x);
                    in = here;
                }
                if (in) iv.emplace_back(start, nb.max()[a]);
                s.ray(a, i, j) = std::move(iv);
            }
    }
    return s;
}

void Stock::cut(const toolpath::ToolShape& tool, const Point3& a, const Point3& b) {
    const double R = tool.diameter / 2;
    if (!(R > 0)) return;
    const RadiusTable rt(tool);
    const double len = (b - a).norm();
    const int ns = std::max(1, int(std::ceil(len / (step_ * CUTSIM_SAMPLE_SHARE))));
    {
        const auto r = rays(2);
        const double x0 = std::min(a.x(), b.x()) - R, x1 = std::max(a.x(), b.x()) + R;
        const double y0 = std::min(a.y(), b.y()) - R, y1 = std::max(a.y(), b.y()) + R;
        const int i0 = std::max(0, int(std::floor((x0 - box_.min().x()) / step_ - 0.5))), i1 = std::min(r[0] - 1, int(std::ceil((x1 - box_.min().x()) / step_ - 0.5)));
        const int j0 = std::max(0, int(std::floor((y0 - box_.min().y()) / step_ - 0.5))), j1 = std::min(r[1] - 1, int(std::ceil((y1 - box_.min().y()) / step_ - 0.5)));
        const Vec2 d(b.x() - a.x(), b.y() - a.y());
        for (int i = i0; i <= i1; ++i)
            for (int j = j0; j <= j1; ++j) {
                Intervals& iv = ray(2, i, j);
                if (iv.empty()) continue;
                const Point2 c = rayCentre(2, i, j);
                double zl = INF;
                auto probe = [&](double s) {
                    const Point3 q = a + (b - a) * s;
                    const double dist = std::hypot(c.x() - q.x(), c.y() - q.y());
                    if (dist <= R) zl = std::min(zl, q.z() + toolpath::cutterHeightAt(tool, dist));
                };
                for (int k = 0; k <= ns; ++k) probe(double(k) / ns);
                const double dd = d.squaredNorm();
                if (dd > 1e-18) probe(std::clamp((Vec2(c.x() - a.x(), c.y() - a.y())).dot(d) / dd, 0.0, 1.0));
                if (zl < INF) removeSpan(iv, zl, INF);
            }
    }
    for (int axis : {0, 1}) {
        const int other = 1 - axis;
        const auto r = rays(axis);
        for (int k = 0; k <= ns; ++k) {
            const Point3 q = a + (b - a) * (double(k) / ns);
            const int iOther = axis == 0 ? 0 : 1;
            const int iZ = 1 - iOther;
            const double oMin = box_.min()[other], zMin = box_.min().z();
            const int o0 = std::max(0, int(std::floor((q[other] - R - oMin) / step_ - 0.5)));
            const int o1 = std::min(r[size_t(iOther)] - 1, int(std::ceil((q[other] + R - oMin) / step_ - 0.5)));
            const int z0 = std::max(0, int(std::floor((q.z() - zMin) / step_ - 0.5)));
            const int z1 = r[size_t(iZ)] - 1;
            for (int io = o0; io <= o1; ++io)
                for (int iz = z0; iz <= z1; ++iz) {
                    const int i = iOther == 0 ? io : iz, j = iOther == 0 ? iz : io;
                    Intervals& iv = ray(axis, i, j);
                    if (iv.empty()) continue;
                    const Point2 c = rayCentre(axis, i, j);
                    const double cOther = iOther == 0 ? c.x() : c.y(), cz = iOther == 0 ? c.y() : c.x();
                    const double rmax = rt.at(cz - q.z());
                    const double dOther = cOther - q[other];
                    if (rmax < 0 || std::abs(dOther) > rmax) continue;
                    const double half = std::sqrt(rmax * rmax - dOther * dOther);
                    removeSpan(iv, q[axis] - half, q[axis] + half);
                }
        }
    }
}

std::array<float, 3> deviationColor(double value, double tolerance) {
    if (value < -tolerance) return {0.85f, 0.15f, 0.15f};
    if (value > tolerance) return {0.20f, 0.35f, 0.90f};
    return {0.20f, 0.75f, 0.30f};
}

double deviationAt(const Stock& part, const Point3& p) {
    const BBox3& b = part.bounds();
    const double st = part.step();
    auto cell = [&](int axis, double c, int n) { return std::clamp(int(std::floor((c - b.min()[axis]) / st)), 0, n - 1); };
    bool inside = false;
    double best = INF;
    for (int a = 0; a < 3; ++a) {
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        const auto n = part.rays(a);
        const Intervals& iv = part.ray(a, cell(u, p[u], n[0]), cell(v, p[v], n[1]));
        for (const auto& [x0, x1] : iv) {
            if (a == 2 && p[a] > x0 + CUTSIM_INSIDE_TOL && p[a] < x1 - CUTSIM_INSIDE_TOL) inside = true;
            best = std::min({best, std::abs(p[a] - x0), std::abs(p[a] - x1)});
        }
    }
    if (best == INF) best = b.sizes().norm();
    return inside ? -best : best;
}

Comparison compare(const Stock& rest, const Stock& part, double tolerance) {
    Comparison c;
    for (int a = 0; a < 3; ++a) {
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        const auto r = rest.rays(a);
        for (int i = 0; i < r[0]; ++i)
            for (int j = 0; j < r[1]; ++j) {
                const Point2 cc = rest.rayCentre(a, i, j);
                for (const auto& [x0, x1] : rest.ray(a, i, j))
                    for (double t : {x0, x1}) {
                        Point3 at = Point3::Zero();
                        at[u] = cc.x(), at[v] = cc.y(), at[a] = t;
                        const double dv = deviationAt(part, at);
                        if (dv > c.maxUndercut) c.maxUndercut = dv, c.undercutAt = at;
                        if (-dv > c.maxGouge) c.maxGouge = -dv, c.gougeAt = at;
                        if (std::abs(dv) > tolerance) c.points.push_back({at, dv});
                    }
            }
    }
    return c;
}

SurfaceMesh surface(const Stock& rest, const Stock* part, double tolerance) {
    SurfaceMesh m;
    const float h = float(rest.step() / 2);
    for (int a = 0; a < 3; ++a) {
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        const auto r = rest.rays(a);
        for (int i = 0; i < r[0]; ++i)
            for (int j = 0; j < r[1]; ++j) {
                const Point2 cc = rest.rayCentre(a, i, j);
                for (const auto& [x0, x1] : rest.ray(a, i, j))
                    for (double t : {x0, x1}) {
                        Point3 at = Point3::Zero();
                        at[u] = cc.x(), at[v] = cc.y(), at[a] = t;
                        const std::array<float, 3> col = part ? deviationColor(deviationAt(*part, at), tolerance) : std::array<float, 3>{0.6f, 0.6f, 0.62f};
                        const int base = int(m.vertices.size());
                        for (int q = 0; q < 4; ++q) {
                            std::array<float, 3> p{};
                            p[size_t(a)] = float(t);
                            p[size_t(u)] = float(cc.x()) + ((q == 1 || q == 2) ? h : -h);
                            p[size_t(v)] = float(cc.y()) + (q >= 2 ? h : -h);
                            m.vertices.push_back(p);
                            m.colors.push_back(col);
                        }
                        m.triangles.push_back({base, base + 1, base + 2});
                        m.triangles.push_back({base, base + 2, base + 3});
                    }
            }
    }
    return m;
}

}
