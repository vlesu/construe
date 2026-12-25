// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "freeform/internal.h"

#include "base_geom/constants.h"

#include <Eigen/Dense>

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

namespace construe::freeform {

namespace {

using IEdge = std::pair<int, int>;
IEdge iedge(int a, int b) { return a < b ? IEdge{a, b} : IEdge{b, a}; }

struct Level {
    int nv = 0;
    int n = 1;
    std::vector<std::vector<int>> grids;
    std::set<IEdge> sharp;
};

struct Adjacency {
    std::vector<std::vector<int>> nbrs;
    std::vector<std::vector<int>> quads;
    std::vector<std::array<int, 4>> quadV;
    std::map<IEdge, std::vector<int>> edgeQuads;
};

Adjacency adjacency(const Level& L) {
    Adjacency a;
    a.nbrs.resize(size_t(L.nv));
    a.quads.resize(size_t(L.nv));
    const int w = L.n + 1;
    for (const auto& g : L.grids)
        for (int i = 0; i < L.n; ++i)
            for (int j = 0; j < L.n; ++j) {
                const std::array<int, 4> q = {g[size_t(i * w + j)], g[size_t((i + 1) * w + j)], g[size_t((i + 1) * w + j + 1)],
                                              g[size_t(i * w + j + 1)]};
                const int qi = int(a.quadV.size());
                a.quadV.push_back(q);
                for (int k = 0; k < 4; ++k) {
                    const int x = q[size_t(k)], y = q[size_t((k + 1) % 4)];
                    a.quads[size_t(x)].push_back(qi);
                    auto& eq = a.edgeQuads[iedge(x, y)];
                    if (eq.empty()) {
                        a.nbrs[size_t(x)].push_back(y);
                        a.nbrs[size_t(y)].push_back(x);
                    }
                    eq.push_back(qi);
                }
            }
    return a;
}

int sharpCount(const Level& L, const Adjacency& a, int v, std::array<int, 2>* ends = nullptr) {
    int s = 0;
    for (int u : a.nbrs[size_t(v)])
        if (L.sharp.count(iedge(u, v))) {
            if (ends && s < 2) (*ends)[size_t(s)] = u;
            ++s;
        }
    return s;
}

struct Step {
    Level next;
    std::vector<IEdge> edges;
    int faceBase = 0;
};

Step refineTopology(const Level& L, const Adjacency& a) {
    Step s;
    std::map<IEdge, int> edgeIndex;
    for (const auto& q : a.quadV)
        for (int k = 0; k < 4; ++k) {
            const IEdge e = iedge(q[size_t(k)], q[size_t((k + 1) % 4)]);
            if (edgeIndex.emplace(e, L.nv + int(s.edges.size())).second) s.edges.push_back(e);
        }
    s.faceBase = L.nv + int(s.edges.size());
    s.next.nv = s.faceBase + int(a.quadV.size());
    s.next.n = 2 * L.n;
    const int w = L.n + 1, w2 = s.next.n + 1;
    int quad = 0;
    for (const auto& g : L.grids) {
        std::vector<int> ng(size_t(w2 * w2));
        for (int i = 0; i <= L.n; ++i)
            for (int j = 0; j <= L.n; ++j) {
                ng[size_t(2 * i * w2 + 2 * j)] = g[size_t(i * w + j)];
                if (i < L.n) ng[size_t((2 * i + 1) * w2 + 2 * j)] = edgeIndex.at(iedge(g[size_t(i * w + j)], g[size_t((i + 1) * w + j)]));
                if (j < L.n) ng[size_t(2 * i * w2 + 2 * j + 1)] = edgeIndex.at(iedge(g[size_t(i * w + j)], g[size_t(i * w + j + 1)]));
            }
        for (int i = 0; i < L.n; ++i)
            for (int j = 0; j < L.n; ++j) ng[size_t((2 * i + 1) * w2 + 2 * j + 1)] = s.faceBase + quad++;
        s.next.grids.push_back(std::move(ng));
    }
    for (const auto& e : L.sharp) {
        const int m = edgeIndex.at(e);
        s.next.sharp.insert(iedge(e.first, m));
        s.next.sharp.insert(iedge(m, e.second));
    }
    return s;
}

template <class V>
std::vector<V> refineValues(const Level& L, const Adjacency& a, const Step& s, const std::vector<V>& P) {
    const V zero = P[0] * 0.0;
    std::vector<V> out(size_t(s.next.nv), zero);
    for (size_t q = 0; q < a.quadV.size(); ++q) {
        V f = zero;
        for (int v : a.quadV[q]) f += P[size_t(v)];
        out[size_t(s.faceBase) + q] = f * 0.25;
    }
    for (size_t k = 0; k < s.edges.size(); ++k) {
        const IEdge e = s.edges[k];
        const auto& qs = a.edgeQuads.at(e);
        V v = P[size_t(e.first)] + P[size_t(e.second)];
        if (L.sharp.count(e) || qs.size() != 2) {
            v *= 0.5;
        } else {
            v += out[size_t(s.faceBase + qs[0])] + out[size_t(s.faceBase + qs[1])];
            v *= 0.25;
        }
        out[size_t(L.nv) + k] = v;
    }
    for (int v = 0; v < L.nv; ++v) {
        std::array<int, 2> ends{};
        const int sc = sharpCount(L, a, v, &ends);
        const V& p = P[size_t(v)];
        if (sc >= 3) {
            out[size_t(v)] = p;
        } else if (sc == 2) {
            out[size_t(v)] = (P[size_t(ends[0])] + p * 6.0 + P[size_t(ends[1])]) * 0.125;
        } else {
            const auto& nb = a.nbrs[size_t(v)];
            const double n = double(nb.size());
            V q = zero, r = zero;
            for (int qi : a.quads[size_t(v)]) q += out[size_t(s.faceBase + qi)];
            q *= 1.0 / double(a.quads[size_t(v)].size());
            for (int u : nb) r += (p + P[size_t(u)]) * 0.5;
            r *= 1.0 / n;
            out[size_t(v)] = (q + r * 2.0 + p * (n - 3.0)) * (1.0 / n);
        }
    }
    return out;
}

template <class V>
std::vector<V> limitValues(const Level& L, const Adjacency& a, const std::vector<V>& P) {
    const V zero = P[0] * 0.0;
    std::vector<V> out(size_t(L.nv), zero);
    for (int v = 0; v < L.nv; ++v) {
        std::array<int, 2> ends{};
        const int sc = sharpCount(L, a, v, &ends);
        const V& p = P[size_t(v)];
        if (sc >= 3) {
            out[size_t(v)] = p;
        } else if (sc == 2) {
            out[size_t(v)] = (P[size_t(ends[0])] + p * 4.0 + P[size_t(ends[1])]) * (1.0 / 6.0);
        } else {
            const auto& nb = a.nbrs[size_t(v)];
            const double n = double(nb.size());
            V e = zero, f = zero;
            for (int u : nb) e += P[size_t(u)];
            for (int qi : a.quads[size_t(v)]) {
                const auto& q = a.quadV[size_t(qi)];
                const int k = int(std::find(q.begin(), q.end(), v) - q.begin());
                f += P[size_t(q[size_t((k + 2) % 4)])];
            }
            out[size_t(v)] = (p * (n * n) + e * 4.0 + f) * (1.0 / (n * (n + 5.0)));
        }
    }
    return out;
}

struct Base {
    std::vector<std::string> ids;
    std::map<std::string, int, IdLess> index;
    std::vector<Side> sides;
    Level level;
};

Base baseOf(const Cage& cage, const std::set<Edge>& sharp) {
    Base b;
    for (const auto& [id, p] : cage.nodes) {
        b.index[id] = int(b.ids.size());
        b.ids.push_back(id);
    }
    b.sides = outerSides(cage);
    b.level.nv = int(b.ids.size());
    b.level.n = 1;
    for (const auto& s : b.sides)
        b.level.grids.push_back({b.index.at(s.nodes[0]), b.index.at(s.nodes[3]), b.index.at(s.nodes[1]), b.index.at(s.nodes[2])});
    for (const auto& e : sharp)
        if (b.index.count(e.first) && b.index.count(e.second)) b.level.sharp.insert(iedge(b.index.at(e.first), b.index.at(e.second)));
    return b;
}

struct Chain {
    std::vector<Level> levels;
    std::vector<Adjacency> adj;
    std::vector<Step> steps;
};

Chain chainTo(const Level& l0, int k) {
    Chain c;
    c.levels.push_back(l0);
    c.adj.push_back(adjacency(l0));
    for (int i = 0; i < k; ++i) {
        c.steps.push_back(refineTopology(c.levels.back(), c.adj.back()));
        c.levels.push_back(c.steps.back().next);
        c.adj.push_back(adjacency(c.levels.back()));
    }
    return c;
}

template <class V>
std::vector<V> limitAt(const Chain& c, int k, std::vector<V> P) {
    for (int i = 0; i < k; ++i) P = refineValues(c.levels[size_t(i)], c.adj[size_t(i)], c.steps[size_t(i)], P);
    return limitValues(c.levels[size_t(k)], c.adj[size_t(k)], P);
}

std::vector<double> uniformKnots(int m, int p) {
    std::vector<double> U(size_t(m + p + 1));
    for (int i = 0; i <= p; ++i) U[size_t(i)] = 0, U[size_t(m + i)] = 1;
    for (int j = 1; j < m - p; ++j) {
        double s = 0;
        for (int i = j; i < j + p; ++i) s += double(i) / double(m - 1);
        U[size_t(j + p)] = s / p;
    }
    return U;
}

int findSpan(int n, int p, double t, const std::vector<double>& U) {
    if (t >= U[size_t(n)]) return n - 1;
    if (t <= U[size_t(p)]) return p;
    int lo = p, hi = n;
    int mid = (lo + hi) / 2;
    while (t < U[size_t(mid)] || t >= U[size_t(mid + 1)]) {
        if (t < U[size_t(mid)]) hi = mid;
        else lo = mid;
        mid = (lo + hi) / 2;
    }
    return mid;
}

std::vector<std::vector<double>> basisDerivs(int span, double t, int p, int nd, const std::vector<double>& U) {
    std::vector<std::vector<double>> ndu(size_t(p + 1), std::vector<double>(size_t(p + 1))), a(2, std::vector<double>(size_t(p + 1)));
    std::vector<double> left(size_t(p + 1)), right(size_t(p + 1));
    ndu[0][0] = 1;
    for (int j = 1; j <= p; ++j) {
        left[size_t(j)] = t - U[size_t(span + 1 - j)];
        right[size_t(j)] = U[size_t(span + j)] - t;
        double saved = 0;
        for (int r = 0; r < j; ++r) {
            ndu[size_t(j)][size_t(r)] = right[size_t(r + 1)] + left[size_t(j - r)];
            const double temp = ndu[size_t(r)][size_t(j - 1)] / ndu[size_t(j)][size_t(r)];
            ndu[size_t(r)][size_t(j)] = saved + right[size_t(r + 1)] * temp;
            saved = left[size_t(j - r)] * temp;
        }
        ndu[size_t(j)][size_t(j)] = saved;
    }
    std::vector<std::vector<double>> ders(size_t(nd + 1), std::vector<double>(size_t(p + 1), 0.0));
    for (int j = 0; j <= p; ++j) ders[0][size_t(j)] = ndu[size_t(j)][size_t(p)];
    for (int r = 0; r <= p; ++r) {
        int s1 = 0, s2 = 1;
        a[0][0] = 1;
        for (int k = 1; k <= nd; ++k) {
            double d = 0;
            const int rk = r - k, pk = p - k;
            if (r >= k) {
                a[size_t(s2)][0] = a[size_t(s1)][0] / ndu[size_t(pk + 1)][size_t(rk)];
                d = a[size_t(s2)][0] * ndu[size_t(rk)][size_t(pk)];
            }
            const int j1 = rk >= -1 ? 1 : -rk, j2 = r - 1 <= pk ? k - 1 : p - r;
            for (int j = j1; j <= j2; ++j) {
                a[size_t(s2)][size_t(j)] = (a[size_t(s1)][size_t(j)] - a[size_t(s1)][size_t(j - 1)]) / ndu[size_t(pk + 1)][size_t(rk + j)];
                d += a[size_t(s2)][size_t(j)] * ndu[size_t(rk + j)][size_t(pk)];
            }
            if (r <= pk) {
                a[size_t(s2)][size_t(k)] = -a[size_t(s1)][size_t(k - 1)] / ndu[size_t(pk + 1)][size_t(r)];
                d += a[size_t(s2)][size_t(k)] * ndu[size_t(r)][size_t(pk)];
            }
            ders[size_t(k)][size_t(r)] = d;
            std::swap(s1, s2);
        }
    }
    int r = p;
    for (int k = 1; k <= nd; ++k) {
        for (int j = 0; j <= p; ++j) ders[size_t(k)][size_t(j)] *= r;
        r *= p - k;
    }
    return ders;
}

const Eigen::MatrixXd& collocationInverse(int m) {
    static std::map<int, Eigen::MatrixXd> cache;
    static std::mutex mu;
    std::lock_guard lock(mu);
    auto it = cache.find(m);
    if (it != cache.end()) return it->second;
    const int p = std::min(3, m - 1);
    const auto U = uniformKnots(m, p);
    Eigen::MatrixXd A = Eigen::MatrixXd::Zero(m, m);
    for (int i = 0; i < m; ++i) {
        const double t = double(i) / double(m - 1);
        const int span = findSpan(m, p, t, U);
        const auto d = basisDerivs(span, t, p, 0, U);
        for (int j = 0; j <= p; ++j) A(i, span - p + j) = d[0][size_t(j)];
    }
    return cache.emplace(m, A.inverse()).first->second;
}

template <class V>
std::vector<V> interpolate(const std::vector<V>& q) {
    const int m = int(q.size());
    const Eigen::MatrixXd& Mi = collocationInverse(m);
    std::vector<V> out(q.size(), q[0] * 0.0);
    for (int i = 0; i < m; ++i)
        for (int j = 0; j < m; ++j)
            if (Mi(i, j) != 0.0) out[size_t(i)] += q[size_t(j)] * Mi(i, j);
    return out;
}

template <class V>
std::vector<V> interpolateGridUniform(const std::vector<V>& g, int m) {
    std::vector<V> rows(g.size(), g[0] * 0.0), out(g.size(), g[0] * 0.0);
    for (int i = 0; i < m; ++i) {
        std::vector<V> r(g.begin() + i * m, g.begin() + (i + 1) * m);
        const auto pr = interpolate(r);
        for (int j = 0; j < m; ++j) rows[size_t(i * m + j)] = pr[size_t(j)];
    }
    for (int j = 0; j < m; ++j) {
        std::vector<V> c;
        for (int i = 0; i < m; ++i) c.push_back(rows[size_t(i * m + j)]);
        const auto pc = interpolate(c);
        for (int i = 0; i < m; ++i) out[size_t(i * m + j)] = pc[size_t(i)];
    }
    return out;
}

template <class V>
V evalTensor(const std::vector<V>& P, int m, int p, const std::vector<double>& U, double u, double v) {
    const int su = findSpan(m, p, u, U), sv = findSpan(m, p, v, U);
    const auto bu = basisDerivs(su, u, p, 0, U)[0], bv = basisDerivs(sv, v, p, 0, U)[0];
    V out = P[0] * 0.0;
    for (int a = 0; a <= p; ++a)
        for (int b = 0; b <= p; ++b) out += P[size_t((su - p + a) * m + (sv - p + b))] * (bu[size_t(a)] * bv[size_t(b)]);
    return out;
}

template <class V>
std::vector<std::vector<V>> sideGrids(const Chain& c, int k, const std::vector<V>& limit) {
    std::vector<std::vector<V>> out;
    for (const auto& g : c.levels[size_t(k)].grids) {
        std::vector<V> v;
        for (int idx : g) v.push_back(limit[size_t(idx)]);
        out.push_back(std::move(v));
    }
    return out;
}

Surface surfaceOf(const std::vector<Point3>& grid, int m) {
    Surface s;
    s.degree = std::min(3, m - 1);
    s.knots = uniformKnots(m, s.degree);
    s.n = m;
    s.poles = interpolateGridUniform(grid, m);
    return s;
}

Curve curveOf(const std::vector<Point3>& pts) {
    Curve c;
    const int m = int(pts.size());
    c.degree = std::min(3, m - 1);
    c.knots = uniformKnots(m, c.degree);
    c.poles = interpolate(pts);
    return c;
}

template <class V>
std::vector<V> boundary(const std::vector<V>& g, int n, int k) {
    const int w = n + 1;
    std::vector<V> out;
    for (int t = 0; t <= n; ++t) {
        int i = 0, j = 0;
        if (k == 0) i = t, j = 0;
        else if (k == 1) i = n, j = t;
        else if (k == 2) i = n - t, j = n;
        else i = 0, j = n - t;
        out.push_back(g[size_t(i * w + j)]);
    }
    return out;
}

std::pair<double, double> boundaryParam(int k, double t) {
    if (k == 0) return {t, 0.0};
    if (k == 1) return {1.0, t};
    if (k == 2) return {1.0 - t, 1.0};
    return {0.0, 1.0 - t};
}

Vec3 normalAt(const Surface& s, double u, double v) {
    const auto d = evalSurfaceDerivs(s, u, v);
    const Vec3 n = d[1].cross(d[2]);
    return n.norm() > 1e-300 ? Vec3(n.normalized()) : Vec3(Vec3::UnitZ());
}

double normalCurvature(const Surface& s, double u, double v, const Vec3& w) {
    const auto d = evalSurfaceDerivs(s, u, v);
    const Vec3 n = d[1].cross(d[2]).normalized();
    const double E = d[1].dot(d[1]), F = d[1].dot(d[2]), G = d[2].dot(d[2]);
    const double det = E * G - F * F;
    if (!(det > 1e-300)) return 0;
    const double wu = w.dot(d[1]), wv = w.dot(d[2]);
    const double a = (G * wu - F * wv) / det, b = (E * wv - F * wu) / det;
    const double L = d[3].dot(n), M = d[4].dot(n), N = d[5].dot(n);
    const double I = a * a * E + 2 * a * b * F + b * b * G;
    return I > 1e-300 ? (a * a * L + 2 * a * b * M + b * b * N) / I : 0;
}

}

Point3 evalCurve(const Curve& c, double t) {
    const int m = int(c.poles.size()), p = c.degree;
    const int span = findSpan(m, p, t, c.knots);
    const auto b = basisDerivs(span, t, p, 0, c.knots)[0];
    Point3 out = Point3::Zero();
    for (int j = 0; j <= p; ++j) out += b[size_t(j)] * c.poles[size_t(span - p + j)];
    return out;
}

Point3 evalSurface(const Surface& s, double u, double v) { return evalTensor(s.poles, s.n, s.degree, s.knots, u, v); }

std::array<Vec3, 6> evalSurfaceDerivs(const Surface& s, double u, double v) {
    const int p = s.degree, m = s.n;
    const int su = findSpan(m, p, u, s.knots), sv = findSpan(m, p, v, s.knots);
    const auto bu = basisDerivs(su, u, p, 2, s.knots), bv = basisDerivs(sv, v, p, 2, s.knots);
    std::array<Vec3, 6> out;
    out.fill(Vec3::Zero());
    for (int a = 0; a <= p; ++a)
        for (int b = 0; b <= p; ++b) {
            const Point3& P = s.poles[size_t((su - p + a) * m + (sv - p + b))];
            out[0] += bu[0][size_t(a)] * bv[0][size_t(b)] * P;
            out[1] += bu[1][size_t(a)] * bv[0][size_t(b)] * P;
            out[2] += bu[0][size_t(a)] * bv[1][size_t(b)] * P;
            out[3] += bu[2][size_t(a)] * bv[0][size_t(b)] * P;
            out[4] += bu[1][size_t(a)] * bv[1][size_t(b)] * P;
            out[5] += bu[0][size_t(a)] * bv[2][size_t(b)] * P;
        }
    return out;
}

namespace {

double distanceToSurface(const Surface& s, const Point3& q, double u, double v) {
    for (int it = 0; it < 12; ++it) {
        const auto d = evalSurfaceDerivs(s, u, v);
        const Vec3 r = d[0] - q;
        const double a = d[1].dot(d[1]) + r.dot(d[3]), b = d[1].dot(d[2]) + r.dot(d[4]), c = d[2].dot(d[2]) + r.dot(d[5]);
        const double gu = r.dot(d[1]), gv = r.dot(d[2]), det = a * c - b * b;
        if (std::abs(det) < 1e-300) break;
        const double du = (c * gu - b * gv) / det, dv = (a * gv - b * gu) / det;
        u = std::clamp(u - du, 0.0, 1.0);
        v = std::clamp(v - dv, 0.0, 1.0);
        if (std::abs(du) + std::abs(dv) < 1e-12) break;
    }
    return (evalSurface(s, u, v) - q).norm();
}

}

Result<Conversion> convert(const Cage& cage, const std::set<Edge>& sharp, double tolerance, int fixedLevel) {
    const Base b = baseOf(cage, sharp);
    std::vector<Point3> P0;
    for (const auto& id : b.ids) P0.push_back(cage.nodes.at(id));
    const int first = fixedLevel > 0 ? fixedLevel : 2;
    const int last = fixedLevel > 0 ? fixedLevel : FREEFORM_MAX_LEVEL;
    const Chain chain = chainTo(b.level, last + 1);
    Conversion out;
    for (int k = first; k <= last; ++k) {
        const auto lk = limitAt(chain, k, P0);
        const auto grids = sideGrids(chain, k, lk);
        const int m = (1 << k) + 1;
        std::vector<Surface> surfs;
        for (const auto& g : grids) surfs.push_back(surfaceOf(g, m));
        double dev = 0;
        if (fixedLevel == 0) {
            const auto lk1 = limitAt(chain, k + 1, P0);
            const auto g1 = sideGrids(chain, k + 1, lk1);
            const int n1 = 1 << (k + 1);
            for (size_t f = 0; f < surfs.size(); ++f)
                for (int i = 0; i <= n1; ++i)
                    for (int j = 0; j <= n1; ++j) {
                        if (i % 2 == 0 && j % 2 == 0) continue;
                        dev = std::max(dev, distanceToSurface(surfs[f], g1[f][size_t(i * (n1 + 1) + j)], double(i) / n1, double(j) / n1));
                    }
            if (dev > tolerance && k < last) continue;
        }
        out.level = k;
        out.deviation = dev;
        const auto& L = chain.levels[size_t(k)];
        const auto& A = chain.adj[size_t(k)];
        for (size_t i = 0; i < b.ids.size(); ++i) out.vertices[b.ids[i]] = lk[i];
        for (size_t f = 0; f < b.sides.size(); ++f) {
            FaceGeom fg;
            fg.side = b.sides[f];
            fg.surface = surfs[f];
            fg.inside = evalSurface(fg.surface, 0.5, 0.5);
            fg.outward = normalAt(fg.surface, 0.5, 0.5);
            out.faces.push_back(std::move(fg));
        }
        std::map<Edge, std::pair<size_t, int>> seen;
        for (size_t f = 0; f < b.sides.size(); ++f)
            for (int c = 0; c < 4; ++c) {
                const std::string& x = b.sides[f].nodes[size_t(c)];
                const std::string& y = b.sides[f].nodes[size_t((c + 1) % 4)];
                const Edge e = edgeOf(x, y);
                if (seen.count(e)) continue;
                seen[e] = {f, c};
                auto pts = boundary(grids[f], L.n, c);
                if (x != e.first) std::reverse(pts.begin(), pts.end());
                out.edges.push_back({e, curveOf(pts), sharp.count(e) > 0});
            }
        std::map<Edge, std::vector<std::pair<size_t, int>>> edgeFaces;
        for (size_t f = 0; f < b.sides.size(); ++f)
            for (int c = 0; c < 4; ++c) edgeFaces[edgeOf(b.sides[f].nodes[size_t(c)], b.sides[f].nodes[size_t((c + 1) % 4)])].push_back({f, c});
        const auto& A0 = chain.adj[0];
        for (const auto& eg : out.edges) {
            const auto& fs = edgeFaces[eg.nodes];
            if (fs.size() != 2) continue;
            std::string kind = "ordinary";
            if (eg.sharp) {
                kind = "crease";
            } else {
                for (const auto& nid : {eg.nodes.first, eg.nodes.second}) {
                    const int v = b.index.at(nid);
                    if (A0.nbrs[size_t(v)].size() != 4 || sharpCount(b.level, A0, v) >= 2) kind = "extraordinary";
                }
            }
            double g1 = 0, g2 = 0;
            bool g2ok = true;
            for (double t : {0.25, 0.5, 0.75}) {
                std::array<std::pair<double, double>, 2> uv;
                for (int s = 0; s < 2; ++s) {
                    const auto [f, c] = fs[size_t(s)];
                    const bool forward = b.sides[f].nodes[size_t(c)] == eg.nodes.first;
                    uv[size_t(s)] = boundaryParam(c, forward ? t : 1.0 - t);
                }
                const Surface& sa = out.faces[fs[0].first].surface;
                const Surface& sb = out.faces[fs[1].first].surface;
                const Vec3 na = normalAt(sa, uv[0].first, uv[0].second), nb = normalAt(sb, uv[1].first, uv[1].second);
                g1 = std::max(g1, std::acos(std::clamp(na.dot(nb), -1.0, 1.0)) * 180.0 / PI);
                const double h = 1e-4;
                const Vec3 T = (evalCurve(eg.curve, std::min(1.0, t + h)) - evalCurve(eg.curve, std::max(0.0, t - h)));
                if (T.norm() < 1e-300) continue;
                const double ka = normalCurvature(sa, uv[0].first, uv[0].second, na.cross(T.normalized()));
                const double kb = normalCurvature(sb, uv[1].first, uv[1].second, nb.cross(T.normalized()));
                g2 = std::max(g2, std::abs(ka - kb));
                g2ok = g2ok && std::abs(ka - kb) <= FREEFORM_G2_REL * std::max(std::abs(ka), std::abs(kb)) + FREEFORM_G2_ABS;
            }
            auto& w = out.seams.worst[kind];
            w.g1 = std::max(w.g1, g1);
            w.g2 = std::max(w.g2, g2);
            w.g2ok = w.g2ok && g2ok;
            out.seams.kinds.push_back({eg.nodes, kind});
        }
        (void)A;
        return out;
    }
    return Error("FREEFORM_TOL_NOT_MET").with("deviation", -1.0);
}

Point3 surfacePoint(const Cage& cage, const std::set<Edge>& sharp, const std::string& key, double u, double v, int level) {
    const Base b = baseOf(cage, sharp);
    std::vector<Point3> P0;
    for (const auto& id : b.ids) P0.push_back(cage.nodes.at(id));
    const Chain chain = chainTo(b.level, level);
    const auto lim = limitAt(chain, level, P0);
    const auto grids = sideGrids(chain, level, lim);
    for (size_t f = 0; f < b.sides.size(); ++f)
        if (b.sides[f].key == key) return evalSurface(surfaceOf(grids[f], (1 << level) + 1), u, v);
    return Point3::Zero();
}

std::map<std::string, double, IdLess> surfaceWeights(const Cage& cage, const std::set<Edge>& sharp, const std::string& key,
                                                     double u, double v, int level) {
    const Base b = baseOf(cage, sharp);
    auto it = std::find_if(b.sides.begin(), b.sides.end(), [&](const Side& s) { return s.key == key; });
    std::map<std::string, double, IdLess> out;
    if (it == b.sides.end()) return out;
    std::set<std::string, IdLess> cand;
    for (const auto& s : b.sides)
        for (const auto& n : s.nodes)
            if (std::find(it->nodes.begin(), it->nodes.end(), n) != it->nodes.end()) {
                cand.insert(s.nodes.begin(), s.nodes.end());
                break;
            }
    const int D = int(cand.size());
    std::vector<Eigen::VectorXd> P0(b.ids.size(), Eigen::VectorXd::Zero(D));
    int d = 0;
    std::vector<std::string> order(cand.begin(), cand.end());
    for (const auto& n : order) P0[size_t(b.index.at(n))](d++) = 1.0;
    const Chain chain = chainTo(b.level, level);
    const auto lim = limitAt(chain, level, P0);
    const auto grids = sideGrids(chain, level, lim);
    const size_t f = size_t(it - b.sides.begin());
    const int m = (1 << level) + 1;
    const auto poles = interpolateGridUniform(grids[f], m);
    const Eigen::VectorXd w = evalTensor(poles, m, std::min(3, m - 1), uniformKnots(m, std::min(3, m - 1)), u, v);
    for (int i = 0; i < D; ++i) out[order[size_t(i)]] = w(i);
    return out;
}

PreviewMesh previewMesh(const Cage& cage, const std::set<Edge>& sharp, int level) {
    const Base b = baseOf(cage, sharp);
    std::vector<Point3> P0;
    for (const auto& id : b.ids) P0.push_back(cage.nodes.at(id));
    const Chain chain = chainTo(b.level, level);
    PreviewMesh m;
    m.vertices = limitAt(chain, level, P0);
    const auto& A = chain.adj[size_t(level)];
    m.normals.assign(m.vertices.size(), Vec3::Zero());
    for (const auto& q : A.quadV) {
        const Vec3 n = (m.vertices[size_t(q[2])] - m.vertices[size_t(q[0])]).cross(m.vertices[size_t(q[3])] - m.vertices[size_t(q[1])]);
        for (int v : q) m.normals[size_t(v)] += n;
        const int lo = int(std::min_element(q.begin(), q.end()) - q.begin());
        if (lo % 2 == 0) {
            m.triangles.push_back({q[0], q[1], q[2]});
            m.triangles.push_back({q[0], q[2], q[3]});
        } else {
            m.triangles.push_back({q[1], q[2], q[3]});
            m.triangles.push_back({q[1], q[3], q[0]});
        }
    }
    for (auto& n : m.normals)
        if (n.norm() > 1e-300) n.normalize();
    return m;
}

std::optional<SidePick> pickSide(const Conversion& conv, const Point3& p) {
    std::optional<SidePick> best;
    for (const auto& f : conv.faces) {
        double bu = 0, bv = 0, bd = std::numeric_limits<double>::infinity();
        for (int i = 0; i <= 8; ++i)
            for (int j = 0; j <= 8; ++j)
                if (const double d = (evalSurface(f.surface, i / 8.0, j / 8.0) - p).squaredNorm(); d < bd) bd = d, bu = i / 8.0, bv = j / 8.0;
        for (int it = 0; it < 20; ++it) {
            const auto d = evalSurfaceDerivs(f.surface, bu, bv);
            const Vec3 r = d[0] - p;
            Eigen::Matrix2d J;
            J << d[1].dot(d[1]) + r.dot(d[3]), d[1].dot(d[2]) + r.dot(d[4]), d[1].dot(d[2]) + r.dot(d[4]), d[2].dot(d[2]) + r.dot(d[5]);
            const Eigen::Vector2d g(r.dot(d[1]), r.dot(d[2]));
            if (std::abs(J.determinant()) < 1e-300) break;
            const Eigen::Vector2d s = J.inverse() * (-g);
            bu = std::clamp(bu + s(0), 0.0, 1.0);
            bv = std::clamp(bv + s(1), 0.0, 1.0);
            if (s.norm() < 1e-12) break;
        }
        const double dist = (evalSurface(f.surface, bu, bv) - p).norm();
        if (!best || dist < best->distance) best = SidePick{f.side.key, bu, bv, dist};
    }
    return best;
}

}
