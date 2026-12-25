// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/weld_geometry.h"

#include "regen_assembly/assembly_solve.h"
#include "pmi/weld.h"
#include "regen/names.h"
#include "base_geom/approx.h"
#include "base_geom/geom2.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/tessellation.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>

namespace construe::drawing {

double WeldPath::length() const {
    double l = 0;
    for (const auto& p : pieces) l += p.length;
    return l;
}

namespace {

std::atomic<long> weldPathCount{0};

std::string partOf(const regen::PartState& s, const std::string& bodyId) {
    std::string best;
    for (const auto& p : s.assemblyParts)
        if (bodyId.size() > p.path.size() && bodyId.compare(0, p.path.size(), p.path) == 0 && bodyId[p.path.size()] == '/' &&
            p.path.size() > best.size())
            best = p.path;
    return best.empty() ? bodyId : best;
}

struct Curve {
    WeldPiece::Kind kind = WeldPiece::Kind::Line;
    bool closed = false;
    Point3 p1 = Point3::Zero(), p2 = Point3::Zero();
    Point3 center = Point3::Zero();
    Vec3 axis = Vec3::UnitZ(), e1 = Vec3::UnitX(), e2 = Vec3::UnitY();
    double radius = 0, a0 = 0, sweep = 0;
    std::vector<Point3> pts;
    std::vector<double> cum;
    double len = 0;

    Point3 at(double u) const {
        switch (kind) {
            case WeldPiece::Kind::Line: return p1 + u * (p2 - p1);
            case WeldPiece::Kind::Arc: {
                const double a = a0 + u * sweep;
                return center + radius * (std::cos(a) * e1 + std::sin(a) * e2);
            }
            case WeldPiece::Kind::Polyline: {
                const double d = std::clamp(u, 0.0, 1.0) * len;
                const auto it = std::upper_bound(cum.begin(), cum.end(), d);
                const size_t i = it == cum.begin() ? 0 : std::min(size_t(it - cum.begin()) - 1, pts.size() - 2);
                const double l = cum[i + 1] - cum[i];
                return l > 0 ? Point3(pts[i] + (pts[i + 1] - pts[i]) * ((d - cum[i]) / l)) : pts[i];
            }
        }
        return p1;
    }

    WeldPiece piece(double lo, double hi) const {
        WeldPiece p;
        p.kind = kind;
        p.length = (hi - lo) * len;
        if (kind == WeldPiece::Kind::Line) {
            p.points = {at(lo), at(hi)};
        } else if (kind == WeldPiece::Kind::Arc) {
            p.center = center;
            p.axis = axis;
            p.radius = radius;
            p.sweep = (hi - lo) * sweep;
            const int n = std::max(1, int(std::ceil(std::abs(p.sweep) / (TWO_PI / WELD_CIRCLE_SEGMENTS) - 1e-9)));
            for (int i = 0; i <= n; ++i) p.points.push_back(at(lo + (hi - lo) * i / n));
            if (p.sweep < 0) {
                p.axis = -axis;
                p.sweep = -p.sweep;
            }
        } else {
            p.points.push_back(at(lo));
            for (size_t i = 1; i + 1 < pts.size(); ++i)
                if (cum[i] > lo * len && cum[i] < hi * len) p.points.push_back(pts[i]);
            p.points.push_back(at(hi));
        }
        return p;
    }
};

class Builder {
public:
    Builder(const kernel::Kernel& k, const regen::PartState& s) : k_(k), s_(s) {}

    const kernel::Shape& shape(int body) const { return s_.bodies.at(size_t(body)).shape; }

    const kernel::CanonicalTopology& topo(int body) {
        auto it = topo_.find(body);
        if (it == topo_.end()) it = topo_.emplace(body, kernel::canonicalTopology(k_, shape(body))).first;
        return it->second;
    }

    const BBox3& box(int body) {
        auto it = box_.find(body);
        if (it == box_.end()) it = box_.emplace(body, kernel::measure(k_).bbox(shape(body))).first;
        return it->second;
    }

    const BBox3& faceBox(int body, int face) {
        auto it = faceBox_.find({body, face});
        if (it != faceBox_.end()) return it->second;
        BBox3 b;
        b.setEmpty();
        for (const auto& fm : tess(body).faces)
            if (fm.face == face)
                for (size_t i = 0; i + 2 < fm.positions.size(); i += 3) b.extend(Point3(fm.positions[i], fm.positions[i + 1], fm.positions[i + 2]));
        if (b.isEmpty()) b = box(body);
        else b = BBox3(b.min() - Vec3::Constant(WELD_TESS_CHORD), b.max() + Vec3::Constant(WELD_TESS_CHORD));
        return faceBox_.emplace(std::make_pair(body, face), b).first->second;
    }
    const BBox3& faceBoxOf(int faceEntry) {
        const auto& fe = s_.names.faces.at(size_t(faceEntry));
        return faceBox(fe.body, fe.face);
    }

    const kernel::Tessellation& tess(int body) {
        auto tit = tess_.find(body);
        if (tit == tess_.end()) {
            auto t = kernel::tessellation(k_).tessellate(shape(body), {WELD_TESS_CHORD, WELD_TESS_ANGLE});
            tit = tess_.emplace(body, t ? std::move(*t) : kernel::Tessellation{}).first;
        }
        return tit->second;
    }

    int faceEntry(int body, int face) {
        if (faceIndex_.empty())
            for (size_t i = 0; i < s_.names.faces.size(); ++i) faceIndex_[{s_.names.faces[i].body, s_.names.faces[i].face}] = int(i);
        auto it = faceIndex_.find({body, face});
        return it == faceIndex_.end() ? -1 : it->second;
    }

    int edgeEntry(int body, int logical) {
        if (edgeIndex_.empty())
            for (size_t i = 0; i < s_.names.edges.size(); ++i) edgeIndex_[{s_.names.edges[i].body, s_.names.edges[i].logical}] = int(i);
        auto it = edgeIndex_.find({body, logical});
        return it == edgeIndex_.end() ? -1 : it->second;
    }

    std::optional<Curve> curve(int body, int logical) {
        const kernel::Shape& sh = shape(body);
        const auto ci = kernel::geometry(k_).edgeCurve(sh, logical);
        Curve c;
        if (ci.kind == kernel::CurveInfo::Kind::Line) {
            c.kind = WeldPiece::Kind::Line;
            c.p1 = ci.p1, c.p2 = ci.p2;
            c.len = (ci.p2 - ci.p1).norm();
            return c.len > 0 ? std::optional(c) : std::nullopt;
        }
        if (ci.kind == kernel::CurveInfo::Kind::Circle) {
            c.kind = WeldPiece::Kind::Arc;
            c.center = ci.center;
            c.axis = ci.axis.normalized();
            std::tie(c.e1, c.e2) = regen::orthoPair(c.axis);
            c.radius = ci.radius;
            auto angleOf = [&](const Point3& p) { return std::atan2((p - c.center).dot(c.e2), (p - c.center).dot(c.e1)); };
            if (ci.closed) {
                c.closed = true;
                c.sweep = TWO_PI;
            } else {
                const auto& ends = topo(body).logicalEdges.at(size_t(logical)).ends;
                const int ei = edgeEntry(body, logical);
                if (ends.size() != 2 || ei < 0) return std::nullopt;
                const Point3 A = kernel::measure(k_).vertexPoint(sh, ends[0]), B = kernel::measure(k_).vertexPoint(sh, ends[1]);
                c.a0 = angleOf(A);
                c.sweep = geom2::ccwSweep(c.a0, angleOf(B));
                if (c.sweep == 0) c.sweep = TWO_PI;
                if (geom2::ccwSweep(c.a0, angleOf(s_.names.edges[size_t(ei)].key)) > c.sweep) c.sweep -= TWO_PI;
            }
            c.len = std::abs(c.sweep) * c.radius;
            return c.len > 0 ? std::optional(c) : std::nullopt;
        }
        c.kind = WeldPiece::Kind::Polyline;
        std::vector<std::vector<Point3>> parts;
        for (const auto& em : tess(body).edges) {
            if (em.edge != logical) continue;
            for (const auto& f : em.polylines) {
                std::vector<Point3> pl;
                for (size_t i = 0; i + 2 < f.size(); i += 3) pl.emplace_back(f[i], f[i + 1], f[i + 2]);
                if (pl.size() >= 2) parts.push_back(std::move(pl));
            }
        }
        if (!parts.empty()) {
            c.pts = std::move(parts.front());
            std::vector<char> used(parts.size(), 0);
            used[0] = 1;
            for (bool grew = true; grew;) {
                grew = false;
                for (size_t i = 1; i < parts.size(); ++i) {
                    if (used[i]) continue;
                    auto& q = parts[i];
                    auto meet = [](const Point3& a, const Point3& b) { return (a - b).norm() <= WELD_CONTACT_TOL; };
                    if (meet(c.pts.back(), q.back()) || meet(c.pts.front(), q.front())) std::reverse(q.begin(), q.end());
                    if (meet(c.pts.back(), q.front())) c.pts.insert(c.pts.end(), q.begin() + 1, q.end());
                    else if (meet(c.pts.front(), q.back())) c.pts.insert(c.pts.begin(), q.begin(), q.end() - 1);
                    else continue;
                    used[i] = 1, grew = true;
                }
            }
        }
        if (c.pts.size() < 2) return std::nullopt;
        c.cum.push_back(0);
        for (size_t i = 1; i < c.pts.size(); ++i) c.cum.push_back(c.cum.back() + (c.pts[i] - c.pts[i - 1]).norm());
        c.len = c.cum.back();
        return c.len > 0 ? std::optional(c) : std::nullopt;
    }

    double dist(const Point3& p, int faceEntry) const {
        const auto& fe = s_.names.faces.at(size_t(faceEntry));
        return kernel::geometry(k_).distanceToFace(shape(fe.body), fe.face, p);
    }
    bool onFace(const Point3& p, int faceEntry, double tol = WELD_CONTACT_TOL) const { return dist(p, faceEntry) <= tol; }

    static double contactTolOf(const Curve& c) {
        return c.kind == WeldPiece::Kind::Polyline ? WELD_CONTACT_TOL + WELD_TESS_CHORD : WELD_CONTACT_TOL;
    }

    std::vector<WeldPiece> contact(const Curve& c, int b, double u0 = 0, double u1 = 1) const {
        const int n = std::max(WELD_CONTACT_MIN_SAMPLES, int(std::ceil((u1 - u0) * c.len / WELD_CONTACT_STEP)));
        auto uAt = [&](double k) { return u0 + (u1 - u0) * k / n; };
        const double contactTol = contactTolOf(c);
        std::vector<char> on(size_t(n) + 1);
        for (int i = 0; i <= n; ++i) on[size_t(i)] = onFace(c.at(uAt(i)), b, contactTol);
        std::vector<WeldPiece> out;
        if (std::all_of(on.begin(), on.end(), [](char x) { return x; })) {
            out.push_back(c.piece(u0, u1));
            return out;
        }
        auto refine = [&](double off, double in) {
            const double tol = std::min(contactTol, dist(c.at(in), b) + WELD_REFINE_TOL);
            for (int i = 0; i < WELD_CONTACT_REFINE; ++i) {
                const double m = (off + in) / 2;
                (dist(c.at(m), b) <= tol ? in : off) = m;
            }
            return in;
        };
        int start = 0;
        if (c.closed)
            while (on[size_t(start)]) ++start;
        const int count = c.closed ? n : n + 1;
        auto idx = [&](int j) { return (start + j) % (c.closed ? n : n + 1); };
        auto uOf = [&](int j) { return uAt(start + j); };
        for (int j = 0; j < count;) {
            if (!on[size_t(idx(j))]) {
                ++j;
                continue;
            }
            int e = j;
            while (e + 1 < count && on[size_t(idx(e + 1))]) ++e;
            const bool openEnd = c.closed && e + 1 == count;
            const double lo = j == 0 && !c.closed ? u0 : refine(uOf(j - 1), uOf(j));
            const double hi = !c.closed && e == count - 1 ? u1 : refine(openEnd ? uOf(count) : uOf(e + 1), uOf(e));
            if ((hi - lo) * c.len >= WELD_MIN_PIECE) out.push_back(c.piece(lo, hi));
            j = e + 1;
        }
        return out;
    }

    const kernel::Kernel& k_;
    const regen::PartState& s_;
    std::map<int, kernel::CanonicalTopology> topo_;
    std::map<int, kernel::Tessellation> tess_;
    std::map<std::pair<int, int>, int> edgeIndex_;
    std::map<std::pair<int, int>, int> faceIndex_;
    std::map<int, BBox3> box_;
    std::map<std::pair<int, int>, BBox3> faceBox_;
};

double distToPolyline(const Point3& p, const std::vector<Point3>& pl) {
    double best = 1e300;
    for (size_t i = 0; i + 1 < pl.size(); ++i) {
        const Vec3 d = pl[i + 1] - pl[i];
        const double l2 = d.squaredNorm();
        const double t = l2 > 0 ? std::clamp((p - pl[i]).dot(d) / l2, 0.0, 1.0) : 0.0;
        best = std::min(best, (p - (pl[i] + t * d)).norm());
    }
    if (pl.size() == 1) best = (p - pl[0]).norm();
    return best;
}

double distToPiece(const Point3& p, const WeldPiece& q) {
    if (q.kind == WeldPiece::Kind::Arc && q.radius > 0 && !q.points.empty()) {
        const Vec3 v = p - q.center;
        const double along = v.dot(q.axis);
        const Vec3 radial = v - along * q.axis;
        const Vec3 r0 = q.points.front() - q.center;
        if (radial.norm() > 0 && r0.norm() > 0) {
            const Vec3 x = r0.normalized(), y = q.axis.cross(x);
            double a = std::atan2(radial.dot(y), radial.dot(x));
            if (a < 0) a += TWO_PI;
            if (a <= q.sweep + 1e-9) return std::hypot(along, radial.norm() - q.radius);
        }
    }
    return distToPolyline(p, q.points);
}

std::optional<std::pair<double, double>> clipToBox(const Point3& a, const Point3& b, const BBox3& box, double margin) {
    if (box.isEmpty()) return std::nullopt;
    double t0 = 0, t1 = 1;
    for (int i = 0; i < 3; ++i) {
        const double lo = box.min()[i] - margin, hi = box.max()[i] + margin, d = b[i] - a[i];
        if (std::abs(d) < 1e-15) {
            if (a[i] < lo || a[i] > hi) return std::nullopt;
            continue;
        }
        double u0 = (lo - a[i]) / d, u1 = (hi - a[i]) / d;
        if (u0 > u1) std::swap(u0, u1);
        t0 = std::max(t0, u0), t1 = std::min(t1, u1);
        if (t0 > t1) return std::nullopt;
    }
    return std::make_pair(t0, t1);
}

bool boxesMeet(const BBox3& a, const BBox3& b, double margin) {
    if (a.isEmpty() || b.isEmpty()) return false;
    return ((a.min().array() - margin) <= b.max().array()).all() && ((b.min().array() - margin) <= a.max().array()).all();
}

Point3 midOf(const WeldPiece& p) {
    if (p.kind == WeldPiece::Kind::Arc) {
        const Vec3 r = p.points.front() - p.center;
        const Vec3 t = p.axis.cross(r);
        const double a = p.sweep / 2;
        return p.center + std::cos(a) * r + std::sin(a) * t;
    }
    double half = 0;
    for (size_t i = 0; i + 1 < p.points.size(); ++i) half += (p.points[i + 1] - p.points[i]).norm();
    half /= 2;
    for (size_t i = 0; i + 1 < p.points.size(); ++i) {
        const double l = (p.points[i + 1] - p.points[i]).norm();
        if (half <= l && l > 0) return p.points[i] + (p.points[i + 1] - p.points[i]) * (half / l);
        half -= l;
    }
    return p.points.front();
}

}

class WeldLines::Impl {
public:
    Impl(const kernel::Kernel& k, const regen::PartState& s) : k(k), s(s), b(k, s) {}
    const kernel::Kernel& k;
    const regen::PartState& s;
    Builder b;

    template <typename F>
    void edgePieces(int a, int bb, F&& onPiece) {
        const auto& fa = s.names.faces[size_t(a)];
        const BBox3& boxB = b.faceBoxOf(bb);
        const auto& t = b.topo(fa.body);
        for (size_t le = 0; le < t.logicalEdges.size(); ++le) {
            const auto& L = t.logicalEdges[le];
            if (L.faces.first != fa.face && L.faces.second != fa.face) continue;
            const auto c = b.curve(fa.body, int(le));
            if (!c) continue;
            double u0 = 0, u1 = 1;
            if (c->kind == WeldPiece::Kind::Line) {
                const auto r = clipToBox(c->p1, c->p2, boxB, 2 * WELD_CONTACT_TOL);
                if (!r) continue;
                u0 = r->first, u1 = r->second;
                if ((u1 - u0) * c->len < WELD_MIN_PIECE) continue;
            }
            const int other = L.faces.first == fa.face ? L.faces.second : L.faces.first;
            for (auto& p : b.contact(*c, bb, u0, u1)) {
                p.faceA2 = other >= 0 ? b.faceEntry(fa.body, other) : -1;
                onPiece(std::move(p));
            }
        }
    }

    WeldPath path(const Json& weld) {
        ++weldPathCount;
        WeldPath out;
        if (weldSingleSpots(weld)) {
            auto sp = weldSpots(s, weld, k);
            out.spots = std::move(sp.points);
            out.error = std::move(sp.error);
            return out;
        }
        if (weld.contains("faces")) {
            std::vector<std::pair<int, std::string>> faces;
            for (const auto& r : weld["faces"]) {
                const auto es = naming::resolvedIndices(r.get<std::string>(), naming::EntityKind::Face, s.names, true);
                if (es.empty()) {
                    out.error = Error("WELD_FACE_LOST").with("ref", r.get<std::string>());
                    return out;
                }
                for (int e : es) faces.emplace_back(e, partOf(s, s.bodies.at(size_t(s.names.faces[size_t(e)].body)).id));
            }
            for (size_t i = 0; i < faces.size(); ++i)
                for (size_t j = i + 1; j < faces.size(); ++j) {
                    if (faces[i].second == faces[j].second) continue;
                    if (!boxesMeet(b.faceBoxOf(faces[i].first), b.faceBoxOf(faces[j].first), 2 * WELD_CONTACT_TOL)) continue;
                    for (const auto& [a, bb] : {std::pair{faces[i].first, faces[j].first}, std::pair{faces[j].first, faces[i].first}})
                        edgePieces(a, bb, [&](WeldPiece&& p) {
                            const Point3 m = midOf(p);
                            for (auto& q : out.pieces)
                                if (distToPiece(m, q) <= WELD_CONTACT_TOL + (p.kind == WeldPiece::Kind::Polyline ||
                                                                                     q.kind == WeldPiece::Kind::Polyline
                                                                                 ? WELD_TESS_CHORD
                                                                                 : 0.0)) {
                                    if (q.faceA == bb && q.faceB == a && q.faceB2 < 0) q.faceB2 = p.faceA2;
                                    return;
                                }
                            p.faceA = a;
                            p.faceB = bb;
                            out.pieces.push_back(std::move(p));
                        });
                }
            if (out.pieces.empty()) out.error = Error("WELD_LINE_NOT_FOUND");
            return out;
        }
        for (const auto& r : weld.value("edges", Json::array())) {
            for (int ei : naming::resolvedIndices(r.get<std::string>(), naming::EntityKind::Edge, s.names, true)) {
                const auto& ee = s.names.edges[size_t(ei)];
                const auto c = b.curve(ee.body, ee.logical);
                if (!c) continue;
                WeldPiece p = c->piece(0, 1);
                const Point3 m = c->at(0.5);
                const std::string part = partOf(s, s.bodies.at(size_t(ee.body)).id);
                for (size_t fi = 0; fi < s.names.faces.size() && p.faceB < 0; ++fi) {
                    const auto& fe = s.names.faces[fi];
                    if (partOf(s, s.bodies.at(size_t(fe.body)).id) == part) continue;
                    const BBox3 box = b.box(fe.body);
                    const double tol = Builder::contactTolOf(*c);
                    const Vec3 lo = box.min() - Vec3::Constant(tol), hi = box.max() + Vec3::Constant(tol);
                    if (!((m.array() >= lo.array()).all() && (m.array() <= hi.array()).all())) continue;
                    if (kernel::geometry(k).distanceToFace(b.shape(fe.body), fe.face, m) <= tol) p.faceB = int(fi);
                }
                if (p.faceB >= 0) {
                    const auto& fb = s.names.faces[size_t(p.faceB)];
                    const Vec3 nB = kernel::geometry(k).faceNormalAt(b.shape(fb.body), fb.face, m).normalized();
                    double best = 2;
                    for (int f : {ee.f1, ee.f2}) {
                        if (f < 0 || size_t(f) >= s.names.faces.size()) continue;
                        const auto& fa = s.names.faces[size_t(f)];
                        const double c2 = std::abs(kernel::geometry(k).faceNormalAt(b.shape(fa.body), fa.face, m).normalized().dot(nB));
                        if (c2 < best) best = c2, p.faceA = f;
                    }
                }
                out.pieces.push_back(std::move(p));
            }
        }
        return out;
    }

    std::vector<int> contourFaces(int cap, const std::vector<int>& others) {
        ++weldPathCount;
        const auto& fc = s.names.faces.at(size_t(cap));
        const BBox3& capBox = b.faceBoxOf(cap);
        std::vector<size_t> near;
        for (size_t oi = 0; oi < others.size(); ++oi)
            if (boxesMeet(capBox, b.faceBoxOf(others[oi]), 2 * WELD_CONTACT_TOL)) near.push_back(oi);
        auto scoreAt = [&](int o, const Point3& m) {
            const auto& fo = s.names.faces.at(size_t(o));
            return kernel::geometry(k).faceNormalAt(b.shape(fc.body), fc.face, m).normalized().dot(
                kernel::geometry(k).faceNormalAt(b.shape(fo.body), fo.face, m).normalized());
        };
        std::vector<char> use(others.size(), 0);
        for (size_t oi : near)
            edgePieces(cap, others[oi], [&](WeldPiece&& p) {
                const Point3 m = midOf(p);
                size_t best = oi;
                double bestScore = scoreAt(others[oi], m);
                for (size_t oj : near) {
                    if (oj == oi || b.dist(m, others[oj]) > WELD_TESS_CHORD) continue;
                    if (const double sc = scoreAt(others[oj], m); sc < bestScore - 1e-9) best = oj, bestScore = sc;
                }
                use[best] = 1;
            });
        std::vector<int> out;
        for (size_t oi = 0; oi < others.size(); ++oi)
            if (use[oi]) out.push_back(others[oi]);
        return out;
    }
};

WeldLines::WeldLines(const kernel::Kernel& k, const regen::PartState& s) : impl_(new Impl(k, s)) {}
WeldLines::~WeldLines() { delete impl_; }
WeldPath WeldLines::path(const Json& weld) { return impl_->path(weld); }
std::vector<int> WeldLines::contourFaces(int cap, const std::vector<int>& others) { return impl_->contourFaces(cap, others); }

long contract::weldContactSearches() { return weldPathCount.load(); }

WeldPath contract::weldPath(const kernel::Kernel& k, const regen::PartState& s, const Json& weld) { return WeldLines(k, s).path(weld); }

namespace {

kernel::Loop3 triangle(Point3 q0, Point3 q1, Point3 q2, const Vec3& n) {
    if ((q1 - q0).cross(q2 - q0).dot(n) < 0) std::swap(q1, q2);
    kernel::Loop3 l;
    const Point3 q[3] = {q0, q1, q2};
    for (int i = 0; i < 3; ++i) {
        kernel::Segment3 s;
        s.id = "s" + std::to_string(i + 1);
        s.kind = kernel::Segment3::Kind::Line;
        s.p1 = q[i];
        s.p2 = q[(i + 1) % 3];
        l.segments.push_back(s);
    }
    return l;
}

kernel::Loop3 bead(Point3 L, Point3 R, const Point3& T, const Vec3& n, const Point3& center, double radius) {
    if ((R - L).cross(T - L).dot(n) < 0) std::swap(L, R);
    kernel::Loop3 l;
    kernel::Segment3 chord;
    chord.id = "s1";
    chord.kind = kernel::Segment3::Kind::Line;
    chord.p1 = L;
    chord.p2 = R;
    kernel::Segment3 arc;
    arc.id = "s2";
    arc.kind = kernel::Segment3::Kind::Arc;
    arc.center = center;
    arc.radius = radius;
    arc.start = R;
    arc.end = L;
    l.segments = {chord, arc};
    return l;
}

struct FaceSpot {
    Point3 p = Point3::Zero();
    int face = -1;
    std::optional<Error> error;
};

struct FaceFrame {
    Point3 o = Point3::Zero();
    Vec3 u = Vec3::UnitX(), v = Vec3::UnitY();
};
FaceFrame faceFrame(const regen::Motion3& m, const Vec3& n, const Point3& q) {
    const std::array<Vec3, 3> axes{m.applyDir(Vec3::UnitX()), m.applyDir(Vec3::UnitY()), m.applyDir(Vec3::UnitZ())};
    size_t drop = 0;
    for (size_t i = 1; i < 3; ++i)
        if (std::abs(axes[i].dot(n)) > std::abs(axes[drop].dot(n)) + 1e-12) drop = i;
    std::vector<Vec3> rest;
    for (size_t i = 0; i < 3; ++i)
        if (i != drop) rest.push_back(axes[i]);
    FaceFrame f;
    f.u = (rest[0] - rest[0].dot(n) * n).normalized();
    const Vec3 v = rest[1] - rest[1].dot(n) * n;
    f.v = (v - v.dot(f.u) * f.u).normalized();
    const Point3 o = m.apply(Point3::Zero());
    f.o = o - (o - q).dot(n) * n;
    return f;
}

struct FaceOn {
    int face = -1;
    const kernel::Shape* body = nullptr;
    int bodyFace = -1;
    FaceFrame frame;
    const regen::AssemblyPart* part = nullptr;
};
Result<FaceOn> faceOn(const kernel::Kernel& k, const regen::PartState& s, const std::string& ref) {
    const auto idx = naming::resolvedIndices(ref, naming::EntityKind::Face, s.names, false);
    if (idx.empty()) return Error("WELD_FACE_LOST").with("ref", ref);
    FaceOn out;
    out.face = idx.front();
    const auto& fe = s.names.faces.at(size_t(out.face));
    out.body = &s.bodies.at(size_t(fe.body)).shape;
    out.bodyFace = fe.face;
    const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(*out.body, fe.face);
    if (si.kind != kernel::SurfaceInfo::Kind::Plane) return Error("WELD_FACE_NOT_PLANAR").with("ref", ref);
    const std::string part = partOf(s, s.bodies.at(size_t(fe.body)).id);
    for (const auto& x : s.assemblyParts)
        if (x.path == part) out.part = &x;
    const Vec3 n = kernel::geometry(k).faceNormalAt(*out.body, fe.face, kernel::measure(k).faceCentroid(*out.body, fe.face)).normalized();
    out.frame = faceFrame(out.part ? out.part->world : regen::Motion3{}, n, si.point);
    return out;
}

FaceSpot faceSpot(const kernel::Kernel& k, const regen::PartState& s, const Json& item) {
    FaceSpot out;
    const std::string ref = item.is_object() && item.contains("face") && item["face"].is_string() ? item["face"].get<std::string>() : std::string();
    auto on = faceOn(k, s, ref);
    if (!on) {
        out.error = on.error();
        return out;
    }
    if (item.contains("sketchPoint")) {
        const Json& sp = item["sketchPoint"];
        const std::string sketch = sp.value("sketch", std::string()), entity = sp.value("entity", std::string());
        std::optional<Point3> local;
        if (on->part && on->part->local)
            if (const auto it = on->part->local->sketches.find(sketch); it != on->part->local->sketches.end() && !it->second.space) {
                const auto& pts = it->second.result.state.points;
                if (const auto pt = pts.find(entity); pt != pts.end()) local = it->second.frame.toWorld(pt->second);
            }
        if (!local) {
            out.error = Error("WELD_SKETCH_POINT_LOST").with("ref", ref).with("sketch", sketch).with("entity", entity);
            return out;
        }
        out.p = on->part->world.apply(*local);
    } else {
        const Json& at = item.contains("at") ? item["at"] : Json::array();
        const double u = at.size() == 2 && at[0].is_number() ? at[0].get<double>() : 0, v = at.size() == 2 && at[1].is_number() ? at[1].get<double>() : 0;
        out.p = on->frame.o + u * on->frame.u + v * on->frame.v;
    }
    if (kernel::geometry(k).distanceToFace(*on->body, on->bodyFace, out.p) > WELD_CONTACT_TOL) {
        out.error = Error("WELD_FACE_POINT_OFF").with("ref", ref);
        return out;
    }
    out.face = on->face;
    return out;
}

}

Result<std::array<double, 2>> contract::weldFaceCoords(const kernel::Kernel& k, const regen::PartState& s, const std::string& face, const Point3& p) {
    auto on = faceOn(k, s, face);
    if (!on) return on.error();
    const Vec3 d = p - on->frame.o;
    return std::array<double, 2>{d.dot(on->frame.u), d.dot(on->frame.v)};
}

bool contract::weldSingleSpots(const Json& weld) { return weld.contains("points") || weld.contains("facePoints"); }

WeldSpots weldSpots(const regen::PartState& s, const Json& weld, const kernel::Kernel& k) {
    WeldSpots out;
    if (weld.contains("points") && weld["points"].is_array())
        for (const auto& r : weld["points"]) {
            const std::string ref = r.is_string() ? r.get<std::string>() : std::string();
            const auto idx = naming::resolvedIndices(ref, naming::EntityKind::Vertex, s.names, false);
            if (idx.empty()) {
                out.points.clear();
                out.error = Error("WELD_VERTEX_LOST").with("ref", ref);
                return out;
            }
            const auto& ve = s.names.vertices.at(size_t(idx.front()));
            out.points.push_back(kernel::measure(k).vertexPoint(s.bodies.at(size_t(ve.body)).shape, ve.vertex));
        }
    if (weld.contains("facePoints") && weld["facePoints"].is_array())
        for (const auto& item : weld["facePoints"]) {
            FaceSpot f = faceSpot(k, s, item);
            if (f.error) {
                out.points.clear();
                out.error = std::move(f.error);
                return out;
            }
            out.points.push_back(f.p);
        }
    return out;
}

WeldBody contract::weldSpotBody(const kernel::Kernel& k, const std::vector<Point3>& points, double diameter) {
    WeldBody out;
    if (!(diameter > 0)) return out;
    const double r = diameter / 2;
    std::vector<kernel::Shape> solids;
    for (const Point3& c : points) {
        kernel::Profile pr;
        pr.plane.origin = c;
        pr.plane.normal = -Vec3::UnitY();
        pr.plane.x = Vec3::UnitX();
        pr.plane.y = Vec3::UnitZ();
        pr.outer = bead(c - r * Vec3::UnitZ(), c + r * Vec3::UnitZ(), c + r * Vec3::UnitX(), pr.plane.normal, c, r);
        kernel::RevolveExtent e;
        e.kind = kernel::RevolveExtent::Kind::Full;
        if (auto b = kernel::build(k).revolve(pr, kernel::Axis{c, Vec3::UnitZ()}, e)) solids.push_back(b->shape);
    }
    if (solids.empty()) return out;
    out.shape = solids.size() == 1 ? solids.front() : kernel::booleans(k).combine(solids).shape;
    out.volume = kernel::mass(k).volume(out.shape);
    return out;
}

std::vector<std::pair<double, double>> weldSections(double s0, double len, double length, double pitch, double from) {
    std::vector<std::pair<double, double>> out;
    if (!(length > 0) || !(pitch > 0) || length >= pitch) {
        out.emplace_back(0, len);
        return out;
    }
    for (double a = std::floor(s0 / pitch) * pitch; a < s0 + len - 1e-12; a += pitch) {
        if (a < from - 1e-9) continue;
        const double lo = std::max(a, s0), hi = std::min(a + length, s0 + len);
        if (hi - lo > 1e-9) out.emplace_back(lo - s0, hi - s0);
    }
    return out;
}

namespace {

struct PolylinePath {
    kernel::PathSegment segment;
    Vec3 tangent = Vec3::UnitX();
};

std::vector<std::vector<Point3>> polylineRuns(const std::vector<Point3>& points) {
    std::vector<Point3> q;
    for (const Point3& x : points)
        if (q.empty() || (x - q.back()).norm() > 1e-9) q.push_back(x);
    if (q.size() < 2) return {};
    std::vector<Point3> r{q.front()};
    for (size_t i = 1; i + 1 < q.size(); ++i)
        if ((q[i] - r.back()).norm() >= WELD_TESS_CHORD && (q.back() - q[i]).norm() >= WELD_TESS_CHORD) r.push_back(q[i]);
    r.push_back(q.back());
    if ((r.back() - r.front()).norm() > 1e-9) return {r};
    if (r.size() < 4) return {};
    const size_t m = r.size() / 2;
    return {std::vector<Point3>(r.begin(), r.begin() + long(m) + 1), std::vector<Point3>(r.begin() + long(m), r.end())};
}

std::optional<PolylinePath> polylinePath(const std::vector<Point3>& run) {
    if (run.size() < 2) return std::nullopt;
    PolylinePath out;
    out.segment.id = "p1";
    out.segment.a = run.front();
    out.segment.b = run.back();
    if (run.size() == 2) {
        out.tangent = Vec3(run.back() - run.front()).normalized();
        return out;
    }
    auto c = approx::interpolatePoints(run);
    if (!c || c->P.size() < 2) return std::nullopt;
    out.segment.degree = c->p;
    out.segment.knots = c->U;
    out.segment.poles = c->P;
    out.segment.t0 = c->t0();
    out.segment.t1 = c->t1();
    out.tangent = Vec3(c->P[1] - c->P[0]);
    if (out.tangent.norm() < 1e-12) return std::nullopt;
    out.tangent.normalize();
    return out;
}

std::optional<kernel::Shape> sweptBody(const kernel::Kernel& k, const kernel::Profile& pr, const PolylinePath& path) {
    auto r = kernel::build(k).pipeSweep(pr, {path.segment});
    if (!r || r->shape.null() || !kernel::healing(k).checkValidity(r->shape).valid) return std::nullopt;
    if (!(kernel::mass(k).volume(r->shape) > 0)) return std::nullopt;
    return r->shape;
}

}

WeldBody weldBody(const kernel::Kernel& k, const regen::PartState& s, const WeldPath& path, const std::string& joint,
                  std::optional<double> leg, std::optional<std::pair<double, double>> intermittent, double shift, int bevel, int sides) {
    WeldBody out;
    std::vector<kernel::Shape> solids;
    double along = 0;
    for (const auto& p : path.pieces) {
        const double before = along;
        along += p.length;
        if (p.faceA < 0 || p.faceB < 0 || p.points.size() < 2) continue;
        int ia = p.faceA, ib = p.faceB;
        {
            const auto& a0 = s.names.faces[size_t(ia)];
            const auto& b0 = s.names.faces[size_t(ib)];
            const Point3& P0 = p.points.front();
            const Vec3 nA0 = kernel::geometry(k).faceNormalAt(s.bodies.at(size_t(a0.body)).shape, a0.face, P0).normalized();
            const Vec3 nB0 = kernel::geometry(k).faceNormalAt(s.bodies.at(size_t(b0.body)).shape, b0.face, P0).normalized();
            if (nA0.cross(nB0).norm() < WELD_PARALLEL_SIN && nA0.dot(nB0) <= 0) {
                if (p.faceA2 >= 0) ia = p.faceA2;
                if (p.faceB2 >= 0) ib = p.faceB2;
            }
        }
        const auto& fa = s.names.faces[size_t(ia)];
        const auto& fb = s.names.faces[size_t(ib)];
        auto sectionAt = [&](const Point3& P, Vec3 t) -> std::vector<kernel::Profile> {
            if (t.norm() < 1e-12) return {};
            t.normalize();
            auto inPlane = [&](const Vec3& n) {
                const Vec3 m = n - n.dot(t) * t;
                return m.norm() < 1e-9 ? Vec3(Vec3::Zero()) : Vec3(m.normalized());
            };
            const Vec3 nA = inPlane(kernel::geometry(k).faceNormalAt(s.bodies.at(size_t(fa.body)).shape, fa.face, P).normalized());
            const Vec3 nB = inPlane(kernel::geometry(k).faceNormalAt(s.bodies.at(size_t(fb.body)).shape, fb.face, P).normalized());
            if (nA.isZero() || nB.isZero()) return {};
            kernel::Profile pr;
            pr.plane.origin = P;
            pr.plane.normal = t;
            std::tie(pr.plane.x, pr.plane.y) = regen::orthoPair(t);
            const bool parallel = nA.cross(nB).norm() < WELD_PARALLEL_SIN;
            if (joint == "butt" || parallel) {
                if (nA.dot(nB) <= 0) return {};
                const Vec3 n = (nA + nB).normalized();
                const Vec3 side = t.cross(n).normalized();
                const double b = WELD_BEAD_HALF_MM, g = WELD_BEAD_HEIGHT_MM;
                const double rho = (b * b + g * g) / (2 * g);
                pr.outer = bead(P - b * side, P + b * side, P + g * n, t, P + (g - rho) * n, rho);
                std::vector<kernel::Profile> out{pr};
                if (joint == "butt" && bevel > 0)
                    if (const double T = weldThickness(k, s, p.faceA, P); T > 0) {
                        const double D = T / std::max(1, sides);
                        const double w = bevel == 1 ? D * std::tan(WELD_BEVEL_ONE_DEG * PI / 180) : 2 * D * std::tan(WELD_BEVEL_TWO_DEG * PI / 180);
                        kernel::Profile gr = pr;
                        gr.outer = triangle(P - (w / 2) * side, P + (w / 2) * side, P - D * n, t);
                        out.push_back(std::move(gr));
                    }
                return out;
            } else {
                const double kk = leg.value_or(WELD_DISPLAY_LEG_MM);
                const Vec3 dB = (nA - nA.dot(nB) * nB - nA.dot(t) * t).normalized();
                const Vec3 dA = (nB - nB.dot(nA) * nA - nB.dot(t) * t).normalized();
                pr.outer = triangle(P, P + kk * dB, P + kk * dA, t);
            }
            return {pr};
        };
        const Point3 P = p.points.front();
        if (p.kind == WeldPiece::Kind::Polyline) {
            for (const auto& run : polylineRuns(p.points))
                if (const auto path = polylinePath(run))
                    for (const auto& pr : sectionAt(run.front(), path->tangent))
                        if (auto b = sweptBody(k, pr, *path)) solids.push_back(std::move(*b));
            continue;
        }
        const double offset = intermittent ? std::fmod(intermittent->second - std::fmod(shift, intermittent->second), intermittent->second) : 0;
        const auto sections = intermittent ? weldSections(before + offset, p.length, intermittent->first, intermittent->second, offset)
                                           : std::vector<std::pair<double, double>>{{0, p.length}};
        for (const auto& [a, b] : sections) {
            if (p.kind == WeldPiece::Kind::Line) {
                const Vec3 t = Vec3(p.points[1] - p.points[0]).normalized();
                for (const auto& pr : sectionAt(P + a * t, t)) {
                    kernel::Extent e;
                    e.kind = kernel::Extent::Kind::Blind;
                    e.depth = b - a;
                    if (auto r = kernel::build(k).extrude(pr, e, false)) solids.push_back(r->shape);
                }
            } else {
                const Vec3 ax = p.axis.normalized();
                const bool full = p.sweep >= TWO_PI - 1e-9 && sections.size() == 1;
                const double a0 = p.radius > 0 ? a / p.radius : 0, a1 = p.radius > 0 ? b / p.radius : 0;
                const Point3 X = p.center + Eigen::AngleAxisd(a0, ax) * (P - p.center);
                for (const auto& pr : sectionAt(X, Vec3(ax.cross(X - p.center)))) {
                    kernel::RevolveExtent e;
                    if (full) e.kind = kernel::RevolveExtent::Kind::Full;
                    else e.kind = kernel::RevolveExtent::Kind::Angle, e.value = std::min(a1 - a0, p.sweep);
                    if (auto r = kernel::build(k).revolve(pr, kernel::Axis{p.center, ax}, e)) solids.push_back(r->shape);
                }
            }
        }
    }
    if (solids.empty()) return out;
    out.shape = solids.size() == 1 ? solids.front() : kernel::booleans(k).combine(solids).shape;
    out.volume = kernel::mass(k).volume(out.shape);
    return out;
}

namespace {

std::optional<WeldPiece> cylinderSecondSide(const kernel::Kernel& k, const regen::PartState& s, const WeldPiece& p,
                                            const kernel::SurfaceInfo& sa) {
    const auto& fa = s.names.faces[size_t(p.faceA)];
    const auto& fb = s.names.faces[size_t(p.faceB)];
    const kernel::Shape& body = s.bodies.at(size_t(fa.body)).shape;
    const Vec3 a = sa.dir.normalized();
    const Point3 A = sa.point;
    auto radial = [&](const Point3& x) { return Vec3((x - A) - (x - A).dot(a) * a); };
    const Point3 P = p.points.front();
    const Vec3 nA = kernel::geometry(k).faceNormalAt(body, fa.face, P).normalized();
    const double r1 = sa.radius;
    int opposite = -1;
    double r2 = 0;
    for (size_t i = 0; i < s.names.faces.size(); ++i) {
        const auto& f = s.names.faces[i];
        if (f.body != fa.body || int(i) == p.faceA) continue;
        const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(body, f.face);
        if (si.kind != kernel::SurfaceInfo::Kind::Cylinder || std::abs(si.radius - r1) <= WELD_CONTACT_TOL) continue;
        if (std::abs(std::abs(si.dir.normalized().dot(a)) - 1) > 1e-9 || radial(si.point).norm() > WELD_CONTACT_TOL) continue;
        const Point3 Q = A + (P - A).dot(a) * a + radial(P) * (si.radius / r1);
        if (kernel::geometry(k).faceNormalAt(body, f.face, Q).normalized().dot(nA) > -1 + 1e-6) continue;
        if (opposite < 0 || std::abs(si.radius - r1) < std::abs(r2 - r1)) opposite = int(i), r2 = si.radius;
    }
    if (opposite < 0 || r1 <= 0) return std::nullopt;
    const double f = r2 / r1;
    auto map = [&](const Point3& x) { return Point3(A + (x - A).dot(a) * a + radial(x) * f); };
    WeldPiece q = p;
    for (auto& x : q.points) x = map(x);
    if (p.kind == WeldPiece::Kind::Arc) {
        if (std::abs(std::abs(p.axis.normalized().dot(a)) - 1) > 1e-9 || radial(p.center).norm() > WELD_CONTACT_TOL) return std::nullopt;
        q.radius = p.radius * f;
    }
    q.length = p.length * (p.kind == WeldPiece::Kind::Arc ? f : 1);
    q.faceA = opposite;
    const Point3 mid = q.points.size() == 2 ? Point3((q.points[0] + q.points[1]) / 2) : q.points[q.points.size() / 2];
    const auto& fo = s.names.faces[size_t(opposite)];
    if (kernel::geometry(k).distanceToFace(body, fo.face, mid) > WELD_CONTACT_TOL ||
        kernel::geometry(k).distanceToFace(s.bodies.at(size_t(fb.body)).shape, fb.face, mid) > WELD_CONTACT_TOL)
        return std::nullopt;
    return q;
}

}

WeldPath weldSecondSide(const kernel::Kernel& k, const regen::PartState& s, const WeldPath& path) {
    WeldPath out;
    for (const auto& p : path.pieces) {
        if (p.faceA < 0 || p.faceB < 0 || p.points.size() < 2) continue;
        const auto& fa = s.names.faces[size_t(p.faceA)];
        const auto& fb = s.names.faces[size_t(p.faceB)];
        const kernel::Shape& body = s.bodies.at(size_t(fa.body)).shape;
        const kernel::SurfaceInfo sa = kernel::geometry(k).faceSurface(body, fa.face);
        if (sa.kind == kernel::SurfaceInfo::Kind::Cylinder) {
            if (auto q = cylinderSecondSide(k, s, p, sa)) out.pieces.push_back(std::move(*q));
            continue;
        }
        if (sa.kind != kernel::SurfaceInfo::Kind::Plane) continue;
        const Point3 P = p.points.front();
        const Vec3 nA = kernel::geometry(k).faceNormalAt(body, fa.face, P).normalized();
        int opposite = -1;
        double d = 0;
        for (size_t i = 0; i < s.names.faces.size(); ++i) {
            const auto& f = s.names.faces[i];
            if (f.body != fa.body || int(i) == p.faceA || kernel::geometry(k).faceSurface(body, f.face).kind != kernel::SurfaceInfo::Kind::Plane) continue;
            const Vec3 n = kernel::geometry(k).faceNormalAt(body, f.face, f.key).normalized();
            const double di = (P - f.key).dot(nA);
            if (n.dot(nA) > -1 + 1e-9 || di <= WELD_CONTACT_TOL) continue;
            if (opposite < 0 || di < d) opposite = int(i), d = di;
        }
        if (opposite < 0) continue;
        const Point3 M = P - nA * (d / 2);
        auto mirror = [&](const Point3& x) { return Point3(x - 2 * (x - M).dot(nA) * nA); };
        WeldPiece q = p;
        for (auto& x : q.points) x = mirror(x);
        q.center = mirror(p.center);
        q.axis = -(p.axis - 2 * p.axis.dot(nA) * nA);
        q.faceA = opposite;
        const Point3 mid = q.points.size() == 2 ? Point3((q.points[0] + q.points[1]) / 2) : q.points[q.points.size() / 2];
        const auto& fo = s.names.faces[size_t(opposite)];
        if (kernel::geometry(k).distanceToFace(body, fo.face, mid) > WELD_CONTACT_TOL) continue;
        if (kernel::geometry(k).distanceToFace(s.bodies.at(size_t(fb.body)).shape, fb.face, mid) > WELD_CONTACT_TOL) {
            const kernel::Shape& bodyB = s.bodies.at(size_t(fb.body)).shape;
            if (kernel::geometry(k).faceSurface(bodyB, fb.face).kind != kernel::SurfaceInfo::Kind::Plane) continue;
            const Vec3 nB = kernel::geometry(k).faceNormalAt(bodyB, fb.face, P).normalized();
            if (nB.cross(nA).norm() > 1e-9) continue;
            int oppB = -1;
            double dB = 0;
            for (size_t i = 0; i < s.names.faces.size(); ++i) {
                const auto& f = s.names.faces[i];
                if (f.body != fb.body || int(i) == p.faceB || kernel::geometry(k).faceSurface(bodyB, f.face).kind != kernel::SurfaceInfo::Kind::Plane) continue;
                const Vec3 n = kernel::geometry(k).faceNormalAt(bodyB, f.face, f.key).normalized();
                const double di = (P - f.key).dot(nB);
                if (n.dot(nB) > -1 + 1e-9 || di <= WELD_CONTACT_TOL) continue;
                if (oppB < 0 || di < dB) oppB = int(i), dB = di;
            }
            if (oppB < 0 || kernel::geometry(k).distanceToFace(bodyB, s.names.faces[size_t(oppB)].face, mid) > WELD_CONTACT_TOL) continue;
            q.faceB = oppB;
        }
        out.pieces.push_back(std::move(q));
    }
    return out;
}

WeldBody contract::weldBodyAll(const kernel::Kernel& k, const regen::PartState& s, const WeldPath& path, const std::string& joint, int sides,
                     std::optional<double> leg, std::optional<double> reverseLeg,
                     std::optional<std::pair<double, double>> intermittent, bool staggered, int bevel) {
    WeldBody first = weldBody(k, s, path, joint, leg, intermittent, 0, bevel, sides);
    if (sides != 2) return first;
    const WeldBody second = weldBody(k, s, weldSecondSide(k, s, path), joint, reverseLeg ? reverseLeg : leg, intermittent,
                                     staggered && intermittent ? intermittent->second / 2 : 0, bevel, sides);
    if (second.volume <= 0) return first;
    if (first.volume <= 0) return second;
    WeldBody out;
    out.shape = kernel::booleans(k).combine({first.shape, second.shape}).shape;
    out.volume = kernel::mass(k).volume(out.shape);
    return out;
}

double weldThickness(const kernel::Kernel& k, const regen::PartState& s, int face, const Point3& P) {
    if (face < 0 || size_t(face) >= s.names.faces.size()) return 0;
    const auto& fa = s.names.faces[size_t(face)];
    const kernel::Shape& body = s.bodies.at(size_t(fa.body)).shape;
    if (kernel::geometry(k).faceSurface(body, fa.face).kind != kernel::SurfaceInfo::Kind::Plane) return 0;
    const Vec3 nA = kernel::geometry(k).faceNormalAt(body, fa.face, P).normalized();
    double best = 0;
    for (size_t i = 0; i < s.names.faces.size(); ++i) {
        const auto& f = s.names.faces[i];
        if (f.body != fa.body || int(i) == face || kernel::geometry(k).faceSurface(body, f.face).kind != kernel::SurfaceInfo::Kind::Plane) continue;
        const Vec3 n = kernel::geometry(k).faceNormalAt(body, f.face, f.key).normalized();
        const double di = (P - f.key).dot(nA);
        if (n.dot(nA) > -1 + 1e-9 || di <= WELD_CONTACT_TOL) continue;
        if (best <= 0 || di < best) best = di;
    }
    return best;
}

Point3 weldPieceAt(const WeldPiece& p, double x) {
    if (p.points.empty()) return Point3::Zero();
    if (p.kind == WeldPiece::Kind::Arc && p.radius > 0) {
        const Vec3 ax = p.axis.normalized();
        return p.center + Eigen::AngleAxisd(x / p.radius, ax) * (p.points.front() - p.center);
    }
    double left = std::max(0.0, x);
    for (size_t i = 0; i + 1 < p.points.size(); ++i) {
        const double l = (p.points[i + 1] - p.points[i]).norm();
        if (left <= l || i + 2 == p.points.size()) return l > 0 ? Point3(p.points[i] + (p.points[i + 1] - p.points[i]) * std::min(1.0, left / l)) : p.points[i];
        left -= l;
    }
    return p.points.front();
}

std::vector<Point3> contract::weldLineSpots(const WeldPath& path, double pitch, bool staggered) {
    std::vector<Point3> out;
    if (!(pitch > 0)) return out;
    for (size_t r = 0; r < path.pieces.size(); ++r) {
        const auto& p = path.pieces[r];
        const double L = p.length;
        const int n = int(std::floor(L / pitch + 1e-9));
        double a = (L - n * pitch) / 2;
        int count = n + 1;
        if (staggered && r % 2 == 1) a += pitch / 2, count = n;
        for (int i = 0; i < count; ++i) out.push_back(weldPieceAt(p, a + i * pitch));
    }
    return out;
}

WeldBody contract::weldSeamBody(const kernel::Kernel& k, const WeldPath& path, double diameter) {
    WeldBody out;
    if (!(diameter > 0)) return out;
    const double r = diameter / 2;
    std::vector<kernel::Shape> solids;
    auto circleAt = [&](const Point3& P, Vec3 t) {
        t.normalize();
        kernel::Profile pr;
        pr.plane.origin = P;
        pr.plane.normal = t;
        std::tie(pr.plane.x, pr.plane.y) = regen::orthoPair(t);
        kernel::Segment3 c;
        c.id = "s1";
        c.kind = kernel::Segment3::Kind::Circle;
        c.center = P;
        c.radius = r;
        pr.outer.segments = {c};
        return pr;
    };
    for (const auto& p : path.pieces) {
        if (p.points.size() < 2) continue;
        const Point3 P = p.points.front();
        Result<kernel::OpResult> res = Error("KERNEL_OPERATION_FAILED");
        if (p.kind == WeldPiece::Kind::Line) {
            kernel::Extent e;
            e.kind = kernel::Extent::Kind::Blind;
            e.depth = p.length;
            res = kernel::build(k).extrude(circleAt(P, Vec3(p.points[1] - p.points[0])), e, false);
        } else if (p.kind == WeldPiece::Kind::Arc) {
            const Vec3 ax = p.axis.normalized();
            kernel::RevolveExtent e;
            if (p.sweep >= TWO_PI - 1e-9) e.kind = kernel::RevolveExtent::Kind::Full;
            else e.kind = kernel::RevolveExtent::Kind::Angle, e.value = p.sweep;
            res = kernel::build(k).revolve(circleAt(P, Vec3(ax.cross(P - p.center))), kernel::Axis{p.center, ax}, e);
        } else {
            for (const auto& run : polylineRuns(p.points))
                if (const auto path = polylinePath(run))
                    if (auto b = sweptBody(k, circleAt(run.front(), path->tangent), *path)) solids.push_back(std::move(*b));
            continue;
        }
        if (res) solids.push_back(res->shape);
    }
    if (solids.empty()) return out;
    out.shape = solids.size() == 1 ? solids.front() : kernel::booleans(k).combine(solids).shape;
    out.volume = kernel::mass(k).volume(out.shape);
    return out;
}

bool contract::weldIsSpot(const Json& weld) {
    if (weldSingleSpots(weld)) return true;
    const Json* t = pmi::weldTypeInfo(weld.value("standard", std::string()), weld.value("type", std::string()));
    return t && pmi::weldSpotType(*t);
}

std::vector<Point3> weldSpotCenters(const kernel::Kernel& k, const regen::PartState& s, const Json& weld, std::optional<double> pitch) {
    const WeldPath path = weldPath(k, s, weld);
    if (path.error) return {};
    if (weldSingleSpots(weld)) return path.spots;
    if (!pitch) return {};
    const bool staggered = weld.contains("spacing") && weld["spacing"].value("pattern", std::string()) == "staggered";
    return weldLineSpots(path, *pitch, staggered);
}

std::optional<Error> contract::weldSizeWarning(const kernel::Kernel& k, const regen::PartState& s, const Json& weld, const WeldPath& path,
                                     std::optional<double> diameter, std::optional<double> pitch) {
    if (weld.value("standard", std::string()) != "gost15878" || path.error) return std::nullopt;
    double thick = 0;
    auto take = [&](double T) {
        if (T > 0 && (thick <= 0 || T < thick)) thick = T;
    };
    if (weld.contains("points") && weld["points"].is_array()) {
        for (const auto& r : weld["points"]) {
            const auto idx = naming::resolvedIndices(r.is_string() ? r.get<std::string>() : std::string(), naming::EntityKind::Vertex, s.names, false);
            if (idx.empty()) continue;
            const auto& ve = s.names.vertices.at(size_t(idx.front()));
            const kernel::Shape& body = s.bodies.at(size_t(ve.body)).shape;
            const Point3 P = kernel::measure(k).vertexPoint(body, ve.vertex);
            for (size_t i = 0; i < s.names.faces.size(); ++i) {
                const auto& f = s.names.faces[i];
                if (f.body != ve.body || kernel::geometry(k).distanceToFace(body, f.face, P) > WELD_CONTACT_TOL) continue;
                take(weldThickness(k, s, int(i), P));
            }
        }
    }
    if (weld.contains("facePoints") && weld["facePoints"].is_array()) {
        for (const auto& item : weld["facePoints"]) {
            const FaceSpot f = faceSpot(k, s, item);
            if (!f.error) take(weldThickness(k, s, f.face, f.p));
        }
    }
    if (!weldSingleSpots(weld)) {
        for (const auto& p : path.pieces) {
            if (p.points.empty()) continue;
            take(weldThickness(k, s, p.faceA, p.points.front()));
            take(weldThickness(k, s, p.faceB, p.points.front()));
        }
    }
    if (thick <= 0) return std::nullopt;
    const std::string type = weld.value("type", std::string()), group = weld.value("group", std::string("А"));
    const auto row = pmi::weldSpotMinimum(type, group, thick);
    if (!row) return std::nullopt;
    auto warn = [&](const char* name, double min, double actual) {
        return Error("WELD_SPOT_SIZE").with("name", std::string(name)).with("detail", std::string(name)).with("min", min).with("actual", actual).with("thickness", thick)
            .with("group", group);
    };
    if (diameter && *diameter < row->d - WELD_SIZE_TOL) return warn("diameter", row->d, *diameter);
    if (weld.contains("spacing") && row->pitch && pitch && *pitch < *row->pitch - WELD_SIZE_TOL) return warn("pitch", *row->pitch, *pitch);
    return std::nullopt;
}

}
