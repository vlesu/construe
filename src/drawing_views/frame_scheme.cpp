// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/frame_scheme.h"

#include "drawing_views/primitive_builders.h"
#include "pmi/pmi.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/connections.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::drawing {

void appendFrameScheme(const regen::PartState& s, const Vec3& r, const Vec3& u, const std::function<Point2(const Point2&)>& toSheet,
                       const std::string& prefix, std::vector<Primitive>& out) {
    for (const auto& [id, fe] : s.frames) {
        (void)id;
        if (!fe.report.contains("members")) continue;
        for (const auto& m : fe.report["members"]) {
            if (m.contains("error") || !m.contains("world") || !m.contains("length")) continue;
            const auto& w = m["world"];
            if (!w.is_array() || w.size() != 12) continue;
            const Point3 t(w[9].get<double>(), w[10].get<double>(), w[11].get<double>());
            const Vec3 z(w[2].get<double>(), w[5].get<double>(), w[8].get<double>());
            const double L = m["length"].get<double>();
            auto sheet = [&](const Point3& P) { return toSheet(Point2(P.dot(r), P.dot(u))); };
            std::vector<Point2> pts;
            const Json* bend = m.contains("bend") ? &m["bend"] : nullptr;
            if (bend && bend->contains("center") && bend->contains("axis")) {
                const auto& c = (*bend)["center"];
                const auto& ax = (*bend)["axis"];
                const Point3 C(c[0].get<double>(), c[1].get<double>(), c[2].get<double>());
                const Vec3 a = Vec3(ax[0].get<double>(), ax[1].get<double>(), ax[2].get<double>()).normalized();
                const Vec3 v = t - C;
                const double phi = (*bend)["angle"].get<double>();
                const int n = std::max(2, int(std::ceil(phi / (2 * std::numbers::pi) * FRAME_SCHEME_ARC_STEPS)));
                for (int i = 0; i <= n; ++i) {
                    const double sAng = phi * i / n;
                    pts.push_back(sheet(C + v * std::cos(sAng) + a.cross(v) * std::sin(sAng)));
                }
            } else if (m.contains("spline") && m["spline"].contains("points")) {
                for (const auto& q : m["spline"]["points"]) pts.push_back(sheet(Point3(q[0].get<double>(), q[1].get<double>(), q[2].get<double>())));
            } else if (bend) {
                continue;
            } else {
                pts = {sheet(t), sheet(t + L * z)};
            }
            double len = 0;
            for (size_t i = 1; i < pts.size(); ++i) len += (pts[i] - pts[i - 1]).norm();
            if (len < FRAME_SCHEME_MIN_MM) continue;
            for (size_t i = 1; i < pts.size(); ++i)
                if ((pts[i] - pts[i - 1]).norm() > 0) out.push_back(makeLine(pts[i - 1], pts[i], LineType::Solid, Weight::Thick, prefix + "scheme"));
            Point2 M = pts.front(), d = pts.back() - pts.front();
            double acc = 0;
            for (size_t i = 1; i < pts.size(); ++i) {
                const double piece = (pts[i] - pts[i - 1]).norm();
                if (piece > 0 && acc + piece >= len / 2) {
                    M = pts[i - 1] + (pts[i] - pts[i - 1]) * ((len / 2 - acc) / piece);
                    d = pts[i] - pts[i - 1];
                    break;
                }
                acc += piece;
            }
            if (d.norm() == 0) continue;
            d.normalize();
            if (d.x() < 0 || (d.x() == 0 && d.y() < 0)) d = -d;
            const Point2 at = M + FRAME_SCHEME_GAP_MM * Point2(-d.y(), d.x());
            out.push_back(makeText(at, pmi::formatNumber(L, 1), FRAME_SCHEME_TEXT_MM, "center bottom", prefix + "schemeLength",
                                   std::atan2(d.y(), d.x())));
        }
    }
}

}
