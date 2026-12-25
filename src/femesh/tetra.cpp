// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "femesh/femesh_internal.h"
#include "femesh/predicates.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace construe::femesh::detail {

namespace {

struct Tet {
    std::array<int, 4> v{};
    std::array<int, 4> nb{-1, -1, -1, -1};
    std::array<int, 4> bf{-1, -1, -1, -1};
    bool alive = true;
    signed char side = 0;
};

uint64_t key3(int a, int b, int c) {
    int s[3] = {a, b, c};
    std::sort(s, s + 3);
    return (uint64_t(uint32_t(s[0])) << 42) | (uint64_t(uint32_t(s[1])) << 21) | uint64_t(uint32_t(s[2]));
}
uint64_t key2(int a, int b) {
    if (a > b) std::swap(a, b);
    return (uint64_t(uint32_t(a)) << 32) | uint32_t(b);
}

class Delaunay {
public:
    std::vector<Point3> P;
    std::vector<Tet> T;
    int last = 0;

    void init(const Point3& lo, const Point3& hi) {
        const Point3 c = (lo + hi) / 2;
        const double r = std::max((hi - lo).norm(), 1e-6) * 60;
        P = {c + Vec3(r, r, r), c + Vec3(r, -r, -r), c + Vec3(-r, r, -r), c + Vec3(-r, -r, r)};
        Tet t;
        t.v = {0, 1, 2, 3};
        if (orient3d(P[0], P[1], P[2], P[3]) < 0) std::swap(t.v[1], t.v[2]);
        T = {t};
        last = 0;
    }
    bool isSuper(int v) const { return v < 4; }

    int orientWith(int t, int i, const Point3& p) const {
        Point3 w[4] = {P[size_t(T[size_t(t)].v[0])], P[size_t(T[size_t(t)].v[1])], P[size_t(T[size_t(t)].v[2])], P[size_t(T[size_t(t)].v[3])]};
        w[i] = p;
        return orient3d(w[0], w[1], w[2], w[3]);
    }
    bool inSphere(int t, const Point3& p, bool orOn = false) const {
        const auto& v = T[size_t(t)].v;
        const int s = insphere(P[size_t(v[0])], P[size_t(v[1])], P[size_t(v[2])], P[size_t(v[3])], p);
        return orOn ? s >= 0 : s > 0;
    }

    int locate(const Point3& p, int start, bool constrained) const {
        int t = start;
        if (t < 0 || t >= int(T.size()) || !T[size_t(t)].alive) t = lastAlive();
        unsigned turn = 0;
        for (size_t steps = 0; steps < 4 * T.size() + 100; ++steps) {
            bool moved = false;
            for (int k = 0; k < 4; ++k) {
                const int i = int((k + turn) & 3);
                if (orientWith(t, i, p) < 0) {
                    const auto& tt = T[size_t(t)];
                    if (tt.nb[size_t(i)] < 0) return -1;
                    if (constrained && tt.bf[size_t(i)] >= 0) return -1;
                    t = tt.nb[size_t(i)];
                    moved = true;
                    break;
                }
            }
            ++turn;
            if (!moved) return t;
        }
        return -1;
    }
    int lastAlive() const {
        for (size_t i = T.size(); i-- > 0;)
            if (T[i].alive) return int(i);
        return 0;
    }

    bool insert(int pi, int start, bool constrained, std::vector<int>* created = nullptr) {
        const Point3 p = P[size_t(pi)];
        const int t0 = locate(p, start, constrained);
        if (t0 < 0) return fail(2);
        for (int v : T[size_t(t0)].v)
            if (P[size_t(v)] == p) return fail(1);
        ++stamp_;
        if (mark_.size() < T.size()) mark_.resize(T.size(), 0);
        std::vector<int> cav{t0};
        mark_[size_t(t0)] = stamp_;
        for (size_t q = 0; q < cav.size(); ++q) {
            const Tet& t = T[size_t(cav[q])];
            for (int i = 0; i < 4; ++i) {
                const int n = t.nb[size_t(i)];
                if (n < 0 || mark_[size_t(n)] == stamp_ || (constrained && t.bf[size_t(i)] >= 0)) continue;
                if (inSphere(n, p)) {
                    mark_[size_t(n)] = stamp_;
                    cav.push_back(n);
                }
            }
        }
        for (int round = 0; round < 64; ++round) {
            bool changed = false;
            for (size_t q = 0; q < cav.size() && !changed; ++q) {
                const int t = cav[q];
                for (int i = 0; i < 4 && !changed; ++i) {
                    const int n = T[size_t(t)].nb[size_t(i)];
                    if (n >= 0 && mark_[size_t(n)] == stamp_) continue;
                    if (orientWith(t, i, p) > 0) continue;
                    if (n >= 0 && !(constrained && T[size_t(t)].bf[size_t(i)] >= 0) && inSphere(n, p, true)) {
                        mark_[size_t(n)] = stamp_;
                        cav.push_back(n);
                    } else {
                        if (t == t0) return fail(3);
                        mark_[size_t(t)] = 0;
                        ++stamp_;
                        std::vector<int> keep{t0};
                        mark_[size_t(t0)] = stamp_;
                        std::unordered_set<int> allowed(cav.begin(), cav.end());
                        allowed.erase(t);
                        for (size_t k = 0; k < keep.size(); ++k)
                            for (int j = 0; j < 4; ++j) {
                                const int m = T[size_t(keep[k])].nb[size_t(j)];
                                if (m < 0 || mark_[size_t(m)] == stamp_ || !allowed.count(m)) continue;
                                if (constrained && T[size_t(keep[k])].bf[size_t(j)] >= 0) continue;
                                mark_[size_t(m)] = stamp_;
                                keep.push_back(m);
                            }
                        cav = std::move(keep);
                    }
                    changed = true;
                }
            }
            if (!changed) break;
            if (round == 63) return fail(4);
        }
        const signed char side = T[size_t(t0)].side;
        std::unordered_map<uint64_t, std::pair<int, int>> open;
        std::vector<int> made;
        for (int t : cav)
            for (int i = 0; i < 4; ++i) {
                const int n = T[size_t(t)].nb[size_t(i)];
                if (n >= 0 && mark_[size_t(n)] == stamp_) continue;
                Tet nt;
                nt.v = T[size_t(t)].v;
                nt.v[size_t(i)] = pi;
                nt.nb[size_t(i)] = n;
                nt.bf[size_t(i)] = T[size_t(t)].bf[size_t(i)];
                nt.side = side;
                const int id = alloc(nt);
                made.push_back(id);
                if (n >= 0)
                    for (int j = 0; j < 4; ++j)
                        if (T[size_t(n)].nb[size_t(j)] == t) T[size_t(n)].nb[size_t(j)] = id;
                for (int j = 0; j < 4; ++j) {
                    if (j == i) continue;
                    int a = -1, b = -1;
                    for (int k = 0; k < 4; ++k) {
                        if (k == i || k == j) continue;
                        (a < 0 ? a : b) = T[size_t(id)].v[size_t(k)];
                    }
                    const uint64_t key = key2(a, b);
                    auto it = open.find(key);
                    if (it == open.end()) {
                        open[key] = {id, j};
                    } else {
                        T[size_t(id)].nb[size_t(j)] = it->second.first;
                        T[size_t(it->second.first)].nb[size_t(it->second.second)] = id;
                        open.erase(it);
                    }
                }
            }
        for (int t : cav) {
            T[size_t(t)].alive = false;
            free_.push_back(t);
        }
        if (!made.empty()) last = made.back();
        if (created) created->insert(created->end(), made.begin(), made.end());
        return true;
    }

    int why = 0;

private:
    bool fail(int w) {
        why = w;
        return false;
    }
    int alloc(const Tet& t) {
        if (!free_.empty()) {
            const int id = free_.back();
            free_.pop_back();
            T[size_t(id)] = t;
            if (mark_.size() > size_t(id)) mark_[size_t(id)] = 0;
            return id;
        }
        T.push_back(t);
        mark_.push_back(0);
        return int(T.size()) - 1;
    }
    std::vector<int> free_;
    std::vector<unsigned> mark_;
    unsigned stamp_ = 0;
};

Point3 circumcenter(const Point3& a, const Point3& b, const Point3& c, const Point3& d, double* radius) {
    const Vec3 u = b - a, v = c - a, w = d - a;
    const double den = 2 * u.dot(v.cross(w));
    if (std::fabs(den) < 1e-300) {
        if (radius) *radius = 1e300;
        return (a + b + c + d) / 4;
    }
    const Vec3 r = (u.squaredNorm() * v.cross(w) + v.squaredNorm() * w.cross(u) + w.squaredNorm() * u.cross(v)) / den;
    if (radius) *radius = r.norm();
    return a + r;
}

double triangleDistance(const Point3& p, const Point3& a, const Point3& b, const Point3& c) {
    const Vec3 n = (b - a).cross(c - a);
    const double nn = n.squaredNorm();
    if (nn > 0) {
        const Vec3 ap = p - a;
        const double u = (c - a).cross(n).dot(ap) / nn, v = n.cross(b - a).dot(ap) / nn;
        if (u >= 0 && v >= 0 && u + v <= 1) return std::fabs(ap.dot(n)) / std::sqrt(nn);
    }
    auto seg = [&](const Point3& x, const Point3& y) {
        const Vec3 d = y - x;
        const double l2 = d.squaredNorm();
        const double t = l2 > 0 ? std::clamp((p - x).dot(d) / l2, 0.0, 1.0) : 0.0;
        return (x + d * t - p).norm();
    };
    return std::min({seg(a, b), seg(b, c), seg(c, a)});
}

std::vector<int> mortonOrder(const std::vector<Point3>& pts, const std::vector<int>& ids) {
    Point3 lo = Point3::Constant(1e300), hi = Point3::Constant(-1e300);
    for (int i : ids) lo = lo.cwiseMin(pts[size_t(i)]), hi = hi.cwiseMax(pts[size_t(i)]);
    const Vec3 ext = (hi - lo).cwiseMax(Vec3::Constant(1e-12));
    auto spread = [](uint64_t x) {
        x &= 0x1fffff;
        x = (x | x << 32) & 0x1f00000000ffffULL;
        x = (x | x << 16) & 0x1f0000ff0000ffULL;
        x = (x | x << 8) & 0x100f00f00f00f00fULL;
        x = (x | x << 4) & 0x10c30c30c30c30c3ULL;
        x = (x | x << 2) & 0x1249249249249249ULL;
        return x;
    };
    std::vector<std::pair<uint64_t, int>> code;
    for (int i : ids) {
        const Vec3 r = (pts[size_t(i)] - lo).cwiseQuotient(ext) * double((1 << 21) - 1);
        code.push_back({spread(uint64_t(r.x())) | spread(uint64_t(r.y())) << 1 | spread(uint64_t(r.z())) << 2, i});
    }
    std::sort(code.begin(), code.end());
    std::vector<int> out;
    for (const auto& c : code) out.push_back(c.second);
    return out;
}

std::vector<std::pair<uint64_t, std::vector<int>>> grouped(std::vector<std::pair<uint64_t, int>>& pairs) {
    std::sort(pairs.begin(), pairs.end());
    std::vector<std::pair<uint64_t, std::vector<int>>> out;
    for (size_t i = 0; i < pairs.size();) {
        size_t j = i;
        std::vector<int> items;
        while (j < pairs.size() && pairs[j].first == pairs[i].first) items.push_back(pairs[j++].second);
        out.push_back({pairs[i].first, std::move(items)});
        i = j;
    }
    return out;
}

double quality(const std::vector<Point3>& P, const std::array<int, 4>& v) {
    return radiusRatio(P[size_t(v[0])], P[size_t(v[1])], P[size_t(v[2])], P[size_t(v[3])]);
}

bool positive(const std::vector<Point3>& P, const std::array<int, 4>& v) {
    return orient3d(P[size_t(v[0])], P[size_t(v[1])], P[size_t(v[2])], P[size_t(v[3])]) > 0;
}

void improve(std::vector<Point3>& P, std::vector<std::array<int, 4>>& tets, std::vector<char>& fixed,
             const std::unordered_set<uint64_t>& surfaceEdges, const Cancel* cancel) {
    for (int pass = 0; pass < FEMESH_SMOOTH_PASSES; ++pass) {
        if (cancelled(cancel)) return;
        std::vector<std::vector<int>> star(P.size());
        for (size_t t = 0; t < tets.size(); ++t)
            for (int v : tets[t]) star[size_t(v)].push_back(int(t));
        for (size_t v = 0; v < P.size(); ++v) {
            if (fixed[v] || star[v].empty()) continue;
            double worst = 1e9;
            for (int t : star[v]) worst = std::min(worst, quality(P, tets[size_t(t)]));
            if (worst > 0.4) continue;
            Point3 avg = Point3::Zero();
            int n = 0;
            for (int t : star[v])
                for (int u : tets[size_t(t)])
                    if (u != int(v)) avg += P[size_t(u)], ++n;
            avg /= std::max(1, n);
            const Point3 old = P[v];
            Point3 best = old;
            double bestQ = worst;
            std::vector<Point3> cand;
            for (double a : {1.0, 0.5, 0.25}) cand.push_back(old + a * (avg - old));
            {
                int wt = star[v][0];
                for (int t : star[v])
                    if (quality(P, tets[size_t(t)]) < quality(P, tets[size_t(wt)])) wt = t;
                Point3 f[3];
                int k = 0;
                for (int u : tets[size_t(wt)])
                    if (u != int(v)) f[k++] = P[size_t(u)];
                Vec3 nrm = (f[1] - f[0]).cross(f[2] - f[0]);
                const double L = std::max({(f[1] - f[0]).norm(), (f[2] - f[1]).norm(), (f[0] - f[2]).norm()});
                if (nrm.norm() > 0) {
                    nrm.normalize();
                    if ((old - f[0]).dot(nrm) < 0) nrm = -nrm;
                    for (double a : {0.05, 0.1, 0.2, 0.3}) cand.push_back(old + nrm * (a * L));
                }
            }
            for (const Point3& c : cand) {
                P[v] = c;
                double q = 1e9;
                bool ok = true;
                for (int t : star[v]) {
                    if (!positive(P, tets[size_t(t)])) {
                        ok = false;
                        break;
                    }
                    q = std::min(q, quality(P, tets[size_t(t)]));
                }
                if (ok && q > bestQ) bestQ = q, best = P[v];
            }
            P[v] = best;
        }
        std::vector<std::pair<uint64_t, int>> facePairs;
        facePairs.reserve(tets.size() * 4);
        for (size_t t = 0; t < tets.size(); ++t)
            for (int i = 0; i < 4; ++i) {
                const auto& v = tets[t];
                facePairs.push_back({key3(v[size_t((i + 1) & 3)], v[size_t((i + 2) & 3)], v[size_t((i + 3) & 3)]), int(t)});
            }
        const auto faceTets = grouped(facePairs);
        std::vector<char> dead(tets.size(), 0);
        std::vector<std::array<int, 4>> added;
        for (const auto& [key, ts] : faceTets) {
            if (ts.size() != 2 || dead[size_t(ts[0])] || dead[size_t(ts[1])]) continue;
            const auto &A = tets[size_t(ts[0])], &B = tets[size_t(ts[1])];
            const double before = std::min(quality(P, A), quality(P, B));
            if (before > 0.3) continue;
            int d = -1, e = -1;
            std::array<int, 3> f{};
            {
                std::set<int> sb(B.begin(), B.end());
                int n = 0;
                for (int x : A) {
                    if (sb.count(x)) f[size_t(n++)] = x;
                    else d = x;
                }
                for (int x : B)
                    if (std::find(A.begin(), A.end(), x) == A.end()) e = x;
                if (n != 3 || d < 0 || e < 0) continue;
            }
            if (orient3d(P[size_t(f[0])], P[size_t(f[1])], P[size_t(f[2])], P[size_t(d)]) < 0) std::swap(f[1], f[2]);
            const std::array<std::array<int, 4>, 3> nt{{{f[0], f[1], d, e}, {f[1], f[2], d, e}, {f[2], f[0], d, e}}};
            double after = 1e9;
            bool ok = true;
            for (const auto& t : nt) {
                if (!positive(P, t)) {
                    ok = false;
                    break;
                }
                after = std::min(after, quality(P, t));
            }
            if (!ok || after <= before) continue;
            dead[size_t(ts[0])] = dead[size_t(ts[1])] = 1;
            for (const auto& t : nt) added.push_back(t);
        }
        std::vector<std::pair<uint64_t, int>> edgePairs;
        edgePairs.reserve(tets.size() * 6);
        for (size_t t = 0; t < tets.size(); ++t) {
            if (dead[t]) continue;
            const auto& v = tets[t];
            for (int i = 0; i < 4; ++i)
                for (int j = i + 1; j < 4; ++j) edgePairs.push_back({key2(v[size_t(i)], v[size_t(j)]), int(t)});
        }
        const auto edgeTets = grouped(edgePairs);
        for (const auto& [key, ts] : edgeTets) {
            if (ts.size() != 3) continue;
            bool skip = false;
            for (int t : ts) skip = skip || dead[size_t(t)];
            if (skip) continue;
            const int a = int(key >> 32), b = int(key & 0xffffffffu);
            if (surfaceEdges.count(key)) continue;
            double before = 1e9;
            std::set<int> ring;
            for (int t : ts) {
                before = std::min(before, quality(P, tets[size_t(t)]));
                for (int x : tets[size_t(t)])
                    if (x != a && x != b) ring.insert(x);
            }
            if (before > 0.3 || ring.size() != 3) continue;
            std::array<int, 3> r{};
            int n = 0;
            for (int x : ring) r[size_t(n++)] = x;
            std::array<int, 4> t1{r[0], r[1], r[2], a}, t2{r[0], r[2], r[1], b};
            if (!positive(P, t1)) std::swap(t1[1], t1[2]), std::swap(t2[1], t2[2]);
            if (!positive(P, t1) || !positive(P, t2)) continue;
            const double after = std::min(quality(P, t1), quality(P, t2));
            if (after <= before) continue;
            for (int t : ts) dead[size_t(t)] = 1;
            added.push_back(t1);
            added.push_back(t2);
        }
        std::vector<std::array<int, 4>> next;
        for (size_t t = 0; t < tets.size(); ++t)
            if (!dead[t]) next.push_back(tets[t]);
        for (const auto& t : added) next.push_back(t);
        tets = std::move(next);
        if (pass + 1 < FEMESH_SMOOTH_PASSES) {
            std::unordered_map<uint64_t, std::vector<int>> around;
            for (size_t t = 0; t < tets.size(); ++t) {
                const auto& v = tets[t];
                for (int i = 0; i < 4; ++i)
                    for (int j = i + 1; j < 4; ++j) around[key2(v[size_t(i)], v[size_t(j)])].push_back(int(t));
            }
            std::vector<char> touched(tets.size(), 0);
            std::vector<std::array<int, 4>> more;
            for (size_t t = 0; t < tets.size(); ++t) {
                if (touched[t] || quality(P, tets[t]) >= FEMESH_QUALITY_MIN) continue;
                const auto v = tets[t];
                uint64_t best = 0;
                double len = -1;
                for (int i = 0; i < 4; ++i)
                    for (int j = i + 1; j < 4; ++j) {
                        const int a = v[size_t(i)], b = v[size_t(j)];
                        if (!fixed[size_t(a)] || !fixed[size_t(b)] || surfaceEdges.count(key2(a, b))) continue;
                        const double l = (P[size_t(a)] - P[size_t(b)]).norm();
                        if (l > len) len = l, best = key2(a, b);
                    }
                if (len < 0) continue;
                const auto& ts = around[best];
                bool busy = false;
                for (int x : ts) busy = busy || touched[size_t(x)];
                if (busy) continue;
                const int a = int(best >> 32), b = int(best & 0xffffffffu);
                const int m = int(P.size());
                P.push_back((P[size_t(a)] + P[size_t(b)]) / 2);
                fixed.push_back(0);
                for (int x : ts) {
                    touched[size_t(x)] = 1;
                    auto t1 = tets[size_t(x)], t2 = tets[size_t(x)];
                    for (int& u : t1)
                        if (u == a) u = m;
                    for (int& u : t2)
                        if (u == b) u = m;
                    more.push_back(t1);
                    more.push_back(t2);
                }
            }
            if (!more.empty()) {
                std::vector<std::array<int, 4>> keep;
                for (size_t t = 0; t < tets.size(); ++t)
                    if (!touched[t]) keep.push_back(tets[t]);
                for (const auto& t : more) keep.push_back(t);
                tets = std::move(keep);
            }
        }
    }
}

}

double radiusRatio(const Point3& a, const Point3& b, const Point3& c, const Point3& d) {
    const double vol = std::fabs((b - a).dot((c - a).cross(d - a))) / 6;
    const double area = ((b - a).cross(c - a)).norm() / 2 + ((b - a).cross(d - a)).norm() / 2 + ((c - a).cross(d - a)).norm() / 2 +
                        ((c - b).cross(d - b)).norm() / 2;
    double R = 0;
    circumcenter(a, b, c, d, &R);
    if (!(area > 0) || !(R > 0) || R >= 1e299) return 0;
    const double rin = 3 * vol / area;
    return std::clamp(3 * rin / R, 0.0, 1.0);
}

double minDihedral(const Point3& a, const Point3& b, const Point3& c, const Point3& d) {
    const Point3 p[4] = {a, b, c, d};
    double best = PI;
    for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j) {
            int k = -1, l = -1;
            for (int m = 0; m < 4; ++m)
                if (m != i && m != j) (k < 0 ? k : l) = m;
            const Vec3 e = (p[j] - p[i]).normalized();
            Vec3 u = p[k] - p[i], v = p[l] - p[i];
            u -= e * e.dot(u), v -= e * e.dot(v);
            if (u.norm() <= 0 || v.norm() <= 0) return 0;
            best = std::min(best, std::acos(std::clamp(u.normalized().dot(v.normalized()), -1.0, 1.0)));
        }
    return best;
}

Result<LinearMesh> tetrahedralize(Surface& s, const std::vector<FaceGeometry>& faces, const SizeField& field, int maxElements,
                                  const Cancel* cancel) {
    Point3 lo = Point3::Constant(1e300), hi = Point3::Constant(-1e300);
    for (const auto& p : s.points) lo = lo.cwiseMin(p), hi = hi.cwiseMax(p);
    Delaunay D;
    D.init(lo, hi);
    auto addSurfacePoint = [&](int i) {
        while (int(D.P.size()) <= i + 4) D.P.push_back(s.points[D.P.size() - 4]);
        return D.insert(i + 4, D.last, false);
    };
    {
        std::vector<int> ids(s.points.size());
        for (size_t i = 0; i < ids.size(); ++i) ids[i] = int(i);
        for (size_t i = 0; i < s.points.size(); ++i) D.P.push_back(s.points[i]);
        int n = 0;
        for (int i : mortonOrder(s.points, ids)) {
            if ((++n & 1023) == 0 && cancelled(cancel)) return Error("FEA_CANCELLED");
            if (!D.insert(i + 4, D.last, false))
                return Error("FEA_MESH_FAILED").with("detail", std::string("surface point not inserted (") + std::to_string(D.why) + ")");
        }
    }
    auto edgeTris = [&]() {
        std::unordered_map<uint64_t, std::vector<int>> m;
        for (size_t t = 0; t < s.tris.size(); ++t)
            for (int e = 0; e < 3; ++e) m[key2(s.tris[t][size_t(e)], s.tris[t][size_t((e + 1) % 3)])].push_back(int(t));
        return m;
    };
    for (int round = 0;; ++round) {
        if (cancelled(cancel)) return Error("FEA_CANCELLED");
        std::unordered_set<uint64_t> present;
        present.reserve(D.T.size() * 2);
        for (const auto& t : D.T) {
            if (!t.alive) continue;
            for (int i = 0; i < 4; ++i)
                present.insert(key3(t.v[size_t((i + 1) & 3)] - 4, t.v[size_t((i + 2) & 3)] - 4, t.v[size_t((i + 3) & 3)] - 4));
        }
        std::vector<int> missing;
        for (size_t t = 0; t < s.tris.size(); ++t)
            if (!present.count(key3(s.tris[t][0], s.tris[t][1], s.tris[t][2]))) missing.push_back(int(t));
        if (missing.empty()) break;
        if (round >= 60) return Error("FEA_MESH_FAILED").with("face", double(s.face[size_t(missing.front())])).with("detail", std::string("boundary not recovered"));
        const auto et = edgeTris();
        std::vector<char> used(s.tris.size(), 0);
        auto normalOf = [&](const std::array<int, 3>& x) {
            return Vec3((s.points[size_t(x[1])] - s.points[size_t(x[0])]).cross(s.points[size_t(x[2])] - s.points[size_t(x[0])]));
        };
        for (int t : missing) {
            if (used[size_t(t)]) continue;
            const auto tr = s.tris[size_t(t)];
            for (int k = 0; k < 3; ++k) {
                const int a = tr[size_t(k)], b = tr[size_t((k + 1) % 3)], c = tr[size_t((k + 2) % 3)];
                const auto& ts = et.at(key2(a, b));
                if (ts.size() != 2) continue;
                const int u = ts[0] == t ? ts[1] : ts[0];
                if (used[size_t(u)] || s.face[size_t(u)] != s.face[size_t(t)]) continue;
                const auto& y = s.tris[size_t(u)];
                int d = -1;
                for (int j = 0; j < 3; ++j)
                    if (y[size_t(j)] != a && y[size_t(j)] != b) d = y[size_t(j)];
                if (d < 0 || d == c || !present.count(key3(c, a, d)) || !present.count(key3(d, b, c))) continue;
                if (et.count(key2(c, d))) continue;
                const std::array<int, 3> n1{c, a, d}, n2{d, b, c};
                const Vec3 before = normalOf(tr) + normalOf(y);
                if (normalOf(n1).dot(before) <= 0 || normalOf(n2).dot(before) <= 0) continue;
                auto smallest = [&](const std::array<int, 3>& x) {
                    const Point3 &p0 = s.points[size_t(x[0])], &p1 = s.points[size_t(x[1])], &p2 = s.points[size_t(x[2])];
                    auto ang = [](const Vec3& u, const Vec3& w) {
                        const double l = u.norm() * w.norm();
                        return l > 0 ? std::acos(std::clamp(u.dot(w) / l, -1.0, 1.0)) : 0.0;
                    };
                    return std::min({ang(p1 - p0, p2 - p0), ang(p0 - p1, p2 - p1), ang(p0 - p2, p1 - p2)});
                };
                if (std::min(smallest(n1), smallest(n2)) < FEMESH_FLIP_MIN_ANGLE) continue;
                s.tris[size_t(t)] = n1;
                s.tris[size_t(u)] = n2;
                used[size_t(t)] = used[size_t(u)] = 1;
                break;
            }
        }
        for (int t : missing) {
            if (used[size_t(t)]) continue;
            const auto tr = s.tris[size_t(t)];
            int e = 0;
            double best = -1;
            for (int k = 0; k < 3; ++k) {
                const double len = (s.points[size_t(tr[size_t((k + 1) % 3)])] - s.points[size_t(tr[size_t(k)])]).norm();
                if (len > best) best = len, e = k;
            }
            const int a = tr[size_t(e)], b = tr[size_t((e + 1) % 3)];
            const auto& ts = et.at(key2(a, b));
            if (ts.size() != 2 || used[size_t(ts[0])] || used[size_t(ts[1])]) continue;
            used[size_t(ts[0])] = used[size_t(ts[1])] = 1;
            const int m = int(s.points.size());
            s.points.push_back(surfacePoint(faces, s.face[size_t(ts[0])], s.face[size_t(ts[1])], s.points[size_t(a)], s.points[size_t(b)]));
            s.faces.push_back(s.face[size_t(ts[0])] == s.face[size_t(ts[1])] ? 1 : 2);
            for (int q : {ts[0], ts[1]}) {
                auto x = s.tris[size_t(q)];
                int k = 0;
                for (; k < 3; ++k)
                    if (key2(x[size_t(k)], x[size_t((k + 1) % 3)]) == key2(a, b)) break;
                const int p0 = x[size_t(k)], p1 = x[size_t((k + 1) % 3)], p2 = x[size_t((k + 2) % 3)];
                s.tris[size_t(q)] = {p0, m, p2};
                s.tris.push_back({m, p1, p2});
                s.face.push_back(s.face[size_t(q)]);
                used.push_back(1);
            }
            const bool inserted = addSurfacePoint(m);
            if (!inserted) return Error("FEA_MESH_FAILED").with("face", double(s.face[size_t(t)])).with("detail", std::string("boundary point (") + std::to_string(D.why) + ")");
        }
        flipToDelaunay(s);
    }
    {
        std::unordered_map<uint64_t, int> tri;
        tri.reserve(s.tris.size() * 2);
        for (size_t t = 0; t < s.tris.size(); ++t) tri[key3(s.tris[t][0], s.tris[t][1], s.tris[t][2])] = int(t);
        int seed = -1;
        for (size_t t = 0; t < D.T.size(); ++t) {
            auto& tt = D.T[t];
            if (!tt.alive) continue;
            tt.side = 0;
            for (int i = 0; i < 4; ++i) {
                const auto it = tri.find(key3(tt.v[size_t((i + 1) & 3)] - 4, tt.v[size_t((i + 2) & 3)] - 4, tt.v[size_t((i + 3) & 3)] - 4));
                tt.bf[size_t(i)] = it == tri.end() ? -1 : it->second;
            }
            if (seed < 0 && (D.isSuper(tt.v[0]) || D.isSuper(tt.v[1]) || D.isSuper(tt.v[2]) || D.isSuper(tt.v[3]))) seed = int(t);
        }
        if (seed < 0) return Error("FEA_MESH_FAILED").with("detail", std::string("no outer tetrahedron"));
        std::deque<int> q{seed};
        D.T[size_t(seed)].side = 2;
        while (!q.empty()) {
            const int t = q.front();
            q.pop_front();
            const auto& tt = D.T[size_t(t)];
            for (int i = 0; i < 4; ++i) {
                const int n = tt.nb[size_t(i)];
                if (n < 0) continue;
                const signed char want = tt.bf[size_t(i)] >= 0 ? static_cast<signed char>(3 - tt.side) : tt.side;
                auto& nn = D.T[size_t(n)];
                if (nn.side == 0) {
                    nn.side = want;
                    q.push_back(n);
                } else if (nn.side != want) {
                    return Error("FEA_MESH_FAILED").with("detail", std::string("inconsistent inside"));
                }
            }
        }
    }
    std::vector<char> onSurface(D.P.size(), 0);
    for (size_t i = 4; i < D.P.size(); ++i) onSurface[i] = 1;
    {
        std::deque<int> queue;
        for (size_t t = 0; t < D.T.size(); ++t)
            if (D.T[t].alive && D.T[t].side == 1) queue.push_back(int(t));
        size_t inserted = 0;
        const size_t cap = size_t(maxElements);
        while (!queue.empty()) {
            if ((inserted & 255) == 0 && cancelled(cancel)) return Error("FEA_CANCELLED");
            const int t = queue.front();
            queue.pop_front();
            if (t >= int(D.T.size()) || !D.T[size_t(t)].alive || D.T[size_t(t)].side != 1) continue;
            const auto v = D.T[size_t(t)].v;
            const Point3 &a = D.P[size_t(v[0])], &b = D.P[size_t(v[1])], &c = D.P[size_t(v[2])], &d = D.P[size_t(v[3])];
            double L = 0, l = 1e300;
            for (int i = 0; i < 4; ++i)
                for (int j = i + 1; j < 4; ++j) {
                    const double e = (D.P[size_t(v[size_t(i)])] - D.P[size_t(v[size_t(j)])]).norm();
                    L = std::max(L, e), l = std::min(l, e);
                }
            const Point3 g = (a + b + c + d) / 4;
            const double h = field.at(g);
            double R = 0;
            const Point3 cc = circumcenter(a, b, c, d, &R);
            const bool big = L > h;
            const bool skinny = R / l > FEMESH_RADIUS_EDGE && L > 0.25 * h;
            if (!big && !skinny) continue;
            auto tooClose = [&](const Point3& p, int near) {
                if (near < 0) return true;
                const double lim = 0.3 * std::min(h, field.at(p));
                std::vector<int> around{near};
                for (int layer = 0; layer < 2; ++layer)
                    for (size_t k = 0, n = around.size(); k < n; ++k)
                        for (int j = 0; j < 4; ++j) {
                            const int m = D.T[size_t(around[k])].nb[size_t(j)];
                            if (m >= 0 && std::find(around.begin(), around.end(), m) == around.end()) around.push_back(m);
                        }
                for (int x : D.T[size_t(near)].v)
                    if ((D.P[size_t(x)] - p).norm() < lim) return true;
                for (int t2 : around) {
                    const auto& tt = D.T[size_t(t2)];
                    for (int i = 0; i < 4; ++i) {
                        if (tt.bf[size_t(i)] < 0) continue;
                        const Point3& f0 = D.P[size_t(tt.v[size_t((i + 1) & 3)])];
                        const Point3& f1 = D.P[size_t(tt.v[size_t((i + 2) & 3)])];
                        const Point3& f2 = D.P[size_t(tt.v[size_t((i + 3) & 3)])];
                        if (triangleDistance(p, f0, f1, f2) < lim) return true;
                    }
                }
                return false;
            };
            Point3 p = cc;
            int at = cc.allFinite() ? D.locate(cc, t, true) : -1;
            if (at < 0 || D.T[size_t(at)].side != 1 || tooClose(cc, at)) {
                p = g;
                at = t;
                if (tooClose(g, t)) continue;
            }
            D.P.push_back(p);
            onSurface.push_back(0);
            std::vector<int> made;
            if (!D.insert(int(D.P.size()) - 1, at, true, &made)) {
                D.P.pop_back();
                onSurface.pop_back();
                continue;
            }
            ++inserted;
            for (int m : made) queue.push_back(m);
            if (inserted > cap) return Error("FEA_MAX_ELEMENTS").with("elements", double(inserted));
        }
    }
    LinearMesh out;
    std::vector<int> remap(D.P.size(), -1);
    std::vector<std::array<int, 4>> tets;
    for (const auto& t : D.T)
        if (t.alive && t.side == 1) tets.push_back(t.v);
    if (int(tets.size()) > maxElements) return Error("FEA_MAX_ELEMENTS").with("elements", double(tets.size()));
    std::vector<char> fixed;
    for (auto& t : tets)
        for (int& v : t) {
            if (remap[size_t(v)] < 0) {
                remap[size_t(v)] = int(out.points.size());
                out.points.push_back(D.P[size_t(v)]);
                fixed.push_back(onSurface[size_t(v)]);
            }
            v = remap[size_t(v)];
        }
    for (auto& tr : s.tris)
        for (int& v : tr) {
            v = remap[size_t(v) + 4];
            if (v < 0) return Error("FEA_MESH_FAILED").with("detail", std::string("surface point outside"));
        }
    s.points = out.points;
    auto surfaceEdges = [&]() {
        std::unordered_set<uint64_t> e;
        for (const auto& tr : s.tris)
            for (int k = 0; k < 3; ++k) e.insert(key2(tr[size_t(k)], tr[size_t((k + 1) % 3)]));
        return e;
    };
    for (int round = 0; round < 2; ++round) {
    improve(out.points, tets, fixed, surfaceEdges(), cancel);
    for (int pass = 0; pass < 8; ++pass) {
        std::unordered_map<uint64_t, int> tri;
        tri.reserve(s.tris.size() * 2);
        for (size_t t = 0; t < s.tris.size(); ++t) tri[key3(s.tris[t][0], s.tris[t][1], s.tris[t][2])] = int(t);
        std::vector<char> gone(tets.size(), 0), changed(s.tris.size(), 0);
        int cut = 0;
        for (size_t t = 0; t < tets.size(); ++t) {
            const auto& v = tets[t];
            const Point3 &a = out.points[size_t(v[0])], &b = out.points[size_t(v[1])], &c = out.points[size_t(v[2])], &d = out.points[size_t(v[3])];
            if (radiusRatio(a, b, c, d) >= FEMESH_QUALITY_MIN) continue;
            const std::array<std::array<int, 3>, 4> f{{{v[1], v[2], v[3]}, {v[0], v[3], v[2]}, {v[0], v[1], v[3]}, {v[0], v[2], v[1]}}};
            int on[4], n = 0;
            for (int i = 0; i < 4; ++i) {
                const auto it = tri.find(key3(f[size_t(i)][0], f[size_t(i)][1], f[size_t(i)][2]));
                on[i] = it == tri.end() ? -1 : it->second;
                n += on[i] >= 0;
            }
            if (n != 2) continue;
            int x = -1, y = -1, p0 = -1, p1 = -1;
            for (int i = 0; i < 4; ++i) (on[i] >= 0 ? (x < 0 ? x : y) : (p0 < 0 ? p0 : p1)) = on[i] >= 0 ? on[i] : i;
            if (s.face[size_t(x)] != s.face[size_t(y)] || changed[size_t(x)] || changed[size_t(y)]) continue;
            const auto& g0 = f[size_t(p0)];
            const auto& g1 = f[size_t(p1)];
            s.tris[size_t(x)] = {g0[0], g0[2], g0[1]};
            s.tris[size_t(y)] = {g1[0], g1[2], g1[1]};
            changed[size_t(x)] = changed[size_t(y)] = 1;
            gone[t] = 1;
            ++cut;
        }
        if (cut == 0) break;
        std::vector<std::array<int, 4>> keep;
        for (size_t t = 0; t < tets.size(); ++t)
            if (!gone[t]) keep.push_back(tets[t]);
        tets = std::move(keep);
    }
    }
    if (cancelled(cancel)) return Error("FEA_CANCELLED");
    s.points = out.points;
    std::unordered_set<uint64_t> surf;
    for (const auto& tr : s.tris) surf.insert(key3(tr[0], tr[1], tr[2]));
    std::unordered_map<uint64_t, std::vector<int>> byFace;
    for (size_t t = 0; t < tets.size(); ++t)
        for (int i = 0; i < 4; ++i) {
            const auto& v = tets[t];
            const uint64_t k = key3(v[size_t((i + 1) & 3)], v[size_t((i + 2) & 3)], v[size_t((i + 3) & 3)]);
            if (!surf.count(k)) byFace[k].push_back(int(t));
        }
    std::vector<int> region(tets.size(), -1);
    std::vector<std::vector<int>> nbs(tets.size());
    for (const auto& [k, ts] : byFace)
        if (ts.size() == 2) nbs[size_t(ts[0])].push_back(ts[1]), nbs[size_t(ts[1])].push_back(ts[0]);
    int nreg = 0;
    for (size_t t = 0; t < tets.size(); ++t) {
        if (region[t] >= 0) continue;
        std::vector<int> st{int(t)};
        region[t] = nreg;
        while (!st.empty()) {
            const int x = st.back();
            st.pop_back();
            for (int y : nbs[size_t(x)])
                if (region[size_t(y)] < 0) region[size_t(y)] = nreg, st.push_back(y);
        }
        ++nreg;
    }
    out.tets = std::move(tets);
    out.region = std::move(region);
    return out;
}

}
