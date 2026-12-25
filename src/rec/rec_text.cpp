// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "rec/rec_internal.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <numeric>
#include <set>

namespace construe::rec::detail {

namespace {

using SK = kernel::SurfaceInfo::Kind;
using CK = kernel::CurveInfo::Kind;

struct Ring {
    std::vector<int> faces;
    double zlo = 0, zhi = 0;
    double extent = 0;
    double perimeter = 0;
};

bool near(double a, double b) { return std::abs(a - b) <= REC_LIN_TOL * 10; }

std::optional<kernel::Shape> refillLettering(const kernel::Kernel& k, const kernel::Shape& body, const Topo& t, const std::vector<const Ring*>& g,
                                             const std::function<bool(int)>& vertical, const Vec3& d, double zlo, double zhi, size_t removed,
                                             size_t merging, bool raisedFirst) {
    const Plane P = planeFrom(zlo * d, d);
    std::vector<kernel::Shape> prisms;
    for (const auto* r : g) {
        std::vector<kernel::Curve2> curves;
        std::set<int> done;
        for (int f : r->faces)
            for (int le : t.faceLE[size_t(f)]) {
                if (vertical(le) || !near(t.edgePoint(le).dot(d), zlo) || !done.insert(le).second) continue;
                auto c = kernel::projection(k).projectEdge(body, le, P);
                if (!c) return std::nullopt;
                curves.push_back(*c);
            }
        auto pr = profileFromCurves(P, mergePieces(curves));
        if (!pr || !pr->holes.empty() || !kernel::validateProfile(*pr)) return std::nullopt;
        auto prism = kernel::build(k).extrude(*pr, kernel::Extent{kernel::Extent::Kind::Blind, zhi - zlo, {}}, false);
        if (!prism || kernel::topology(k).counts(prism->shape).solids != 1) return std::nullopt;
        prisms.push_back(prism->shape);
    }
    if (prisms.empty()) return std::nullopt;
    const kernel::Shape tool = kernel::booleans(k).combine(prisms).shape;
    const int before = kernel::topology(k).counts(body).faces;
    const double v0 = kernel::mass(k).volume(body);
    const auto order = raisedFirst ? std::vector<kernel::BoolKind>{kernel::BoolKind::Subtract, kernel::BoolKind::Union}
                                   : std::vector<kernel::BoolKind>{kernel::BoolKind::Union, kernel::BoolKind::Subtract};
    for (const auto kind : order) {
        auto r = kernel::booleans(k).boolean(kind, body, tool);
        if (!r) continue;
        auto u = kernel::healing(k).unifyFaces(r->shape);
        if (!u || kernel::topology(k).counts(*u).solids != 1) continue;
        const double v1 = kernel::mass(k).volume(*u);
        if (kind == kernel::BoolKind::Union ? !(v1 > v0 * (1 + REC_REMOVE_MIN_REL)) : !(v1 < v0 * (1 - REC_REMOVE_MIN_REL))) continue;
        const int after = kernel::topology(k).counts(*u).faces;
        if (std::getenv("CONSTRUE_REC_TRACE"))
            std::fprintf(stderr, "  refill %s: faces %d -> %d, removed %zu, merging %zu\n", kind == kernel::BoolKind::Union ? "union" : "subtract", before, after, removed, merging);
        if (after <= before - int(removed) && after >= before - int(removed) - int(merging)) return *u;
    }
    return std::nullopt;
}

}

std::optional<TextRemoval> removeText(const kernel::Kernel& k, const kernel::Shape& body, std::vector<Note>& notes) {
    Topo t(k, body);
    const double diag = kernel::measure(k).bbox(body).diagonal().norm();
    const double v0 = kernel::mass(k).volume(body);
    std::vector<Vec3> dirs;
    for (int f = 0; f < t.faces(); ++f) {
        if (t.surf[size_t(f)].kind != SK::Plane) continue;
        const Vec3 d = canonicalAxis(t.surf[size_t(f)].dir);
        bool seen = false;
        for (const auto& x : dirs) seen = seen || parallel(x, d);
        if (!seen) dirs.push_back(d);
    }
    for (const Vec3& d : dirs) {
        std::vector<bool> wall(size_t(t.faces()), false);
        int nWalls = 0;
        for (int f = 0; f < t.faces(); ++f) {
            const auto& si = t.surf[size_t(f)];
            wall[size_t(f)] = (si.kind == SK::Plane && perpendicular(si.dir, d)) || (si.kind == SK::Cylinder && parallel(si.dir, d)) ||
                              t.ruledAlong(f, d);
            nWalls += wall[size_t(f)];
        }
        if (nWalls < 2 * TEXT_MIN_LOOPS) continue;
        auto vertical = [&](int le) {
            const auto [a, b] = t.ct.logicalEdges[size_t(le)].faces;
            const auto& c = t.curve[size_t(le)];
            return a != b && wall[size_t(a)] && wall[size_t(b)] && c.kind == CK::Line && parallel(c.p2 - c.p1, d);
        };
        std::vector<int> parent(size_t(t.faces()));
        std::iota(parent.begin(), parent.end(), 0);
        std::function<int(int)> find = [&](int x) { return parent[size_t(x)] == x ? x : parent[size_t(x)] = find(parent[size_t(x)]); };
        for (size_t le = 0; le < t.ct.logicalEdges.size(); ++le)
            if (vertical(int(le))) {
                const auto [a, b] = t.ct.logicalEdges[le].faces;
                parent[size_t(find(a))] = find(b);
            }
        std::map<int, std::vector<int>> byRoot;
        for (int f = 0; f < t.faces(); ++f)
            if (wall[size_t(f)]) byRoot[find(f)].push_back(f);
        const Plane P0 = planeFrom(Point3::Zero(), d);
        std::vector<Ring> rings;
        for (auto& [root, faces] : byRoot) {
            if (faces.size() < 2) continue;
            const auto& s0 = t.surf[size_t(faces[0])];
            if (s0.kind == SK::Cylinder &&
                std::all_of(faces.begin(), faces.end(), [&](int f) { return samePiece(s0, t.surf[size_t(f)]); }))
                continue;
            Ring r;
            r.faces = faces;
            std::vector<double> zs;
            Eigen::AlignedBox2d box;
            bool ok = true;
            for (int f : faces) {
                for (int le : t.faceLE[size_t(f)]) {
                    if (vertical(le)) continue;
                    if (wall[size_t(t.other(le, f))] && t.other(le, f) != f) {
                        ok = false;
                        break;
                    }
                    std::vector<Point3> pts{t.edgePoint(le)};
                    for (int v : t.ct.logicalEdges[size_t(le)].ends) pts.push_back(kernel::measure(k).vertexPoint(body, v));
                    for (const auto& p : pts) {
                        zs.push_back(p.dot(d));
                        box.extend(P0.toLocal(p));
                    }
                }
                if (!ok) break;
            }
            if (!ok || zs.empty()) continue;
            r.zlo = *std::min_element(zs.begin(), zs.end());
            r.zhi = *std::max_element(zs.begin(), zs.end());
            if (!(r.zhi - r.zlo > REC_LIN_TOL * 10)) continue;
            for (double z : zs) ok = ok && (near(z, r.zlo) || near(z, r.zhi));
            for (int f : faces) {
                bool lo = false, hi = false;
                for (int le : t.faceLE[size_t(f)]) {
                    if (vertical(le)) continue;
                    const double z = t.edgePoint(le).dot(d);
                    lo = lo || near(z, r.zlo);
                    hi = hi || near(z, r.zhi);
                    if (near(z, r.zhi)) {
                        const auto L = t.ct.logicalEdges[size_t(le)];
                        for (int e : L.edges) r.perimeter += kernel::measure(k).edgeLength(body, e);
                    }
                }
                ok = ok && lo && hi;
            }
            if (!ok) continue;
            r.extent = box.diagonal().norm();
            if (r.extent > TEXT_MAX_LOOP_REL * diag) continue;
            rings.push_back(r);
        }
        std::vector<std::vector<const Ring*>> groups;
        for (const auto& r : rings) {
            bool put = false;
            for (auto& g : groups)
                if (!put && near(g[0]->zlo, r.zlo) && near(g[0]->zhi, r.zhi)) g.push_back(&r), put = true;
            if (!put) groups.push_back({&r});
        }
        for (const auto& g : groups) {
            if (int(g.size()) < TEXT_MIN_LOOPS) continue;
            double pmax = 0;
            for (const auto* r : g) pmax = std::max(pmax, r->perimeter);
            bool distinct = false;
            for (const auto* r : g) distinct = distinct || std::abs(r->perimeter - g[0]->perimeter) > TEXT_DISTINCT_REL * pmax;
            if (!distinct) continue;
            const double zlo = g[0]->zlo, zhi = g[0]->zhi;
            std::set<int> walls;
            for (const auto* r : g) walls.insert(r->faces.begin(), r->faces.end());
            std::set<int> caps;
            bool capLo = false, capHi = false;
            for (int f : walls)
                for (int le : t.faceLE[size_t(f)]) {
                    const int c = t.other(le, f);
                    if (walls.count(c) || caps.count(c)) continue;
                    const auto& sc = t.surf[size_t(c)];
                    if (sc.kind != SK::Plane || !parallel(sc.dir, d)) continue;
                    bool bounded = true;
                    for (int le2 : t.faceLE[size_t(c)]) bounded = bounded && walls.count(t.other(le2, c)) > 0;
                    if (!bounded) continue;
                    const double z = sc.point.dot(d);
                    if (near(z, zlo)) capLo = true;
                    else if (near(z, zhi)) capHi = true;
                    else continue;
                    caps.insert(c);
                }
            size_t merging = 0;
            if (capLo && capHi) {
                double aLo = 0, aHi = 0;
                for (int c : caps) (near(t.surf[size_t(c)].point.dot(d), zlo) ? aLo : aHi) += kernel::measure(k).faceArea(body, c);
                const bool keepHi = aHi > aLo;
                const size_t all = caps.size();
                for (auto it = caps.begin(); it != caps.end();)
                    it = near(t.surf[size_t(*it)].point.dot(d), keepHi ? zhi : zlo) ? std::next(it) : caps.erase(it);
                merging = all - caps.size();
                capLo = !keepHi, capHi = keepHi;
            }
            std::vector<int> faces(walls.begin(), walls.end());
            faces.insert(faces.end(), caps.begin(), caps.end());
            std::optional<kernel::Shape> restored = refillLettering(k, body, t, g, vertical, d, zlo, zhi, faces.size(), merging, capHi && !capLo);
            if (!restored)
                if (auto res = removeChecked(k, body, faces)) restored = res->shape;
            if (!restored) {
                notes.push_back({"text", std::to_string(g.size()) + " loops: not removed", facePoints(k, body, faces)});
                continue;
            }
            const bool cut = kernel::mass(k).volume(*restored) > v0;
            double zBase;
            Vec3 n;
            if (cut) {
                zBase = capLo ? zhi : capHi ? zlo : zhi;
                n = zBase == zhi ? d : Vec3(-d);
            } else {
                if (!capLo && !capHi) continue;
                zBase = capHi ? zlo : zhi;
                n = zBase == zlo ? d : Vec3(-d);
            }
            const Plane P = planeFrom(zBase * d, n);
            Op op;
            op.kind = Op::Kind::Extrude;
            op.plane = P;
            op.depth = zhi - zlo;
            op.cut = cut;
            op.reverse = cut;
            std::set<int> done;
            bool ok = true;
            for (int f : walls)
                for (int le : t.faceLE[size_t(f)]) {
                    if (vertical(le) || !near(t.edgePoint(le).dot(d), zBase) || !done.insert(le).second) continue;
                    auto c2 = kernel::projection(k).projectEdge(body, le, P);
                    if (!c2) ok = false;
                    else op.curves.push_back(*c2);
                }
            if (!ok || op.curves.empty()) {
                notes.push_back({"text", "contour projection failed", facePoints(k, body, faces)});
                continue;
            }
            op.curves = mergePieces(op.curves);
            op.text = fitText(op.curves);
            if (!op.text) {
                std::vector<kernel::Curve2> mirrored;
                for (auto c : op.curves) {
                    auto m = [](Point2& q) { q.x() = -q.x(); };
                    m(c.p), m(c.p1), m(c.p2), m(c.center), m(c.start), m(c.end);
                    if (c.kind == kernel::Curve2::Kind::Arc) std::swap(c.start, c.end);
                    for (auto& q : c.spline.poles) m(q);
                    mirrored.push_back(c);
                }
                if (auto mt = fitText(mirrored)) {
                    Plane Q = op.plane;
                    Q.x = -op.plane.x;
                    Q.normal = -op.plane.normal;
                    op.plane = Q;
                    op.curves = mirrored;
                    op.reverse = !op.reverse;
                    op.text = mt;
                }
            }
            if (!op.text) {
                auto rows = fitTextRows(op.curves);
                if (!rows.empty()) {
                    op.text = rows.front();
                    op.moreTexts.assign(rows.begin() + 1, rows.end());
                }
            }
            if (!op.text && !curvedLettering(op.curves)) notes.push_back({"text", "letters not matched to a product font: outlines", {}});
            return TextRemoval{*restored, op};
        }
    }
    return std::nullopt;
}

}
