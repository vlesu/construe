// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/tables.h"
#include "drawing_annotate/dimension_parts.h"
#include "drawing_annotate/sheet.h"
#include "drawing_views/primitive_builders.h"
#include "drawing_views/standard.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "doc/model.h"
#include "regen/part_model.h"
#include "pmi/pmi.h"

#include <algorithm>
#include <cmath>

namespace construe::drawing {

namespace {

struct HoleGroup {
    int body = -1;
    Point2 at{0, 0};
    Point3 axisPoint = Point3::Zero();
    Vec3 axis = Vec3::UnitZ();
    double radius = 1e300;
    double c0 = 1e300, c1 = -1e300;
    double a0 = 1e300, a1 = -1e300;
};

}

HoleTableData contract::holeTableData(const doc::Sheet& sheet, const doc::SheetTable& t, const ModelProvider& models, const SheetGraphics* built) {
    HoleTableData out;
    if (t.holes().empty()) return out;
    bool viewError = false;
    auto su = dimdetail::setup(sheet, t.holes(), models, viewError, built);
    if (!su || !su->state) return out;
    const regen::PartState& st = *su->state;
    const kernel::Kernel& k = models.kernel();
    const ViewMapping& vp = su->vp;
    const Vec3 n = vp.n.normalized();
    Point2 origin = vp.toView(Point3::Zero());
    if (!t.holeOrigin().empty()) {
        const dimdetail::Ctx c{vp, st, k};
        doc::DimensionRef r;
        r.kind = "vertex";
        r.name = t.holeOrigin();
        if (auto g = dimdetail::refGeom(c, r)) origin = g->a;
        else out.originLost = true;
    }
    using SK = kernel::SurfaceInfo::Kind;
    std::vector<HoleGroup> groups;
    std::vector<std::pair<double, double>> bodyExtent(st.bodies.size(), {1e300, -1e300});
    for (size_t b = 0; b < st.bodies.size(); ++b) {
        const kernel::Shape& shape = st.bodies[b].shape;
        const auto counts = kernel::topology(k).counts(shape);
        for (int v = 0; v < counts.vertices; ++v) {
            const double s = kernel::measure(k).vertexPoint(shape, v).dot(n);
            bodyExtent[b].first = std::min(bodyExtent[b].first, s);
            bodyExtent[b].second = std::max(bodyExtent[b].second, s);
        }
        for (int f = 0; f < counts.faces; ++f) {
            const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(shape, f);
            if ((si.kind != SK::Cylinder && si.kind != SK::Cone) || si.convex) continue;
            const Vec3 a = si.dir.normalized();
            if (1 - std::abs(a.dot(n)) > HOLE_VIEW_PARALLEL_TOL) continue;
            double s0 = 1e300, s1 = -1e300;
            for (int e : kernel::topology(k).faceEdges(shape, f)) {
                const auto [v0, v1] = kernel::topology(k).edgeVertices(shape, e);
                for (int v : {v0, v1}) {
                    if (v < 0) continue;
                    const double s = kernel::measure(k).vertexPoint(shape, v).dot(n);
                    s0 = std::min(s0, s), s1 = std::max(s1, s);
                }
            }
            if (!(s1 >= s0)) continue;
            const Point2 at = vp.toView(si.point);
            auto it = std::find_if(groups.begin(), groups.end(),
                                   [&](const HoleGroup& g) { return g.body == int(b) && (g.at - at).norm() <= HOLE_COAXIAL_TOL_MM; });
            if (it == groups.end()) {
                HoleGroup g;
                g.body = int(b);
                g.at = at;
                g.axisPoint = si.point;
                g.axis = a;
                groups.push_back(g);
                it = groups.end() - 1;
            }
            it->a0 = std::min(it->a0, s0), it->a1 = std::max(it->a1, s1);
            if (si.kind == SK::Cylinder) {
                it->radius = std::min(it->radius, si.radius);
                it->c0 = std::min(it->c0, s0), it->c1 = std::max(it->c1, s1);
            }
        }
    }
    for (const auto& g : groups) {
        if (!(g.c1 >= g.c0)) continue;
        HoleTableRow r;
        r.at = g.at;
        r.x = g.at.x() - origin.x();
        r.y = g.at.y() - origin.y();
        r.diameter = 2 * g.radius;
        const auto [b0, b1] = bodyExtent[size_t(g.body)];
        const bool low = std::abs(g.a0 - b0) <= HOLE_COAXIAL_TOL_MM, high = std::abs(g.a1 - b1) <= HOLE_COAXIAL_TOL_MM;
        if (!(low && high)) r.depth = high ? g.a1 - g.c0 : low ? g.c1 - g.a0 : g.c1 - g.c0;
        for (const auto& th : st.threads) {
            const Vec3 a = th.dir.normalized();
            if (!th.internal || 1 - std::abs(a.dot(n)) > HOLE_VIEW_PARALLEL_TOL) continue;
            if ((vp.toView(th.origin) - g.at).norm() > HOLE_COAXIAL_TOL_MM) continue;
            r.thread = th.designation;
            break;
        }
        out.rows.push_back(std::move(r));
    }
    auto key = [](double v) { return std::round(v / HOLE_COAXIAL_TOL_MM); };
    std::stable_sort(out.rows.begin(), out.rows.end(), [&](const HoleTableRow& p, const HoleTableRow& q) {
        if (key(p.x) != key(q.x)) return key(p.x) < key(q.x);
        return key(p.y) < key(q.y);
    });
    for (size_t i = 0; i < out.rows.size(); ++i) out.rows[i].label = "A" + std::to_string(i + 1);
    return out;
}

std::vector<std::vector<std::string>> contract::holeTableTexts(const doc::Element& drawing, const HoleTableData& h) {
    const bool iso = drawingStandard(drawing) == font::DrawingStandard::Iso;
    std::vector<std::vector<std::string>> out;
    out.push_back(iso ? std::vector<std::string>{"Tag", "X", "Y", "Diameter", "Depth", "Thread"}
                      : std::vector<std::string>{"Обозн.", "X", "Y", "Диаметр", "Глубина", "Резьба"});
    auto num = [](double v) { return pmi::formatNumber(v, HOLE_TABLE_DECIMALS); };
    for (const auto& r : h.rows)
        out.push_back({r.label, num(r.x), num(r.y), num(r.diameter), r.depth ? num(*r.depth) : std::string(iso ? "THRU" : "Сквозное"), r.thread});
    return out;
}

}
