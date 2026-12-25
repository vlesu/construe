// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_geometry/commands.h"

#include "api/theme_host.h"
#include "api_geometry/geometry.h"
#include "api/errors.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "regen/refs.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"

#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <set>

namespace construe::api_geometry {

namespace {

std::optional<Vec3> leaving(const kernel::GeometryEvaluator& g, const Point3& at) {
    double t = 0;
    if (!g.nearest(at, &t)) return std::nullopt;
    Point3 p;
    std::array<Vec3, 2> d1{};
    std::array<Vec3, 3> d2{};
    if (!g.eval(&t, p, d1, d2)) return std::nullopt;
    const double n = d1[0].norm();
    if (!(n > 1e-12)) return std::nullopt;
    const double sign = t - (g.lo[0] + g.hi[0]) / 2 <= 0 ? 1.0 : -1.0;
    return Vec3(d1[0] * (sign / n));
}

}

Result<TangentChain> tangentChain(const ThemeHost& host, const std::string& edge, const StateRef& ref) {
    auto st = host.state(ref);
    if (!st) return st.error();
    const kernel::Kernel& k = host.kernel();
    const regen::PartState& s = **st;
    const auto one = regen::resolveOneEntity(k, s, edge);
    if (!one) return one.error();
    if (one->kind != naming::EntityKind::Edge) return badArg("edge");
    const auto& start = s.names.edges.at(size_t(one->index));
    const int body = start.body;
    const kernel::Shape& shape = s.bodies.at(size_t(body)).shape;
    TangentChain out;
    out.bodyId = s.bodies.at(size_t(body)).id;
    std::map<int, const naming::EdgeEntry*> named;
    for (const auto& e : s.names.edges)
        if (e.body == body) named[e.logical] = &e;
    const kernel::CanonicalTopology topo = kernel::canonicalTopology(k, shape);
    std::map<int, std::vector<int>> atVertex;
    for (size_t i = 0; i < topo.logicalEdges.size(); ++i)
        for (int v : topo.logicalEdges[i].ends) atVertex[v].push_back(int(i));
    std::map<int, std::shared_ptr<const kernel::GeometryEvaluator>> evals;
    auto evaluator = [&](int le) -> const kernel::GeometryEvaluator* {
        auto [pos, fresh] = evals.try_emplace(le);
        if (fresh)
            if (auto r = kernel::geometry(k).edgeEvaluator(shape, le)) pos->second = *r;
        return pos->second.get();
    };
    auto faces = [&](int le) { return named.count(le) ? std::set<int>{named.at(le)->f1, named.at(le)->f2} : std::set<int>{}; };
    const double cosTol = std::cos(Geometry::TANGENT_CHAIN_ANGLE);
    std::set<int> taken{start.logical};
    std::deque<int> queue{start.logical};
    out.edges.push_back(start.full);
    while (!queue.empty()) {
        const int cur = queue.front();
        queue.pop_front();
        if (size_t(cur) >= topo.logicalEdges.size()) continue;
        const auto* gc = evaluator(cur);
        if (!gc) continue;
        const std::set<int> fc = faces(cur);
        for (int v : topo.logicalEdges[size_t(cur)].ends) {
            const Point3 at = kernel::measure(k).vertexPoint(shape, v);
            const auto dc = leaving(*gc, at);
            if (!dc) continue;
            for (int other : atVertex[v]) {
                if (taken.count(other) || !named.count(other)) continue;
                const auto& oe = *named.at(other);
                if (oe.f1 == oe.f2) continue;
                bool common = false;
                for (int f : {oe.f1, oe.f2}) common = common || fc.count(f);
                if (!common) continue;
                const auto* go = evaluator(other);
                const auto dn = go ? leaving(*go, at) : std::nullopt;
                if (!dn || dc->dot(*dn) > -cosTol) continue;
                taken.insert(other);
                queue.push_back(other);
                out.edges.push_back(oe.full);
            }
        }
    }
    return out;
}

}
