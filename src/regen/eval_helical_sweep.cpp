// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "regen/resolve_axis.h"
#include "base_geom/constants.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "regen/regen.h"

#include <algorithm>
#include <cmath>

namespace construe::regen {

using namespace detail;

namespace {
constexpr int SPRING_PROFILE_SAMPLES = 32;
}

EvalPtr RegenEngine::evalHelicalSweep(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const doc::Feature& f = c.f;
    const Json& d = f.pattern()->def();
    const std::string skId = d["sketch"];
    const SketchEntry* se = detail::sketchOf(c, *input, skId);
    if (!se) return finish(c, input);
    const auto regions = detail::selectRegions(c, *se, profilesFromJson(d), skId);
    if (regions.empty()) return finish(c, input);
    const auto ra = resolveAxis(c, *input, d["axis"], "/axis", profileAxisField(skId));
    if (!ra) return finish(c, input);
    kernel::Axis axis{ra->point, ra->dir};
    const auto pitch = c.field(d["pitch"].get<std::string>(), expr::LENGTH, "/pitch");
    if (!pitch) return finish(c, input);
    if (*pitch <= 0) {
        c.badValue("pitch", *pitch, "/pitch");
        return finish(c, input);
    }
    double turns = 0;
    if (d.contains("turns")) {
        const auto t = c.field(d["turns"].get<std::string>(), expr::DIMLESS, "/turns");
        if (!t) return finish(c, input);
        if (*t <= 0) {
            c.badValue("turns", *t, "/turns");
            return finish(c, input);
        }
        turns = *t;
    } else {
        const auto h = c.field(d["height"].get<std::string>(), expr::LENGTH, "/height");
        if (!h) return finish(c, input);
        if (*h <= 0) {
            c.badValue("height", *h, "/height");
            return finish(c, input);
        }
        turns = *h / *pitch;
    }
    double start = 0;
    if (d.contains("startAngle")) {
        const auto a = c.field(d["startAngle"].get<std::string>(), expr::ANGLE, "/startAngle");
        if (!a) return finish(c, input);
        start = *a;
    }
    const bool left = d.value("hand", std::string("right")) == "left";
    Eigen::Matrix3d M = Eigen::Matrix3d::Identity();
    if (left) {
        const Vec3 n = se->frame.normal.normalized();
        M = reflectionMatrix(n);
    }
    if (start != 0 && axis.direction.norm() > 0) M = Eigen::AngleAxisd(start, axis.direction.normalized()).toRotationMatrix() * M;
    const bool moved = left || start != 0;
    kernel::Motion motion;
    for (int r = 0; r < 3; ++r)
        for (int q = 0; q < 3; ++q) motion.r[size_t(r * 3 + q)] = M(r, q);
    motion.t = axis.origin - M * axis.origin;
    ToolBuild tool = buildTool(c, regions, [&](const sketch::Region& r) -> Result<kernel::OpResult> {
        auto h = kernel::build(k_).helicalSweep(toKernelProfile(r, se->frame), axis, *pitch, turns, c.cancel);
        if (!h || !moved) return h;
        auto t = kernel::build(k_).transform(h->shape, motion);
        if (!t) return t.error();
        kernel::OpResult out = *t;
        out.warnings = h->warnings;
        for (auto& o : out.history.faceOrigins) {
            std::vector<kernel::Origin> mapped;
            for (const auto& x : o)
                if (x.kind == kernel::Origin::Kind::FromFace && x.input.face < int(h->history.faceOrigins.size()))
                    for (const auto& y : h->history.faceOrigins[size_t(x.input.face)]) mapped.push_back(y);
            o = mapped;
        }
        return out;
    });
    if (d.value("spring", false) && axis.direction.norm() > 0) {
        const Vec3 a = axis.direction.normalized();
        double r0 = 1e300, r1 = -1e300, t0 = 1e300, t1 = -1e300;
        auto add = [&](const Point3& P) {
            const Vec3 v = P - axis.origin;
            const double t = v.dot(a);
            const double r = (v - t * a).norm();
            r0 = std::min(r0, r), r1 = std::max(r1, r), t0 = std::min(t0, t), t1 = std::max(t1, t);
        };
        for (const auto& r : regions) {
            const kernel::Profile pr = toKernelProfile(*r, se->frame);
            for (const auto& g : pr.outer.segments) {
                if (g.kind == kernel::Segment3::Kind::Line) {
                    add(g.p1), add(g.p2);
                    continue;
                }
                const double rx = g.radius, ry = g.minorRadius > 0 ? g.minorRadius : g.radius;
                const Vec3 x = g.kind == kernel::Segment3::Kind::Ellipse || g.kind == kernel::Segment3::Kind::EllipseArc
                                   ? Vec3(g.xDir.normalized()) : Vec3(pr.plane.x.normalized());
                const Vec3 y = pr.plane.normal.normalized().cross(x);
                if (g.kind == kernel::Segment3::Kind::Spline) {
                    for (const auto& q : g.poles) add(q);
                    continue;
                }
                double u0 = 0, span = TWO_PI;
                if (g.kind == kernel::Segment3::Kind::Arc || g.kind == kernel::Segment3::Kind::EllipseArc) {
                    const Vec3 vs = g.start - g.center, ve = g.end - g.center;
                    u0 = std::atan2(vs.dot(y) / ry, vs.dot(x) / rx);
                    span = std::fmod(std::atan2(ve.dot(y) / ry, ve.dot(x) / rx) - u0 + 2 * TWO_PI, TWO_PI);
                    add(g.start), add(g.end);
                }
                for (int i = 0; i <= SPRING_PROFILE_SAMPLES; ++i) {
                    const double u = u0 + span * i / SPRING_PROFILE_SAMPLES;
                    add(g.center + rx * std::cos(u) * x + ry * std::sin(u) * y);
                }
            }
        }
        if (r1 > r0 && t1 > t0) {
            SpringEntry sp;
            sp.feature = f.id();
            sp.dir = a;
            sp.origin = axis.origin + (t0 + t1) / 2 * a;
            sp.pitch = *pitch, sp.turns = turns;
            sp.radius = (r0 + r1) / 2, sp.wire = r1 - r0, sp.height = t1 - t0;
            st->springs.push_back(std::move(sp));
        }
    }
    if (tool.ok && !noSelfIntersection(c, tool.shape, tool.bases)) return fail(c, input, cancelledOut, tool.shape);
    return commitTool(c, input, st, d["operation"].get<std::string>(), tool, cancelledOut);
}

}
