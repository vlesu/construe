// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/core.h"
#include "api/theme_host.h"
#include "api_assembly/assembly.h"

#include "drawing_cut/frame_cut_list.h"
#include "drawing_cut/cutting.h"

#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "base_geom/spline.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/public_constants.h"
#include "regen/connections.h"
#include "regen/frame_profile.h"
#include "doc/document_io.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <map>
#include <numbers>

namespace construe::api {

Result<drawing::CutList> AssemblyApi::cutList() const {
    const auto a = self().assembly();
    const auto v = self().assemblyVirtual();
    if (!a || !v) return Error("API_STATE_UNAVAILABLE");
    return drawing::cutList(drawing::framePieces(self().doc(), self().doc().active(), *v, self().k_));
}

Result<std::vector<drawing::NestPlan>> AssemblyApi::cutNesting(double stock, double kerf) const {
    if (!(stock > 0) || !(kerf >= 0)) return Error("API_INVALID_ARGUMENT").with("name", std::string(!(stock > 0) ? "stock" : "kerf"));
    auto list = cutList();
    if (!list) return list.error();
    return drawing::nestBars(*list, stock, kerf);
}

namespace {
constexpr int FRAME_PREVIEW_ARC_STEPS = 64;
std::vector<Point2> loopPolyline(const sketch::Loop& l) {
    std::vector<Point2> out;
    auto arc = [&](const Point2& c, double rx, double ry, double rot, double a0, double sweep) {
        const int n = std::max(2, int(std::ceil(FRAME_PREVIEW_ARC_STEPS * sweep / (2 * std::numbers::pi))));
        const double cr = std::cos(rot), sr = std::sin(rot);
        for (int i = 0; i <= n; ++i) {
            const double a = a0 + sweep * i / n, x = rx * std::cos(a), y = ry * std::sin(a);
            out.push_back(c + Point2(cr * x - sr * y, sr * x + cr * y));
        }
    };
    auto angleOf = [](const Point2& d) { return std::atan2(d.y(), d.x()); };
    for (const auto& g : l.segments) {
        using K = sketch::Segment::Kind;
        switch (g.kind) {
            case K::Line:
                if (g.reversed) out.push_back(g.p2), out.push_back(g.p1);
                else out.push_back(g.p1), out.push_back(g.p2);
                break;
            case K::Circle: arc(g.center, g.radius, g.radius, 0, 0, 2 * std::numbers::pi); break;
            case K::Ellipse: arc(g.center, g.radius, g.minorRadius, g.angle, 0, 2 * std::numbers::pi); break;
            case K::Arc:
            case K::EllipseArc: {
                const double ry = g.kind == K::Arc ? g.radius : g.minorRadius, rot = g.kind == K::Arc ? 0 : g.angle;
                auto param = [&](const Point2& p) {
                    const Point2 d = p - g.center;
                    const double cr = std::cos(-rot), sr = std::sin(-rot);
                    const Point2 q(cr * d.x() - sr * d.y(), sr * d.x() + cr * d.y());
                    return angleOf(Point2(q.x() / g.radius, q.y() / ry));
                };
                const double a0 = param(g.start);
                double sweep = std::fmod(param(g.end) - a0 + 4 * std::numbers::pi, 2 * std::numbers::pi);
                if (sweep <= 0) sweep += 2 * std::numbers::pi;
                const size_t from = out.size();
                arc(g.center, g.radius, ry, rot, a0, sweep);
                if (g.reversed) std::reverse(out.begin() + std::ptrdiff_t(from), out.end());
                break;
            }
            case K::Spline: {
                const auto f = spline::expand(g.curve);
                const size_t from = out.size();
                for (double t : spline::flattenParams(f, 1e-3)) out.push_back(spline::eval(f, t));
                if (g.reversed) std::reverse(out.begin() + std::ptrdiff_t(from), out.end());
                break;
            }
        }
    }
    return out;
}
}

Result<FrameProfilePreview> AssemblyApi::frameProfilePreview(const std::string& library, const std::string& size) const {
    regen::Rebuild rg(self().k_);
    auto sec = rg.profileSection(self().doc(), library, size);
    if (!sec) return Error("API_CANCELLED");
    if (sec->error) return *sec->error;
    FrameProfilePreview out;
    out.loops.push_back(loopPolyline(sec->region.outer));
    for (const auto& h : sec->region.holes) out.loops.push_back(loopPolyline(h));
    const auto& q = sec->quantities;
    out.anchors.push_back({"centroid", {}, q.centroid});
    for (const char* k : {"tl", "tc", "tr", "ml", "mc", "mr", "bl", "bc", "br"}) {
        const std::string key = std::string("bbox:") + k;
        out.anchors.push_back({key, {}, *regen::frame::anchorPoint(q, key)});
    }
    for (const auto& [name, label] : sec->anchorLabels)
        if (auto it = sec->anchors.find(name); it != sec->anchors.end()) out.anchors.push_back({"point:" + name, label, it->second});
    return out;
}

}
