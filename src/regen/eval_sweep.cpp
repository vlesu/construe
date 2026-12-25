// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"

#include "base_geom/approx.h"
#include "base_geom/geom2.h"
#include "base_geom/tolerance.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/tolerances.h"
#include "regen/regen.h"
#include "sketch/sketch3d.h"

#include <array>
#include <memory>

namespace construe::regen {

using namespace detail;

namespace {
constexpr double SWEEP_CURVE_TOL = 1e-5;
constexpr int SWEEP_PIERCE_SAMPLES = 64;
constexpr int SWEEP_GUIDE_ARC_POINTS = 24;
constexpr double SWEEP_GUIDE_TOUCH_TOL = 1e-4;
constexpr double SWEEP_DIFF_STEP = 1e-6;
constexpr double SWEEP_PIERCE_EDGE_TOL = 1e-9;
constexpr double SWEEP_PIERCE_BISECT_TOL = 1e-14;

void tangentSeam(approx::Curve3& c) {
    const int p = c.p, n = int(c.P.size()) - 1;
    if (!c.closed || n < 3 || c.U.size() != size_t(n + p + 2)) return;
    const double h0 = c.U[size_t(p + 1)] - c.U[1], h1 = c.U[size_t(n + p)] - c.U[size_t(n)];
    if (!(h0 > 0) || !(h1 > 0)) return;
    const Vec3 d0 = p / h0 * (c.P[1] - c.P[0]), d1 = p / h1 * (c.P[size_t(n)] - c.P[size_t(n - 1)]);
    const Vec3 d = (d0 + d1) / 2;
    c.P[1] = c.P[0] + d * h0 / p;
    c.P[size_t(n - 1)] = c.P[size_t(n)] - d * h1 / p;
}

Vec3 splineDerivative(const approx::Curve3& c, double t0, double t1, double t) {
    const double h = SWEEP_DIFF_STEP * std::max(1.0, t1 - t0);
    const double a = std::max(t0, t - h), b = std::min(t1, t + h);
    return (approx::eval(c, b) - approx::eval(c, a)) / (b - a);
}
double outlineDistance(const sketch::Region& r, const Point2& q) {
    double best = 1e300;
    for (const auto& sg : r.outer.segments) {
        double dd = 1e300;
        if (sg.kind == sketch::Segment::Kind::Line) {
            dd = geom2::distToSegment(q, sg.p1, sg.p2);
        } else if (sg.kind == sketch::Segment::Kind::Circle) {
            dd = std::abs((q - sg.center).norm() - sg.radius);
        } else if (sg.kind == sketch::Segment::Kind::Arc) {
            const double rad = (sg.start - sg.center).norm();
            const double span = geom2::arcSweep(sg.center, sg.start, sg.end), at = geom2::arcSweep(sg.center, sg.start, q);
            dd = at <= span ? std::abs((q - sg.center).norm() - rad) : std::min((q - sg.start).norm(), (q - sg.end).norm());
        } else {
            dd = std::min((q - sg.start).norm(), (q - sg.end).norm());
        }
        best = std::min(best, dd);
    }
    return best;
}

std::pair<std::vector<Point3>, std::string> guidePoints(const std::vector<WorldCurve>& curves, const Plane& pf) {
    auto height = [&](const Point3& q) { return std::abs(pf.normal.dot(q - pf.origin)); };
    auto [ch, why] = chainCurves(curves, height);
    if (!why.empty()) return {{}, why == "closed curve" ? std::string("closed guide") : why == "empty" ? std::string("empty guide") : why};
    if (height(ch.front().a) > SWEEP_JOIN_TOL) return {{}, "guide does not start on profile plane"};
    return {chainPoints(ch, SWEEP_GUIDE_ARC_POINTS), {}};
}

double segLength(const kernel::PathSegment& s) {
    if (s.spline()) {
        approx::Curve3 cv;
        cv.p = s.degree, cv.P = s.poles, cv.U = s.knots;
        const int n = SWEEP_PIERCE_SAMPLES * std::max<int>(1, int(s.poles.size()) - s.degree);
        double len = 0;
        Point3 prev = approx::eval(cv, s.t0);
        for (int k = 1; k <= n; ++k) {
            const Point3 q = approx::eval(cv, s.t0 + (s.t1 - s.t0) * k / n);
            len += (q - prev).norm(), prev = q;
        }
        return len;
    }
    if (!s.arc) return (s.b - s.a).norm();
    const Vec3 ra = s.a - s.center, rb = s.b - s.center;
    return ra.norm() * geom2::sweepFromSinCos(s.axis.dot(ra.cross(rb)), ra.dot(rb));
}
}

EvalPtr RegenEngine::evalSweep(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    [[maybe_unused]] const doc::Feature& f = c.f;
    [[maybe_unused]] const Cancel* cancel = c.cancel;
    const Json& d = f.pattern()->def();
    const std::string skId = d["sketch"];
    const SketchEntry* se = detail::sketchOf(c, *input, skId);
    if (!se) return finish(c, input);
    const auto regions = detail::selectRegions(c, *se, profilesFromJson(d), skId);
    if (regions.empty()) return finish(c, input);
    kernel::SweepOptions opt;
    if (d.contains("twist") && d["twist"].is_object()) {
        const Json& tw = d["twist"];
        const bool byTurns = tw.contains("turns");
        const std::string sub = byTurns ? "/twist/turns" : "/twist/angle";
        const auto v = byTurns ? c.field(tw["turns"].get<std::string>(), expr::DIMLESS, sub) : c.field(tw["angle"].get<std::string>(), expr::ANGLE, sub);
        if (!v) return finish(c, input);
        opt.twist = byTurns ? *v * 2 * PI : *v;
        if (!(std::abs(opt.twist) <= kernel::KERNEL_SWEEP_MAX_TWIST)) {
            c.badValue("twist", *v, sub);
            return finish(c, input);
        }
    }
    opt.fixedOrientation = d.value("orientation", std::string()) == "fixed";
    if (d.contains("guides") && d["guides"].is_array() && !d["guides"].empty()) {
        auto guideError = [&](const char* detail, const std::string& sub) {
            c.error(Error("REGEN_SWEEP_GUIDE").with("detail", std::string(detail)), sub);
            return finish(c, input);
        };
        if (d["guides"].size() > 2) return guideError("more than two guides", "/guides/2");
        if (opt.twist != 0 || opt.fixedOrientation) return guideError("guide with twist or fixed orientation", "/guides/0");
        for (size_t gi = 0; gi < d["guides"].size(); ++gi) {
            const std::string at = "/guides/" + std::to_string(gi);
            const std::string gid = d["guides"][gi].value("sketch", std::string());
            const auto git = input->sketches.find(gid);
            if (git == input->sketches.end()) {
                c.error(Error("REGEN_INPUT_ERROR").with("id", gid), at + "/sketch");
                return finish(c, input);
            }
            auto [pts, why] = guidePoints(git->second.curves, se->frame);
            if (!why.empty()) return guideError(why.c_str(), at);
            bool touches = false;
            for (const sketch::Region* r : regions) touches = touches || outlineDistance(*r, se->frame.toLocal(pts.front())) <= SWEEP_GUIDE_TOUCH_TOL;
            if (!touches) return guideError("guide does not touch profile", at);
            if (gi == 1 && (pts.front() - opt.guide.front()).norm() <= SWEEP_GUIDE_TOUCH_TOL) return guideError("guides start at one point", at);
            if (gi == 0) opt.guide = std::move(pts);
            else opt.moreGuides.push_back(std::move(pts));
        }
    }
    const bool withOptions = opt.twist != 0 || opt.fixedOrientation || !opt.guide.empty();
    struct PathSeg {
        std::string id;
        bool arc = false;
        Point3 a, b, center;
        Vec3 axis = Vec3::UnitZ();
        std::shared_ptr<const approx::Curve3> sp;
        double t0 = 0, t1 = 0;
        bool full = false;
    };
    auto circleSeg = [](const std::string& id, const Point3& center, const Vec3& axis, double r, const Vec3& start) {
        Vec3 u = start - axis * axis.dot(start);
        if (u.norm() <= DEGENERATE_EPS) u = axis.unitOrthogonal();
        PathSeg s;
        s.id = id, s.arc = true, s.full = true, s.center = center, s.axis = axis;
        s.a = s.b = center + r * u.normalized();
        return s;
    };
    auto splineSeg = [](const std::string& id, approx::Curve3 cv) {
        PathSeg s;
        s.id = id;
        tangentSeam(cv);
        s.t0 = cv.t0(), s.t1 = cv.t1();
        s.sp = std::make_shared<const approx::Curve3>(std::move(cv));
        s.a = approx::eval(*s.sp, s.t0), s.b = approx::eval(*s.sp, s.t1);
        if (s.sp->closed) s.b = s.a;
        return s;
    };
    std::vector<PathSeg> segs;
    auto pathError = [&](const char* detail) { c.error(Error("REGEN_SWEEP_PATH").with("detail", std::string(detail)), "/path"); };
    const Json& path = d["path"];
    if (path.contains("feature")) {
        const std::string cid = path["feature"].is_string() ? path["feature"].get<std::string>() : std::string();
        const auto cit = input->curves.find(cid);
        if (cit == input->curves.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", cid), "/path/feature");
            return finish(c, input);
        }
        segs.push_back(splineSeg(cid, cit->second));
    } else if (path.contains("sketch")) {
        const std::string pid = path["sketch"];
        auto it = input->sketches.find(pid);
        const auto pf = c.d.active().find(pid);
        if (it == input->sketches.end() || !pf || (!pf->sketchData() && !it->second.space)) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", pid), "/path/sketch");
            return finish(c, input);
        }
        if (it->second.space) {
            for (const WorldCurve& cv : it->second.curves)
                segs.push_back({cv.id, cv.kind == WorldCurve::Kind::Arc, cv.a, cv.b, cv.center, cv.axis, {}, 0, 0});
            for (const auto& cv : it->second.space->curves)
                if (!cv.construction && cv.type == sketch3d::EntityType::Spline) segs.push_back(splineSeg(cv.id, cv.spline));
        }
        std::vector<PathSeg> curved;
        const std::vector<sketch::Entity> noEntities;
        const auto& pathEntities = pf->sketchData() ? pf->sketchData()->entities : noEntities;
        for (const auto& e : pathEntities)
            if (!e.construction && (sketch::isSplineType(e.type) || sketch::isEllipseType(e.type))) {
                auto cv = sketchCurve3(e, it->second, SWEEP_CURVE_TOL);
                if (!cv) continue;
                if (!*cv) {
                    c.error(cv->error(), "/path");
                    return finish(c, input);
                }
                curved.push_back(splineSeg(e.id, std::move(**cv)));
            }
        const Plane& sf = it->second.frame;
        for (const WorldCurve& cv : it->second.space ? std::vector<WorldCurve>{} : it->second.curves) {
            if (cv.kind == WorldCurve::Kind::Circle) segs.push_back(circleSeg(cv.id, cv.center, cv.axis, cv.radius, sf.x));
            else segs.push_back({cv.id, cv.kind == WorldCurve::Kind::Arc, cv.a, cv.b, cv.center, cv.axis, {}, 0, 0});
        }
        std::vector<std::string> unsupported;
        for (const auto& e : pathEntities) {
            if (e.construction || e.type != sketch::EntityType::Projected) continue;
            const auto pit = it->second.projections.find(e.id);
            if (pit == it->second.projections.end()) continue;
            const sketch::Projection& g = pit->second;
            auto W = [&](double x, double y) { return sf.toWorld(Point2(x, y)); };
            using PK = sketch::Projection::Kind;
            if (g.kind == PK::Line) segs.push_back({e.id, false, W(g.x1, g.y1), W(g.x2, g.y2), {}, sf.normal, {}, 0, 0});
            else if (g.kind == PK::Arc) segs.push_back({e.id, true, W(g.sx, g.sy), W(g.ex, g.ey), W(g.cx, g.cy), sf.normal, {}, 0, 0});
            else if (g.kind == PK::Circle) segs.push_back(circleSeg(e.id, W(g.cx, g.cy), sf.normal, g.r, sf.x));
            else if (g.kind != PK::Point) unsupported.push_back(e.id);
        }
        if (!unsupported.empty()) {
            c.error(Error("REGEN_SWEEP_PATH").with("detail", std::string("unsupported curve")).with("ids", unsupported), "/path");
            return finish(c, input);
        }
        for (auto& sg : curved) segs.push_back(std::move(sg));
    } else {
        std::vector<std::string> lost, ambiguous;
        int k = 0;
        for (const auto& j : path["edges"]) {
            ++k;
            const std::string name = j;
            const PartState& src = refStateOf(*input, Json{{"edge", name}});
            auto rr = resolveRef(k_, src, name, naming::EntityKind::Edge, SplitPolicy::All);
            if (rr.fate == naming::RefFate::Lost) {
                lost.push_back(name);
                continue;
            }
            if (rr.fate == naming::RefFate::Ambiguous) {
                ambiguous.push_back(name);
                continue;
            }
            for (auto& m : rr.warnings) c.messages.push_back(std::move(m));
            for (size_t part = 0; part < rr.entities.size(); ++part) {
                const auto& ee = src.names.edges.at(rr.entities[part].index);
                const kernel::Shape& sh = src.bodies.at(ee.body).shape;
                const auto cv = kernel::geometry(k_).edgeCurve(sh, ee.logical);
                const std::string sid = "q" + std::to_string(k) + (part ? "@" + std::to_string(part + 1) : std::string());
                if (cv.kind == kernel::CurveInfo::Kind::Line) {
                    segs.push_back({sid, false, cv.p1, cv.p2, {}, {}, {}, 0, 0});
                } else if (cv.kind == kernel::CurveInfo::Kind::Circle && cv.closed) {
                    const Vec3 ax = cv.axis.normalized();
                    segs.push_back(circleSeg(sid, cv.center, ax, cv.radius, ax.unitOrthogonal()));
                } else if (cv.kind == kernel::CurveInfo::Kind::Circle && !cv.closed) {
                    const auto ct = kernel::canonicalTopology(k_, sh);
                    const auto& ends = ct.logicalEdges.at(size_t(ee.logical)).ends;
                    if (ends.size() != 2) {
                        pathError("unsupported curve");
                        return finish(c, input);
                    }
                    PathSeg s{sid, true, kernel::measure(k_).vertexPoint(sh, ends[0]), kernel::measure(k_).vertexPoint(sh, ends[1]), cv.center, cv.axis.normalized(), {}, 0, 0};
                    const Point3 g = kernel::measure(k_).edgeCentroid(sh, ee.logical);
                    const Vec3 ra = s.a - s.center, rb = s.b - s.center;
                    const double phi = geom2::sweepFromSinCos(s.axis.dot(ra.cross(rb)), ra.dot(rb));
                    const Vec3 mid = Eigen::AngleAxisd(phi / 2, s.axis) * ra;
                    if ((g - s.center).dot(mid) < 0) s.axis = -s.axis;
                    segs.push_back(s);
                } else {
                    auto ev = kernel::geometry(k_).edgeEvaluator(sh, ee.logical);
                    if (!ev || !*ev || (*ev)->dim != 1) {
                        pathError("unsupported curve");
                        return finish(c, input);
                    }
                    const std::shared_ptr<const kernel::GeometryEvaluator> evc = *ev;
                    auto at = [evc](double t) -> Result<Point3> {
                        const double prm[2] = {t, 0};
                        Point3 p;
                        std::array<Vec3, 2> d1;
                        std::array<Vec3, 3> d2;
                        if (!evc->eval(prm, p, d1, d2)) return Error("PARAM_EVAL").with("t", t);
                        return p;
                    };
                    auto fit = approx::approximateCurve(at, evc->lo[0], evc->hi[0], SWEEP_CURVE_TOL);
                    if (!fit) {
                        c.error(fit.error(), "/path");
                        return finish(c, input);
                    }
                    segs.push_back(splineSeg(sid, std::move(*fit)));
                }
            }
        }
        if (!lost.empty()) c.error(Error("REGEN_REF_LOST").with("ids", lost), "/path/edges");
        else if (!ambiguous.empty()) c.error(Error("REGEN_REF_AMBIGUOUS").with("ids", ambiguous), "/path/edges");
        if (c.hasError()) return finish(c, input);
    }
    if (segs.empty()) {
        pathError("not a single chain");
        return finish(c, input);
    }
    std::vector<Point3> nodes;
    auto nodeOf = [&](const Point3& p) {
        for (size_t i = 0; i < nodes.size(); ++i)
            if ((nodes[i] - p).norm() <= SWEEP_JOIN_TOL) return int(i);
        nodes.push_back(p);
        return int(nodes.size()) - 1;
    };
    std::vector<std::pair<int, int>> ends;
    std::vector<int> degree;
    for (const auto& s : segs) {
        const int na = nodeOf(s.a), nb = nodeOf(s.b);
        ends.push_back({na, nb});
        degree.resize(nodes.size(), 0);
        ++degree[size_t(na)], ++degree[size_t(nb)];
    }
    std::vector<int> terminal;
    for (size_t i = 0; i < degree.size(); ++i) {
        if (degree[i] > 2) {
            pathError("not a single chain");
            return finish(c, input);
        }
        if (degree[i] == 1) terminal.push_back(int(i));
    }
    const bool closed = terminal.empty();
    if (!closed && terminal.size() != 2) {
        pathError("not a single chain");
        return finish(c, input);
    }
    const Plane& pf = se->frame;
    auto onPlane = [&](const Point3& q) { return std::abs(pf.normal.dot(q - pf.origin)) <= SWEEP_JOIN_TOL; };
    Point3 g = Point3::Zero();
    {
        int cnt = 0;
        for (const auto& sg : regions.front()->outer.segments) {
            g += pf.toWorld(sg.kind == sketch::Segment::Kind::Line ? sg.p1 : sg.kind == sketch::Segment::Kind::Spline ? sg.start : sg.center);
            ++cnt;
        }
        g /= std::max(1, cnt);
    }
    int startNode = -1;
    if (!closed) {
        const bool on0 = onPlane(nodes[size_t(terminal[0])]), on1 = onPlane(nodes[size_t(terminal[1])]);
        if (on0 && on1) startNode = (nodes[size_t(terminal[0])] - g).norm() <= (nodes[size_t(terminal[1])] - g).norm() ? terminal[0] : terminal[1];
        else if (on0) startNode = terminal[0];
        else if (on1) startNode = terminal[1];
    }
    if (startNode < 0) {
        double best = 1e300;
        for (size_t i = 0; i < nodes.size(); ++i)
            if (onPlane(nodes[i]) && (nodes[i] - g).norm() < best) best = (nodes[i] - g).norm(), startNode = int(i);
        if (startNode < 0) {
            int segAt = -1;
            Point3 at = Point3::Zero();
            double atT = 0;
            for (size_t i = 0; i < segs.size(); ++i) {
                const PathSeg& sg = segs[i];
                std::vector<Point3> hits;
                std::vector<double> hitT;
                if (sg.sp) {
                    auto h = [&](double t) { return pf.normal.dot(approx::eval(*sg.sp, t) - pf.origin); };
                    const int n = SWEEP_PIERCE_SAMPLES * std::max<int>(1, int(sg.sp->P.size()) - sg.sp->p);
                    const double span = sg.t1 - sg.t0, edge = SWEEP_PIERCE_EDGE_TOL * std::max(1.0, span);
                    for (int k = 0; k < n; ++k) {
                        double lo = sg.t0 + span * k / n, hi = sg.t0 + span * (k + 1) / n;
                        double hl = h(lo), hh = h(hi);
                        if ((hl > 0) == (hh > 0) || hl == 0) continue;
                        for (int it2 = 0; it2 < 100 && hi - lo > SWEEP_PIERCE_BISECT_TOL * std::max(1.0, span); ++it2) {
                            const double mid = (lo + hi) / 2, hm = h(mid);
                            if ((hm > 0) == (hl > 0)) lo = mid, hl = hm;
                            else hi = mid;
                        }
                        const double t = (lo + hi) / 2;
                        if (t > sg.t0 + edge && t < sg.t1 - edge) hits.push_back(approx::eval(*sg.sp, t)), hitT.push_back(t);
                    }
                } else if (!sg.arc) {
                    const double den = pf.normal.dot(sg.b - sg.a);
                    if (std::abs(den) > DEGENERATE_EPS) {
                        const double t = pf.normal.dot(pf.origin - sg.a) / den;
                        if (t > 0 && t < 1) hits.push_back(sg.a + t * (sg.b - sg.a));
                    }
                } else {
                    const Vec3 u = sg.a - sg.center, v = sg.axis.cross(u);
                    const double A = pf.normal.dot(u), B = pf.normal.dot(v), C = pf.normal.dot(pf.origin - sg.center);
                    const double R = std::hypot(A, B);
                    const Vec3 rb = sg.b - sg.center;
                    const double span = sg.full ? 2 * PI : geom2::sweepFromSinCos(sg.axis.dot(u.cross(rb)), u.dot(rb));
                    if (R > DEGENERATE_EPS && std::abs(C) <= R)
                        for (double sgn : {1.0, -1.0}) {
                            double th = std::atan2(B, A) + sgn * std::acos(std::clamp(C / R, -1.0, 1.0));
                            th = std::fmod(th + 4 * PI, 2 * PI);
                            if (th > SWEEP_PIERCE_ANGLE_TOL && th < span - SWEEP_PIERCE_ANGLE_TOL) hits.push_back(sg.center + std::cos(th) * u + std::sin(th) * v);
                        }
                }
                for (size_t hk = 0; hk < hits.size(); ++hk)
                    if ((hits[hk] - g).norm() < best) best = (hits[hk] - g).norm(), segAt = int(i), at = hits[hk], atT = hk < hitT.size() ? hitT[hk] : 0;
            }
            if (segAt >= 0 && segs[size_t(segAt)].full) {
                segs[size_t(segAt)].a = segs[size_t(segAt)].b = at;
                startNode = ends[size_t(segAt)].first;
                nodes[size_t(startNode)] = at;
            } else if (segAt >= 0) {
                PathSeg p1 = segs[size_t(segAt)], p2 = segs[size_t(segAt)];
                p1.id += "_1", p1.a = at;
                p2.id += "_2", p2.b = at;
                if (p1.sp) p1.t0 = atT, p2.t1 = atT;
                segs[size_t(segAt)] = p1;
                segs.push_back(p2);
                nodes.push_back(at);
                startNode = int(nodes.size()) - 1;
                const auto old = ends[size_t(segAt)];
                ends[size_t(segAt)] = {startNode, old.second};
                ends.push_back({old.first, startNode});
            }
        }
    }
    const bool midStart = !closed && startNode >= 0 && std::find(terminal.begin(), terminal.end(), startNode) == terminal.end();
    if (startNode < 0) {
        pathError("path does not start on profile plane");
        return finish(c, input);
    }
    struct Step {
        const PathSeg* s;
        Point3 from, to;
        Vec3 axis;
        bool fwd = true;
    };
    auto leaving = [](const PathSeg& s, bool fromA) -> Vec3 {
        if (s.sp) {
            const Vec3 v = splineDerivative(*s.sp, s.t0, s.t1, fromA ? s.t0 : s.t1).normalized();
            return fromA ? v : Vec3(-v);
        }
        const Point3 p = fromA ? s.a : s.b;
        return !s.arc ? Vec3((fromA ? s.b - s.a : s.a - s.b).normalized()) : Vec3((fromA ? s.axis : Vec3(-s.axis)).cross(p - s.center).normalized());
    };
    std::vector<Step> chain;
    std::vector<bool> used(segs.size(), false);
    int at = startNode;
    int first = -1;
    if (closed) {
        double best = -1;
        for (size_t i = 0; i < segs.size(); ++i) {
            if (ends[i].first != at && ends[i].second != at) continue;
            const PathSeg& s = segs[i];
            const bool fwd = ends[i].first == at;
            const Vec3 t = leaving(s, fwd);
            const double k = std::abs(t.dot(pf.normal));
            if (k > best + DEGENERATE_EPS) best = k, first = int(i);
        }
    }
    size_t half2 = 0;
    for (size_t n = 0; n < segs.size(); ++n) {
        int next = n == 0 ? first : -1;
        for (size_t i = 0; i < segs.size() && next < 0; ++i)
            if (!used[i] && (ends[i].first == at || ends[i].second == at)) next = int(i);
        if (next < 0 && midStart && half2 == 0) {
            half2 = chain.size();
            at = startNode;
            for (size_t i = 0; i < segs.size() && next < 0; ++i)
                if (!used[i] && (ends[i].first == at || ends[i].second == at)) next = int(i);
        }
        if (next < 0) {
            pathError("not a single chain");
            return finish(c, input);
        }
        used[size_t(next)] = true;
        const PathSeg& s = segs[size_t(next)];
        const bool fwd = ends[size_t(next)].first == at;
        chain.push_back({&s, fwd ? s.a : s.b, fwd ? s.b : s.a, fwd ? s.axis : Vec3(-s.axis), fwd});
        at = fwd ? ends[size_t(next)].second : ends[size_t(next)].first;
    }
    auto tangentStart = [&](const Step& st) -> Vec3 { return leaving(*st.s, st.fwd); };
    auto tangentEnd = [&](const Step& st) -> Vec3 { return -leaving(*st.s, !st.fwd); };
    if (midStart && (half2 == 0 || half2 >= chain.size())) {
        pathError("not a single chain");
        return finish(c, input);
    }
    const Vec3 t0 = tangentStart(chain.front());
    const bool normalStart = t0.cross(pf.normal).norm() <= SWEEP_ANGLE_TOL;
    if (std::abs(t0.dot(pf.normal)) < SWEEP_MIN_PROFILE_SIN || (midStart && std::abs(tangentStart(chain[half2]).dot(pf.normal)) < SWEEP_MIN_PROFILE_SIN)) {
        pathError("profile not normal to path");
        return finish(c, input);
    }
    if (closed && opt.twist != 0 && std::abs(std::remainder(opt.twist, 2 * PI)) > SWEEP_ANGLE_TOL) {
        c.error(Error("REGEN_SWEEP_TWIST"), d["twist"].contains("turns") ? "/twist/turns" : "/twist/angle");
        return finish(c, input);
    }
    if (midStart && !opt.guide.empty()) {
        c.error(Error("REGEN_SWEEP_GUIDE").with("detail", std::string("guide with a path through the profile")), "/guides/0");
        return finish(c, input);
    }
    bool smooth = true;
    for (size_t i = 1; i < chain.size(); ++i) {
        if (midStart && i == half2) continue;
        const Vec3 t1 = tangentEnd(chain[i - 1]), t2 = tangentStart(chain[i]);
        if (t1.cross(t2).norm() > SWEEP_ANGLE_TOL || t1.dot(t2) <= 0) smooth = false;
        if (t1.dot(t2) < -1 + SWEEP_ANGLE_TOL) {
            pathError("path not smooth");
            return finish(c, input);
        }
    }
    const bool anySpline = std::any_of(chain.begin(), chain.end(), [](const Step& stp) { return stp.s->sp != nullptr; });
    auto kernelPath = [&](size_t from, size_t to) {
        std::vector<kernel::PathSegment> kp;
        for (size_t si = from; si < to; ++si) {
            const Step& stp = chain[si];
            kernel::PathSegment ps;
            ps.id = stp.s->id, ps.arc = stp.s->arc, ps.a = stp.from, ps.b = stp.to, ps.center = stp.s->center, ps.axis = stp.axis;
            if (const auto& sp = stp.s->sp) {
                ps.arc = false;
                ps.degree = sp->p;
                ps.poles = sp->P;
                ps.knots = sp->U;
                ps.t0 = stp.s->t0, ps.t1 = stp.s->t1;
                if (!stp.fwd) {
                    const double sum = sp->U.front() + sp->U.back();
                    std::reverse(ps.poles.begin(), ps.poles.end());
                    for (auto& u : ps.knots) u = sum - u;
                    std::reverse(ps.knots.begin(), ps.knots.end());
                    ps.t0 = sum - stp.s->t1, ps.t1 = sum - stp.s->t0;
                }
            }
            kp.push_back(ps);
        }
        return kp;
    };
    auto wholeSweep = [&] {
        auto kp = kernelPath(0, chain.size());
        if (closed) kp.back().b = kp.front().a;
        const ToolBuild total = buildTool(c, regions, [&](const sketch::Region& r) { return kernel::build(k_).pipeSweepWith(toKernelProfile(r, pf), kp, opt, cancel); });
        if (total.ok && !noSelfIntersection(c, total.shape, total.bases)) return fail(c, input, cancelledOut, total.shape);
        return commitTool(c, input, st, d["operation"].get<std::string>(), total, cancelledOut);
    };
    if (closed || !smooth || !normalStart || anySpline || withOptions || midStart) {
        if (!midStart) return wholeSweep();
        const auto kp1 = kernelPath(0, half2), kp2 = kernelPath(half2, chain.size());
        double l1 = 0, l2 = 0;
        for (const auto& s : kp1) l1 += segLength(s);
        for (const auto& s : kp2) l2 += segLength(s);
        kernel::SweepOptions o1 = opt, o2 = opt;
        o1.twist = opt.twist * l1 / std::max(l1 + l2, DEGENERATE_EPS);
        o2.twist = -opt.twist * l2 / std::max(l1 + l2, DEGENERATE_EPS);
        ToolBuild total = buildTool(c, regions, [&](const sketch::Region& r) { return kernel::build(k_).pipeSweepWith(toKernelProfile(r, pf), kp1, o1, cancel); });
        ToolBuild other = total.ok ? buildTool(c, regions, [&](const sketch::Region& r) { return kernel::build(k_).pipeSweepWith(toKernelProfile(r, pf), kp2, o2, cancel); })
                                   : ToolBuild{};
        if (total.ok && other.ok) {
            const std::string cs = f.id() + ".cap(start)", ce = f.id() + ".cap(end)", cm = f.id() + ".cap(mid)";
            for (auto& b : other.bases)
                for (const auto& [from, to] : {std::pair{cs, cm}, std::pair{ce, cs}})
                    for (size_t pos = b.find(from); pos != std::string::npos; pos = b.find(from, pos + to.size())) b.replace(pos, from.size(), to);
            for (auto& b : total.bases)
                for (size_t pos = b.find(cs); pos != std::string::npos; pos = b.find(cs, pos + cm.size())) b.replace(pos, cs.size(), cm);
            if (!uniteInto(c, total, other)) total.ok = false;
        } else {
            total.ok = false;
        }
        if (total.ok && !noSelfIntersection(c, total.shape, total.bases)) return fail(c, input, cancelledOut, total.shape);
        return commitTool(c, input, st, d["operation"].get<std::string>(), total, cancelledOut);
    }
    const size_t piecesMessages = c.messages.size();
    Plane cur = pf;
    ToolBuild total;
    for (size_t i = 0; i < chain.size(); ++i) {
        const Step& stp = chain[i];
        ToolBuild piece;
        if (!stp.s->arc) {
            const Vec3 t = stp.to - stp.from;
            kernel::Extent ext;
            ext.kind = kernel::Extent::Kind::Blind;
            ext.depth = t.norm();
            const bool rev = cur.normal.dot(t) < 0;
            piece = buildTool(c, regions, [&](const sketch::Region& r) { return kernel::build(k_).extrude(toKernelProfile(r, cur), ext, rev, c.cancel); });
            cur.origin += t;
        } else {
            const Vec3 ra = stp.from - stp.s->center, rb = stp.to - stp.s->center;
            const double ang = geom2::sweepFromSinCos(stp.axis.dot(ra.cross(rb)), ra.dot(rb));
            kernel::Axis ax{stp.s->center, stp.axis};
            kernel::RevolveExtent ext{kernel::RevolveExtent::Kind::Angle, ang};
            piece = buildTool(c, regions, [&](const sketch::Region& r) { return kernel::build(k_).revolve(toKernelProfile(r, cur), ax, ext, c.cancel); });
            const Eigen::AngleAxisd rot(ang, stp.axis);
            cur.origin = stp.s->center + rot * (cur.origin - stp.s->center);
            cur.x = rot * cur.x, cur.y = rot * cur.y, cur.normal = rot * cur.normal;
        }
        if (!piece.ok) {
            if (c.cancelled) return fail(c, input, cancelledOut);
            c.messages.erase(c.messages.begin() + std::ptrdiff_t(piecesMessages), c.messages.end());
            return wholeSweep();
        }
        suffixSides(piece.bases, f.id(), stp.s->id);
        if (!uniteInto(c, total, piece)) {
            if (c.cancelled) return fail(c, input, cancelledOut);
            c.messages.erase(c.messages.begin() + std::ptrdiff_t(piecesMessages), c.messages.end());
            return wholeSweep();
        }
    }
    if (total.ok && !noSelfIntersection(c, total.shape, total.bases)) return fail(c, input, cancelledOut, total.shape);
    return commitTool(c, input, st, d["operation"].get<std::string>(), total, cancelledOut);
}

}
