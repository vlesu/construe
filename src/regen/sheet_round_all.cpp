// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/flat_pattern.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "regen/regen.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <numeric>
#include <optional>
#include <set>

namespace construe::regen {

namespace {

struct CurveEnds {
    Point2 a = Point2::Zero(), b = Point2::Zero();
    Vec2 awayA = Vec2::Zero(), awayB = Vec2::Zero();
    bool closed = false;
};

Vec2 unit(const Vec2& v) { return v.norm() > 1e-15 ? Vec2(v.normalized()) : Vec2::Zero(); }
Vec2 leftOf(const Vec2& v) { return Vec2(-v.y(), v.x()); }

std::optional<CurveEnds> endsOf(const kernel::Curve2& c) {
    using K = kernel::Curve2::Kind;
    CurveEnds e;
    switch (c.kind) {
        case K::Line:
            e.a = c.p1, e.b = c.p2;
            e.awayA = unit(c.p2 - c.p1), e.awayB = -e.awayA;
            return e;
        case K::Arc:
            e.a = c.start, e.b = c.end;
            e.awayA = unit(leftOf(c.start - c.center)), e.awayB = -unit(leftOf(c.end - c.center));
            return e;
        case K::Spline: {
            const auto& p = c.spline.poles;
            e.a = c.p1, e.b = c.p2;
            if (p.size() >= 2) e.awayA = unit(p[1] - p[0]), e.awayB = unit(p[p.size() - 2] - p.back());
            return e;
        }
        case K::Circle:
        case K::Ellipse:
            e.closed = true;
            e.a = e.b = c.center;
            return e;
        default:
            return std::nullopt;
    }
}

bool excludedBase(const std::string& base, const std::set<std::string>& reliefBases) {
    static const std::array<const char*, 2> done = {".fillet(", ".chamfer("};
    for (const char* r : done)
        if (base.find(r) != std::string::npos) return true;
    static const std::array<const char*, 15> roles = {"sheet(bi", "sheet(bo", "sheet(bl", "sheet(br", "sheet(bs", "sheet(be",
                                                      "sheet(rl", "sheet(rr", "sheet(tl", "sheet(tr", "sheet(tc", "sheet(to",
                                                      "sheet(pt", "sheet(pe", "sheet(ps"};
    for (const char* r : roles)
        if (base.find(r) != std::string::npos) return true;
    if (base.find("sheet(cr_") != std::string::npos) return true;
    for (const auto& rb : reliefBases)
        if (!rb.empty() && base.find(rb) != std::string::npos) return true;
    return false;
}

}

std::optional<Point2> roundAllCorner(const kernel::Kernel& k, const PartState& st, const naming::EdgeEntry& ee) {
    if (!st.sheet || !st.sheet->model || ee.f1 == ee.f2 || ee.body < 0 || size_t(ee.body) >= st.bodies.size()) return std::nullopt;
    const Body& body = st.bodies[size_t(ee.body)];
    if (body.id != st.sheet->body || !(body.shape == st.sheet->folded)) return std::nullopt;
    const sheet::Model& m = *st.sheet->model;
    std::set<std::string> reliefBases;
    for (const auto& pc : m.pieces) reliefBases.insert(pc.perfEdge), reliefBases.insert(pc.perfSlot);
    reliefBases.erase(std::string());
    if (excludedBase(st.names.faces.at(size_t(ee.f1)).base, reliefBases) || excludedBase(st.names.faces.at(size_t(ee.f2)).base, reliefBases))
        return std::nullopt;
    const auto ci = kernel::geometry(k).edgeCurve(body.shape, ee.logical);
    if (ci.kind != kernel::CurveInfo::Kind::Line) return std::nullopt;
    const auto corner = sheet::cornerOfEdge(m, ci.p1, ci.p2);
    if (!corner) return std::nullopt;
    return corner->at;
}

Result<std::vector<std::string>> roundAllEdges(const kernel::Kernel& k, const StatePtr& st) {
    if (!st || !hasFlatPattern(*st)) return Error("SHEET_NO_PARAMS");
    const SheetEntry& se = *st->sheet;
    int sheetBody = -1;
    for (size_t i = 0; i < st->bodies.size(); ++i)
        if (st->bodies[i].id == se.body && st->bodies[i].shape == se.folded) sheetBody = int(i);
    if (sheetBody < 0) return Error("SHEET_NO_PARAMS");
    const sheet::Model& m = *se.model;
    auto fp = flatPatternOf(k, st);
    if (!fp) return fp.error();

    const auto& curves = (*fp)->curves;
    std::vector<CurveEnds> ends;
    for (const auto& c : curves)
        if (auto e = endsOf(c)) ends.push_back(*e);
    const size_t n = ends.size();
    std::vector<size_t> parent(n);
    std::iota(parent.begin(), parent.end(), size_t(0));
    std::function<size_t(size_t)> root = [&](size_t i) { return parent[i] == i ? i : parent[i] = root(parent[i]); };
    auto near = [](const Point2& p, const Point2& q) { return (p - q).norm() <= SHEET_ROUND_LOOP_TOL; };
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j)
            if (!ends[i].closed && !ends[j].closed &&
                (near(ends[i].a, ends[j].a) || near(ends[i].a, ends[j].b) || near(ends[i].b, ends[j].a) || near(ends[i].b, ends[j].b)))
                parent[root(i)] = root(j);
    std::map<size_t, std::pair<Point2, Point2>> box;
    for (size_t i = 0; i < n; ++i) {
        if (ends[i].closed) continue;
        auto [it, fresh] = box.try_emplace(root(i), ends[i].a, ends[i].a);
        for (const Point2& p : {ends[i].a, ends[i].b}) it->second.first = it->second.first.cwiseMin(p), it->second.second = it->second.second.cwiseMax(p);
        (void)fresh;
    }
    std::optional<size_t> outer;
    double best = -1;
    for (const auto& [r, b] : box) {
        const Vec2 d = b.second - b.first;
        if (d.x() * d.y() > best) best = d.x() * d.y(), outer = r;
    }
    std::vector<Point2> vertices;
    if (outer) {
        struct EndAt {
            Point2 p;
            Vec2 away;
        };
        std::vector<EndAt> pts;
        for (size_t i = 0; i < n; ++i)
            if (!ends[i].closed && root(i) == *outer) pts.push_back({ends[i].a, ends[i].awayA}), pts.push_back({ends[i].b, ends[i].awayB});
        std::vector<bool> used(pts.size(), false);
        for (size_t i = 0; i < pts.size(); ++i) {
            if (used[i]) continue;
            for (size_t j = i + 1; j < pts.size(); ++j) {
                if (used[j] || !near(pts[i].p, pts[j].p)) continue;
                used[i] = used[j] = true;
                const Vec2 u = pts[i].away, v = pts[j].away;
                const double cross = u.x() * v.y() - u.y() * v.x();
                const bool smooth = std::abs(cross) <= CORNER_TANGENT_SIN_TOL && u.dot(v) < 0;
                if (!smooth) vertices.push_back(pts[i].p);
                break;
            }
        }
    }

    std::vector<std::string> out;
    std::set<int> seen;
    for (const auto& ee : st->names.edges) {
        if (seen.count(ee.logical)) continue;
        const auto corner = roundAllCorner(k, *st, ee);
        if (!corner) continue;
        if (std::none_of(vertices.begin(), vertices.end(), [&](const Point2& v) { return near(v, *corner); })) continue;
        seen.insert(ee.logical);
        out.push_back(ee.full);
    }
    return out;
}

}
