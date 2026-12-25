// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"

#include "base_geom/approx.h"
#include "base_geom/geom2.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/tolerances.h"
#include "regen/regen.h"

#include <algorithm>
#include <optional>

namespace construe::regen {

using namespace detail;

namespace detail {

std::pair<std::vector<kernel::PathSegment>, std::string> chainCurves(const std::vector<WorldCurve>& curves,
                                                                     const std::function<double(const Point3&)>& score) {
    std::vector<kernel::PathSegment> out;
    if (curves.empty()) return {out, "empty"};
    for (const auto& cv : curves)
        if (cv.kind == WorldCurve::Kind::Circle) return {out, "closed curve"};
    size_t cur = 0;
    bool fwd = true;
    double best = 1e300;
    for (size_t i = 0; i < curves.size(); ++i)
        for (bool a : {true, false})
            if (const double s = score(a ? curves[i].a : curves[i].b); s < best) best = s, cur = i, fwd = a;
    std::vector<bool> used(curves.size(), false);
    for (size_t n = 0; n < curves.size(); ++n) {
        used[cur] = true;
        const WorldCurve& cv = curves[cur];
        kernel::PathSegment ps;
        ps.id = cv.id;
        ps.arc = cv.kind == WorldCurve::Kind::Arc;
        ps.a = fwd ? cv.a : cv.b, ps.b = fwd ? cv.b : cv.a, ps.center = cv.center;
        ps.axis = fwd ? cv.axis : Vec3(-cv.axis);
        out.push_back(ps);
        if (n + 1 == curves.size()) break;
        bool found = false;
        for (size_t i = 0; i < curves.size() && !found; ++i)
            if (!used[i])
                for (bool a : {true, false})
                    if (!found && ((a ? curves[i].a : curves[i].b) - ps.b).norm() <= SWEEP_JOIN_TOL) cur = i, fwd = a, found = true;
        if (!found) return {{}, "not a single chain"};
    }
    if ((out.back().b - out.front().a).norm() <= SWEEP_JOIN_TOL && out.size() > 1) return {{}, "closed curve"};
    return {out, {}};
}

std::vector<Point3> chainPoints(const std::vector<kernel::PathSegment>& chain, int arcPoints) {
    std::vector<Point3> out;
    if (chain.empty()) return out;
    out.push_back(chain.front().a);
    for (const auto& s : chain) {
        if (!s.arc) {
            out.push_back(s.b);
            continue;
        }
        const Vec3 ra = s.a - s.center, rb = s.b - s.center;
        const double span = geom2::sweepFromSinCos(s.axis.dot(ra.cross(rb)), ra.dot(rb));
        for (int k = 1; k <= arcPoints; ++k) out.push_back(s.center + Eigen::AngleAxisd(span * k / arcPoints, s.axis) * ra);
    }
    return out;
}

}

namespace {
constexpr int LOFT_GUIDE_ARC_POINTS = 24;

struct Crossing {
    size_t seg = 0;
    double t = 0;
    Point3 at = Point3::Zero();
};
std::optional<Crossing> crossing(const std::vector<kernel::PathSegment>& ch, const Plane& pl, size_t from, double tFrom) {
    for (size_t i = from; i < ch.size(); ++i) {
        const auto& s = ch[i];
        std::vector<double> ts;
        if (!s.arc) {
            const double den = pl.normal.dot(s.b - s.a);
            if (std::abs(den) > 1e-12) ts.push_back(pl.normal.dot(pl.origin - s.a) / den);
            else if (std::abs(pl.normal.dot(s.a - pl.origin)) <= 1e-9) ts.push_back(0);
            for (double& x : ts) x = std::abs(x) < 1e-12 ? 0 : std::abs(x - 1) < 1e-12 ? 1 : x;
        } else {
            const Vec3 u = s.a - s.center, v = s.axis.cross(u), rb = s.b - s.center;
            const double span = geom2::sweepFromSinCos(s.axis.dot(u.cross(rb)), u.dot(rb));
            const double A = pl.normal.dot(u), B = pl.normal.dot(v), C = pl.normal.dot(s.center - pl.origin), R = std::hypot(A, B);
            if (R > 1e-12 && std::abs(C) <= R + 1e-12)
                for (double sg : {1.0, -1.0}) {
                    double th = std::atan2(B, A) + sg * std::acos(std::clamp(-C / R, -1.0, 1.0));
                    th = std::fmod(th + 4 * PI, 2 * PI);
                    if (th > span && th - 2 * PI > -1e-12) th -= 2 * PI;
                    if (th >= -1e-12 && th <= span + 1e-12) ts.push_back(std::clamp(th, 0.0, span));
                }
        }
        std::sort(ts.begin(), ts.end());
        for (double x : ts) {
            if (x < (i == from ? tFrom : 0.0) - 1e-12 || (!s.arc && (x < 0 || x > 1))) continue;
            Crossing c;
            c.seg = i, c.t = x;
            c.at = s.arc ? Point3(s.center + Eigen::AngleAxisd(x, s.axis) * (s.a - s.center)) : Point3(s.a + x * (s.b - s.a));
            return c;
        }
    }
    return std::nullopt;
}

std::vector<kernel::PathSegment> trimChain(const std::vector<kernel::PathSegment>& ch, const Plane& p0, const Plane& p1) {
    const auto c0 = crossing(ch, p0, 0, 0);
    if (!c0) return {};
    const auto c1 = crossing(ch, p1, c0->seg, c0->t + 1e-9);
    if (!c1) return {};
    std::vector<kernel::PathSegment> out;
    for (size_t i = c0->seg; i <= c1->seg; ++i) {
        kernel::PathSegment s = ch[i];
        if (i == c0->seg) s.a = c0->at;
        if (i == c1->seg) s.b = c1->at;
        if ((s.b - s.a).norm() >= kernel::KERNEL_MIN_SEGMENT) out.push_back(s);
    }
    return out;
}
constexpr double LOFT_GUIDE_TOL = 1e-4;
constexpr double LOFT_CENTERLINE_CURVE_TOL = 1e-4;
constexpr int LOFT_CENTERLINE_SAMPLES = 512;
}

EvalPtr RegenEngine::evalLoft(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    [[maybe_unused]] const doc::Feature& f = c.f;
    [[maybe_unused]] const Cancel* cancel = c.cancel;
    const Json& d = f.pattern()->def();
    std::vector<kernel::Profile> profiles;
    for (size_t i = 0; i < d["sections"].size(); ++i) {
        const Json& sec = d["sections"][i];
        const std::string sid = sec["sketch"];
        const std::string sub = "/sections/" + std::to_string(i);
        auto it = input->sketches.find(sid);
        if (it == input->sketches.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", sid), sub + "/sketch");
            continue;
        }
        const sketch::Region* reg = nullptr;
        if (sec.contains("region")) {
            bool geometric = false;
            reg = findRegion(it->second.result.profiles, sid, sec["region"].get<std::string>(), &geometric);
            if (geometric) c.warning(Error("NAMING_REF_GEOMETRIC").with("name", sec["region"].get<std::string>()));
            if (!reg) {
                c.error(Error("REGEN_PROFILE_MISSING").with("id", sid).with("ids", std::vector<std::string>{sec["region"]}), sub + "/region");
                continue;
            }
        } else {
            int n = 0;
            for (const auto& r : it->second.result.profiles.regions)
                if (r.depth % 2 == 0) ++n, reg = &r;
            if (n != 1) {
                c.error(Error("REGEN_LOFT_SECTION").with("id", sid).with("actual", double(n)), sub);
                continue;
            }
        }
        if (!reg->holes.empty()) {
            c.error(Error("REGEN_LOFT_SECTION").with("id", sid).with("detail", std::string("holes")), sub);
            continue;
        }
        profiles.push_back(toKernelProfile(*reg, it->second.frame));
        if (sec.contains("start") && sec["start"].is_string()) {
            const auto& P = it->second.result.state.points;
            const auto pt = P.find(sec["start"].get<std::string>());
            if (pt == P.end()) {
                c.error(Error("REGEN_LOFT_SECTION").with("id", sid).with("detail", std::string("start")), sub + "/start");
                continue;
            }
            profiles.back().start = it->second.frame.toWorld(pt->second);
        }
    }
    if (c.hasError()) return finish(c, input);
    const bool hasGuides = d.contains("guides") && d["guides"].is_array() && !d["guides"].empty();
    if (d.contains("centerline") || hasGuides) {
        auto centre = [](const kernel::Profile& p) {
            Point3 s = Point3::Zero();
            int n = 0;
            for (const auto& sg : p.outer.segments) s += sg.kind == kernel::Segment3::Kind::Line ? sg.p1 : sg.center, ++n;
            return Point3(s / std::max(1, n));
        };
        const Point3 c0 = centre(profiles.front()), c1 = centre(profiles.back());
        std::vector<kernel::PathSegment> spine;
        if (d.contains("centerline")) {
            const std::string cid = d["centerline"].value("sketch", std::string());
            const auto it = input->sketches.find(cid);
            if (it == input->sketches.end()) {
                c.error(Error("REGEN_INPUT_ERROR").with("id", cid), "/centerline/sketch");
                return finish(c, input);
            }
            const auto cf = c.d.active().find(cid);
            std::vector<approx::Curve3> splines;
            if (cf && cf->sketchData())
                for (const auto& e : cf->sketchData()->entities)
                    if (!e.construction && (sketch::isSplineType(e.type) || sketch::isEllipseType(e.type))) {
                        auto cv = sketchCurve3(e, it->second, LOFT_CENTERLINE_CURVE_TOL);
                        if (!cv) continue;
                        if (!*cv) {
                            c.error(cv->error(), "/centerline");
                            return finish(c, input);
                        }
                        splines.push_back(std::move(**cv));
                    }
            if (!splines.empty()) {
                if (splines.size() > 1 || !it->second.curves.empty()) {
                    c.error(Error("REGEN_LOFT_CENTERLINE").with("detail", std::string("not a single chain")), "/centerline");
                    return finish(c, input);
                }
                approx::Curve3 cv = std::move(splines.front());
                if (cv.closed) {
                    c.error(Error("REGEN_LOFT_CENTERLINE").with("detail", std::string("closed curve")), "/centerline");
                    return finish(c, input);
                }
                if ((approx::eval(cv, cv.t1()) - c0).norm() < (approx::eval(cv, cv.t0()) - c0).norm()) {
                    const double sum = cv.U.front() + cv.U.back();
                    std::reverse(cv.P.begin(), cv.P.end());
                    for (auto& u : cv.U) u = sum - u;
                    std::reverse(cv.U.begin(), cv.U.end());
                }
                auto cross = [&](const Plane& pl, double from) -> std::optional<double> {
                    auto h = [&](double t) { return pl.normal.dot(approx::eval(cv, t) - pl.origin); };
                    const int n = LOFT_CENTERLINE_SAMPLES;
                    double ta = from, ha = h(ta);
                    if (std::abs(ha) <= LOFT_GUIDE_TOL) return ta;
                    for (int k = 1; k <= n; ++k) {
                        double tb = from + (cv.t1() - from) * k / n;
                        const double hb = h(tb);
                        if (std::abs(hb) <= LOFT_GUIDE_TOL) return tb;
                        if ((ha < 0) != (hb < 0)) {
                            for (int it2 = 0; it2 < 80; ++it2) {
                                const double tm = (ta + tb) / 2, hm = h(tm);
                                if ((ha < 0) == (hm < 0)) ta = tm, ha = hm;
                                else tb = tm;
                            }
                            return (ta + tb) / 2;
                        }
                        ta = tb, ha = hb;
                    }
                    return std::nullopt;
                };
                std::optional<double> u0 = cross(profiles.front().plane, cv.t0()), u1;
                if (u0) u1 = cross(profiles.back().plane, *u0 + 1e-9 * (cv.t1() - cv.t0()));
                for (size_t i = 0; i < profiles.size(); ++i) {
                    const bool off = !u0 || !u1 || (i > 0 && i + 1 < profiles.size() && !cross(profiles[i].plane, *u0));
                    if ((i == 0 && !u0) || (i + 1 == profiles.size() && !u1) || (i > 0 && i + 1 < profiles.size() && off)) {
                        c.error(Error("REGEN_LOFT_CENTERLINE").with("detail", "section " + std::to_string(i + 1) + " off the centerline").with("actual", double(i + 1)),
                                "/sections/" + std::to_string(i));
                        return finish(c, input);
                    }
                }
                kernel::PathSegment ps;
                ps.id = "axis";
                ps.degree = cv.p, ps.poles = cv.P, ps.knots = cv.U, ps.t0 = *u0, ps.t1 = *u1;
                ps.a = approx::eval(cv, *u0), ps.b = approx::eval(cv, *u1);
                spine.push_back(ps);
            }
            auto [ch, why] = splines.empty() ? chainCurves(it->second.curves, [&](const Point3& q) { return (q - c0).norm(); })
                                             : std::pair<std::vector<kernel::PathSegment>, std::string>{};
            if (!why.empty()) {
                c.error(Error("REGEN_LOFT_CENTERLINE").with("detail", why), "/centerline");
                return finish(c, input);
            }
            if (splines.empty()) spine = trimChain(ch, profiles.front().plane, profiles.back().plane);
            if (spine.empty()) {
                c.error(Error("REGEN_LOFT_CENTERLINE").with("detail", "section " + std::to_string(profiles.size()) + " off the centerline")
                            .with("actual", double(profiles.size())),
                        "/sections/" + std::to_string(profiles.size() - 1));
                return finish(c, input);
            }
            const auto pts = splines.empty() ? chainPoints(spine, LOFT_GUIDE_ARC_POINTS) : std::vector<Point3>{};
            for (size_t i = 0; i < profiles.size() && splines.empty(); ++i) {
                const Plane& pl = profiles[i].plane;
                bool crosses = false;
                for (size_t k = 0; k + 1 < pts.size() && !crosses; ++k) {
                    const double h0 = pl.normal.dot(pts[k] - pl.origin), h1 = pl.normal.dot(pts[k + 1] - pl.origin);
                    crosses = std::abs(h0) <= LOFT_GUIDE_TOL || std::abs(h1) <= LOFT_GUIDE_TOL || (h0 < 0) != (h1 < 0);
                }
                if (!crosses) {
                    c.error(Error("REGEN_LOFT_CENTERLINE").with("detail", "section " + std::to_string(i + 1) + " off the centerline").with("actual", double(i + 1)),
                            "/sections/" + std::to_string(i));
                    return finish(c, input);
                }
            }
        } else {
            kernel::PathSegment ps;
            ps.id = "axis";
            ps.a = c0, ps.b = c1;
            spine.push_back(ps);
        }
        kernel::SweepOptions o;
        for (size_t gi = 0; hasGuides && gi < d["guides"].size(); ++gi) {
            const std::string at = "/guides/" + std::to_string(gi);
            const std::string gid = d["guides"][gi].value("sketch", std::string());
            const auto it = input->sketches.find(gid);
            if (it == input->sketches.end()) {
                c.error(Error("REGEN_INPUT_ERROR").with("id", gid), at + "/sketch");
                return finish(c, input);
            }
            const Plane& p0 = profiles.front().plane;
            auto [ch, why] = chainCurves(it->second.curves, [&](const Point3& q) { return std::abs(p0.normal.dot(q - p0.origin)); });
            if (!why.empty()) {
                c.error(Error("REGEN_LOFT_GUIDE").with("detail", why), at);
                return finish(c, input);
            }
            std::vector<Point3> guide = chainPoints(ch, LOFT_GUIDE_ARC_POINTS);
            for (size_t i = 0; i < profiles.size(); ++i) {
                const Plane& pl = profiles[i].plane;
                bool through = false;
                for (size_t k = 0; k + 1 < guide.size() && !through; ++k) {
                    const double h0 = pl.normal.dot(guide[k] - pl.origin), h1 = pl.normal.dot(guide[k + 1] - pl.origin);
                    if ((h0 < 0) == (h1 < 0) && std::abs(h0) > LOFT_GUIDE_TOL && std::abs(h1) > LOFT_GUIDE_TOL) continue;
                    const double tt = std::abs(h1 - h0) > 1e-15 ? std::clamp(h0 / (h0 - h1), 0.0, 1.0) : 0.0;
                    const Point3 q = guide[k] + tt * (guide[k + 1] - guide[k]);
                    double dmin = 1e300;
                    for (const auto& sg : profiles[i].outer.segments) {
                        if (sg.kind == kernel::Segment3::Kind::Line) {
                            const Vec3 ab = sg.p2 - sg.p1;
                            const double u = std::clamp((q - sg.p1).dot(ab) / std::max(ab.squaredNorm(), 1e-30), 0.0, 1.0);
                            dmin = std::min(dmin, (sg.p1 + u * ab - q).norm());
                        } else if (sg.kind == kernel::Segment3::Kind::Arc || sg.kind == kernel::Segment3::Kind::Circle) {
                            const double r = sg.kind == kernel::Segment3::Kind::Circle ? sg.radius : (sg.start - sg.center).norm();
                            dmin = std::min(dmin, std::abs((q - sg.center).norm() - r));
                        }
                    }
                    through = dmin <= LOFT_GUIDE_TOL;
                }
                if (!through) {
                    c.error(Error("REGEN_LOFT_GUIDE").with("detail", "guide misses section " + std::to_string(i + 1)).with("actual", double(i + 1)), at);
                    return finish(c, input);
                }
            }
            if (gi == 0) o.guide = std::move(guide);
            else o.moreGuides.push_back(std::move(guide));
        }
        auto la = kernel::build(k_).loftAlong(profiles, spine, o, cancel);
        if (!la) {
            c.kernelError(la.error());
            return fail(c, input, cancelledOut);
        }
        const ToolBuild tool = generatedTool(c, *la);
        if (tool.ok && !noSelfIntersection(c, tool.shape, tool.bases)) return fail(c, input, cancelledOut, tool.shape);
        return commitTool(c, input, st, d["operation"].get<std::string>(), tool, cancelledOut);
    }
    auto lr = kernel::build(k_).loft(profiles, cancel);
    if (!lr) {
        c.kernelError(lr.error());
        return fail(c, input, cancelledOut);
    }
    const ToolBuild tool = generatedTool(c, *lr);
    if (tool.ok && !noSelfIntersection(c, tool.shape, tool.bases)) return fail(c, input, cancelledOut, tool.shape);
    return commitTool(c, input, st, d["operation"].get<std::string>(), tool, cancelledOut);
}

}
