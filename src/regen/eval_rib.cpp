// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "regen/thin_profile.h"

#include "base_geom/geom2.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_topology.h"
#include "regen/regen.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>

namespace construe::regen {

using namespace detail;

namespace {

constexpr double RIB_BOX_REL_TOL = 1e-6;
constexpr double RIB_TOUCH_TOL = 1e-5;
constexpr int RIB_PROBES = 8;
constexpr double RIB_DRAFT_MIN_EDGE = 1e-6;
constexpr int RIB_RAY_STEPS = 400;
constexpr double RIB_CLIP_MIN_COS = 1e-3;
constexpr double RIB_CLIP_REL_TOL = 1e-9;

BBox3 grown(BBox3 b, double tol) {
    b.min().array() -= tol;
    b.max().array() += tol;
    return b;
}

bool inside(const BBox3& outer, const BBox3& inner) {
    return (inner.min().array() >= outer.min().array()).all() && (inner.max().array() <= outer.max().array()).all();
}

Point2 rayOnCircle(const Point2& p, const Vec2& t, const Point2& C, double R) {
    const Vec2 w = p - C;
    const double b = w.dot(t), cc = w.squaredNorm() - R * R;
    const double lam = -b + std::sqrt(std::max(0.0, b * b - cc));
    return p + lam * t;
}

std::optional<Point3> rayMeetsBody(const kernel::Kernel& k, const kernel::Shape& body, const Point3& p, const Vec3& u, double reach) {
    double t = 0;
    for (int i = 0; i < RIB_RAY_STEPS && t <= reach; ++i) {
        const Point3 q = p + t * u;
        const double d = kernel::measure(k).distanceToShape(body, q);
        if (d <= RIB_TOUCH_TOL) return q;
        t += d;
    }
    return std::nullopt;
}

struct MetFace {
    int face = -1;
    Point3 point;
    Vec3 normal;
};
std::optional<MetFace> metPlaneFace(const kernel::Kernel& k, const kernel::Shape& body, const Point3& q, const Vec3& u) {
    std::optional<MetFace> best;
    double bestDot = -RIB_CLIP_MIN_COS;
    const int faces = kernel::topology(k).counts(body).faces;
    for (int f = 0; f < faces; ++f) {
        if (kernel::geometry(k).faceSurface(body, f).kind != kernel::SurfaceInfo::Kind::Plane) continue;
        if (kernel::geometry(k).distanceToFace(body, f, q) > RIB_TOUCH_TOL) continue;
        const Vec3 nf = kernel::geometry(k).faceNormalAt(body, f, q).normalized();
        const double dot = nf.dot(u);
        if (dot < bestDot) bestDot = dot, best = MetFace{f, kernel::geometry(k).closestPointOnFace(body, f, q), nf};
    }
    return best;
}

Result<kernel::OpResult> underFacePrism(const kernel::Kernel& k, const kernel::Shape& body, const MetFace& m, double depth,
                                        const std::string& idPrefix) {
    Plane pl;
    pl.origin = m.point;
    pl.normal = Vec3(-m.normal);
    pl.x = (std::abs(pl.normal.x()) < 0.9 ? Vec3::UnitX() : Vec3::UnitY()).cross(pl.normal).normalized();
    pl.y = pl.normal.cross(pl.x);
    const kernel::Extent extent{kernel::Extent::Kind::Blind, depth, {}};
    const std::vector<int> own = kernel::topology(k).faceEdges(body, m.face);
    const auto topo = kernel::canonicalTopology(k, body);
    std::vector<int> logical;
    bool curved = false;
    for (size_t le = 0; le < topo.logicalEdges.size(); ++le) {
        const auto& edges = topo.logicalEdges[le].edges;
        if (std::none_of(edges.begin(), edges.end(), [&](int e) { return std::find(own.begin(), own.end(), e) != own.end(); })) continue;
        logical.push_back(int(le));
        curved = curved || kernel::geometry(k).edgeCurve(body, int(le)).kind != kernel::CurveInfo::Kind::Line;
    }
    kernel::Profile prof;
    prof.plane = pl;
    if (!curved) {
        double u0 = 1e300, u1 = -1e300, v0 = 1e300, v1 = -1e300;
        auto extend = [&](const Point3& p) {
            const Point2 q = pl.toLocal(p);
            u0 = std::min(u0, q.x()), u1 = std::max(u1, q.x()), v0 = std::min(v0, q.y()), v1 = std::max(v1, q.y());
        };
        for (int e : own) {
            extend(kernel::measure(k).edgeMidpoint(body, e));
            const auto [a, b] = kernel::topology(k).edgeVertices(body, e);
            if (a >= 0) extend(kernel::measure(k).vertexPoint(body, a));
            if (b >= 0) extend(kernel::measure(k).vertexPoint(body, b));
        }
        const std::vector<Point2> sq{{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
        for (int i = 0; i < 4; ++i) {
            kernel::Segment3 sg;
            sg.id = idPrefix + std::to_string(i + 1);
            sg.p1 = pl.toWorld(sq[size_t(i)]), sg.p2 = pl.toWorld(sq[size_t((i + 1) % 4)]);
            prof.outer.segments.push_back(sg);
        }
        return kernel::build(k).extrude(prof, extent, false);
    }
    struct Piece {
        kernel::Segment3 seg;
        Point2 a, b;
        bool closed = false;
    };
    std::vector<Piece> pieces;
    for (int le : logical) {
        auto c = kernel::projection(k).projectEdge(body, le, pl, true);
        if (!c) return c.error();
        Piece pc;
        kernel::Segment3& sg = pc.seg;
        using C = kernel::Curve2::Kind;
        using S = kernel::Segment3::Kind;
        const Vec3 major = (std::cos(c->angle) * pl.x + std::sin(c->angle) * pl.y).normalized();
        switch (c->kind) {
            case C::Line:
                sg.kind = S::Line, sg.p1 = pl.toWorld(c->p1), sg.p2 = pl.toWorld(c->p2), pc.a = c->p1, pc.b = c->p2;
                break;
            case C::Arc:
                sg.kind = S::Arc, sg.center = pl.toWorld(c->center), sg.radius = c->radius, sg.start = pl.toWorld(c->start),
                sg.end = pl.toWorld(c->end), pc.a = c->start, pc.b = c->end;
                break;
            case C::Circle:
                sg.kind = S::Circle, sg.center = pl.toWorld(c->center), sg.radius = c->radius, pc.closed = true;
                break;
            case C::Ellipse:
            case C::EllipseArc:
                sg.kind = c->kind == C::Ellipse ? S::Ellipse : S::EllipseArc, sg.center = pl.toWorld(c->center), sg.radius = c->radius,
                sg.minorRadius = c->minor, sg.xDir = major, sg.start = pl.toWorld(c->start), sg.end = pl.toWorld(c->end);
                pc.a = c->start, pc.b = c->end, pc.closed = c->kind == C::Ellipse;
                break;
            case C::Spline:
                sg.kind = S::Spline, sg.degree = c->spline.degree, sg.weights = c->spline.weights, sg.knots = c->spline.knots,
                sg.mults = c->spline.mults;
                for (const auto& q : c->spline.poles) sg.poles.push_back(pl.toWorld(q));
                sg.p1 = pl.toWorld(c->p1), sg.p2 = pl.toWorld(c->p2), pc.a = c->p1, pc.b = c->p2;
                break;
            default:
                continue;
        }
        pieces.push_back(pc);
    }
    std::vector<kernel::Loop3> loops;
    std::vector<bool> used(pieces.size(), false);
    for (size_t i = 0; i < pieces.size(); ++i) {
        if (used[i]) continue;
        used[i] = true;
        kernel::Loop3 loop;
        loop.segments.push_back(pieces[i].seg);
        if (!pieces[i].closed) {
            const Point2 first = pieces[i].a;
            Point2 at = pieces[i].b;
            for (bool grown = true; grown && (at - first).norm() > RIB_TOUCH_TOL;) {
                grown = false;
                for (size_t j = 0; j < pieces.size() && !grown; ++j) {
                    if (used[j] || pieces[j].closed) continue;
                    const bool fwd = (pieces[j].a - at).norm() <= RIB_TOUCH_TOL, back = (pieces[j].b - at).norm() <= RIB_TOUCH_TOL;
                    if (!fwd && !back) continue;
                    used[j] = grown = true;
                    kernel::Segment3 sg = pieces[j].seg;
                    sg.reversed = !fwd;
                    at = fwd ? pieces[j].b : pieces[j].a;
                    loop.segments.push_back(sg);
                }
            }
        }
        loops.push_back(loop);
    }
    auto extentOf = [&](const kernel::Loop3& l) {
        Eigen::AlignedBox2d box;
        using S = kernel::Segment3::Kind;
        for (const auto& sg : l.segments) {
            if (sg.kind == S::Line) {
                box.extend(pl.toLocal(sg.p1)), box.extend(pl.toLocal(sg.p2));
            } else if (sg.kind == S::Spline) {
                for (const Point3& q : sg.poles) box.extend(pl.toLocal(q));
            } else {
                const Point2 c = pl.toLocal(sg.center);
                const double r = std::max(sg.radius, sg.minorRadius);
                box.extend(c + Point2(r, r)), box.extend(c - Point2(r, r));
            }
        }
        return box.isEmpty() ? 0.0 : box.volume();
    };
    size_t outer = 0;
    for (size_t i = 1; i < loops.size(); ++i)
        if (extentOf(loops[i]) > extentOf(loops[outer])) outer = i;
    int n = 0;
    if (!loops.empty()) prof.outer = loops[outer];
    for (auto& sg : prof.outer.segments) sg.id = idPrefix + std::to_string(++n);
    return kernel::build(k).extrude(prof, extent, false);
}

}

EvalPtr RegenEngine::evalRib(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const std::string skId = d.value("sketch", std::string());
    const SketchEntry* se = detail::sketchOf(c, *input, skId);
    if (!se) return finish(c, input);
    if (sheetIntact(*input)) {
        c.error(Error("REGEN_RIB_SHEET"));
        return finish(c, input);
    }
    auto profileError = [&](const std::string& detail, const std::vector<std::string>& ids) {
        c.error(Error("REGEN_THIN_PROFILE").with("detail", detail).with("ids", ids), "/sketch");
        return finish(c, input);
    };
    if (const auto skf = c.d.active().find(skId); skf && skf->sketchData()) {
        std::vector<std::string> unsupported;
        for (const auto& e : skf->sketchData()->entities)
            if (!e.construction && (sketch::isSplineType(e.type) || sketch::isEllipseType(e.type))) unsupported.push_back(e.id);
        if (!unsupported.empty()) return profileError("curve", unsupported);
    }
    thin::Failure fl;
    auto chains = thin::chainsOf(se->curves, se->frame, fl);
    if (!chains) return profileError(fl.detail, fl.ids);
    if (chains->empty()) return profileError("empty", {});
    for (const auto& ch : *chains)
        if (ch.closed) {
            std::vector<std::string> ids;
            for (const auto& s : ch.segs) ids.push_back(s.id);
            return profileError("closed", ids);
        }
    const auto t = c.field(d.value("thickness", std::string()), expr::LENGTH, "/thickness");
    if (!t) return finish(c, input);
    if (*t <= 0) {
        c.badValue("thickness", *t, "/thickness");
        return finish(c, input);
    }
    const std::string side = d.value("side", std::string("symmetric"));
    const bool normalMode = d.value("direction", std::string("inPlane")) == "normal";
    const bool flip = d.value("flip", false);
    double draftAngle = 0;
    if (const std::string dr = d.value("draft", std::string()); !dr.empty()) {
        const auto a = c.field(dr, expr::ANGLE, "/draft");
        if (!a) return finish(c, input);
        if (*a < 0 || *a >= PI / 2) {
            c.badValue("draft", *a, "/draft");
            return finish(c, input);
        }
        draftAngle = *a;
    }
    if (input->bodies.empty()) {
        c.error(Error("REGEN_RIB_NO_BODY"));
        return finish(c, input);
    }
    std::vector<kernel::Shape> shapes;
    std::vector<naming::InputNames> ins;
    for (const auto& b : input->bodies) {
        shapes.push_back(b.shape);
        ins.push_back(inputOf(b.bases));
    }
    kernel::Shape target;
    std::vector<std::string> targetBases;
    if (shapes.size() == 1) {
        target = shapes[0];
        targetBases = input->bodies[0].bases;
    } else {
        const kernel::OpResult comb = kernel::booleans(k_).combine(shapes);
        std::vector<Error> nw;
        targetBases = naming::assignBases(naming::OpKind::Combine, c.f.id(), comb, ins, &nw);
        target = comb.shape;
    }
    const BBox3 bodyBox = kernel::measure(k_).bbox(target);
    const Plane& F = se->frame;
    const Vec3 n = F.normal.normalized();
    const double lo = side == "first" ? 0.0 : side == "second" ? -*t : -*t / 2;
    const double hi = lo + *t;

    ToolBuild total;
    kernel::Shape preview;
    for (const auto& ch : *chains) {
        std::vector<std::string> chainIds;
        for (const auto& s : ch.segs) chainIds.push_back(s.id);
        BBox3 profBox;
        const auto probes2 = thin::samplePoints(ch, RIB_PROBES);
        for (const auto& q : probes2) profBox.extend(F.toWorld(q));
        const BBox3 box0 = profBox;
        profBox = grown(profBox, *t);
        BBox3 allBox = bodyBox;
        allBox.extend(profBox);
        const double D = (allBox.max() - allBox.min()).norm();
        const BBox3 keepBox = grown(allBox, RIB_BOX_REL_TOL * std::max(1.0, D) + 1e-7);
        std::vector<Point3> probes;
        for (const auto& q : probes2) probes.push_back(F.toWorld(q) + (normalMode ? 0.0 : (lo + hi) / 2) * n);
        std::vector<ToolBuild> clips;
        if (!normalMode) {
            const double R = 2 * D + 10;
            const thin::Seg& f0 = ch.segs.front();
            const thin::Seg& l0 = ch.segs.back();
            const auto world = [&](const Vec2& v) { return Vec3((v.x() * F.x + v.y() * F.y).normalized()); };
            const double mid = (lo + hi) / 2;
            const std::pair<Point3, Vec3> rays[2] = {{F.toWorld(f0.a) + mid * n, world(-thin::startTangent(f0))},
                                                     {F.toWorld(l0.b) + mid * n, world(thin::endTangent(l0))}};
            for (int e = 0; e < 2; ++e) {
                const auto q = rayMeetsBody(k_, target, rays[e].first, rays[e].second, 2 * R);
                if (!q) continue;
                const auto nf = metPlaneFace(k_, target, *q, rays[e].second);
                if (!nf) continue;
                auto h = underFacePrism(k_, target, *nf, 2 * R + D, (e == 0 ? "rcs" : "rce") + (e == 0 ? f0.id : l0.id) + "@");
                if (!h) {
                    c.kernelError(h.error());
                    return fail(c, input, cancelledOut);
                }
                clips.push_back(generatedTool(c, *h));
            }
        }
        struct Candidate {
            bool closed = false;
            std::string reason = "noTouch";
            double volume = 0;
            std::vector<kernel::Shape> pieces;
            std::vector<naming::InputNames> pieceIns;
        };
        Candidate cand[2];
        for (int k = 0; k < 2; ++k) {
            const int s = k == 0 ? 1 : -1;
            kernel::Profile prof;
            kernel::Extent ext;
            bool reverse = false;
            if (!normalMode) {
                const Point2 C = F.toLocal(box0.center());
                const double R = 2 * D + 10;
                const thin::Seg& f0 = ch.segs.front();
                const thin::Seg& l0 = ch.segs.back();
                thin::Seg rs, re, far;
                rs.id = "rs" + f0.id;
                rs.a = rayOnCircle(f0.a, -thin::startTangent(f0), C, R);
                rs.b = f0.a;
                re.id = "re" + l0.id;
                re.a = l0.b;
                re.b = rayOnCircle(l0.b, thin::endTangent(l0), C, R);
                far.id = "rf" + f0.id;
                far.kind = thin::Seg::Kind::Arc;
                far.a = re.b;
                far.b = rs.a;
                far.c = C;
                far.r = R;
                far.ccw = s > 0;
                prof.plane = F;
                prof.outer.segments.push_back(thin::toSegment3(rs, F));
                for (const auto& sg : ch.segs) prof.outer.segments.push_back(thin::toSegment3(sg, F));
                prof.outer.segments.push_back(thin::toSegment3(re, F));
                prof.outer.segments.push_back(thin::toSegment3(far, F));
                if (side == "symmetric") {
                    ext.kind = kernel::Extent::Kind::Symmetric;
                    ext.depth = *t;
                } else {
                    ext.kind = kernel::Extent::Kind::Blind;
                    ext.depth = *t;
                    reverse = side == "second";
                }
            } else {
                const thin::Chain ex = thin::extended(ch, 2 * D + 10);
                auto band = thin::bandProfile(ex, hi, -lo, F, fl);
                if (!band) return profileError(fl.detail, fl.ids);
                prof = *band;
                ext.kind = kernel::Extent::Kind::Blind;
                ext.depth = kernel::throughAllDepth(k_, target, F.origin, s > 0 ? n : Vec3(-n));
                reverse = s < 0;
            }
            auto prism = kernel::build(k_).extrude(prof, ext, reverse);
            if (!prism) {
                const std::string& code = prism.error().code;
                if (code == "KERNEL_PROFILE_SELF_INTERSECTING" || code == "KERNEL_PROFILE_INVALID_LOOP" ||
                    code == "KERNEL_PROFILE_DEGENERATE_SEGMENT" || code == "KERNEL_PROFILE_OPEN")
                    return profileError("wraps", chainIds);
                c.kernelError(prism.error());
                return fail(c, input, cancelledOut);
            }
            const ToolBuild pt = generatedTool(c, *prism);
            if (preview.null()) preview = pt.shape;
            auto r = kernel::booleans(k_).boolean(kernel::BoolKind::Subtract, pt.shape, target, c.cancel);
            if (!r) {
                c.kernelError(r.error());
                return fail(c, input, cancelledOut, preview);
            }
            c.kernelWarnings(r->warnings);
            std::vector<Error> nw;
            const auto rb = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *r, {inputOf(pt.bases), inputOf(targetBases)}, &nw);
            for (auto& w : nw) c.warning(w);
            auto touchesProfile = [&](const kernel::Shape& ps) {
                for (const auto& p : probes)
                    if (kernel::measure(k_).distanceToShape(ps, p) <= RIB_TOUCH_TOL) return true;
                return false;
            };
            std::vector<kernel::Shape> keep;
            std::vector<naming::InputNames> keepIns;
            for (const auto& piece : split(k_, r->shape, rb)) {
                if (!touchesProfile(piece.shape)) continue;
                kernel::Shape ps = piece.shape;
                std::vector<std::string> pb = piece.bases;
                bool cut = false;
                for (const auto& h : clips) {
                    auto cl = kernel::booleans(k_).boolean(kernel::BoolKind::Subtract, ps, h.shape, c.cancel);
                    if (!cl) {
                        c.kernelError(cl.error());
                        return fail(c, input, cancelledOut, preview);
                    }
                    const double v0 = kernel::mass(k_).volume(ps);
                    if (v0 - kernel::mass(k_).volume(cl->shape) <= RIB_CLIP_REL_TOL * std::max(1.0, v0)) continue;
                    c.kernelWarnings(cl->warnings);
                    std::vector<Error> cw;
                    pb = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *cl, {inputOf(pb), inputOf(h.bases)}, &cw);
                    for (auto& w : cw) c.warning(w);
                    ps = cl->shape;
                    cut = true;
                }
                for (const auto& sub : cut ? split(k_, ps, pb) : std::vector<Body>{piece}) {
                    if (!touchesProfile(sub.shape)) continue;
                    if (!inside(keepBox, kernel::measure(k_).bbox(sub.shape))) {
                        cand[k].reason = "escapes";
                        continue;
                    }
                    keep.push_back(sub.shape);
                    keepIns.push_back(inputOf(sub.bases));
                    cand[k].volume += kernel::mass(k_).volume(sub.shape);
                }
            }
            if (keep.empty()) continue;
            cand[k].closed = true;
            cand[k].pieces = std::move(keep);
            cand[k].pieceIns = std::move(keepIns);
        }
        if (c.cancelled) return cancelledResult(cancelledOut);
        int pick = -1;
        if (cand[0].closed && cand[1].closed) pick = cand[0].volume <= cand[1].volume ? 0 : 1;
        else if (cand[0].closed) pick = 0;
        else if (cand[1].closed) pick = 1;
        if (pick >= 0 && flip) pick = 1 - pick;
        if (pick < 0 || !cand[pick].closed) {
            const bool none = !cand[0].closed && !cand[1].closed;
            bool onFace = false;
            if (!normalMode && side == "symmetric") {
                const int nfaces = kernel::topology(k_).counts(target).faces;
                for (int f = 0; f < nfaces && !onFace; ++f) {
                    const auto si = kernel::geometry(k_).faceSurface(target, f);
                    onFace = si.kind == kernel::SurfaceInfo::Kind::Plane && si.dir.normalized().cross(n).norm() <= RIB_CLIP_MIN_COS &&
                             std::abs((si.point - F.origin).dot(n)) <= RIB_TOUCH_TOL;
                }
            }
            Error e("REGEN_RIB_NOT_CLOSED");
            e.with("ids", chainIds)
                .with("side1", cand[0].closed ? std::string("closed") : cand[0].reason)
                .with("side2", cand[1].closed ? std::string("closed") : cand[1].reason)
                .with("detail", std::string(!none ? "otherSide" : onFace ? "symmetricOnFace" : "noneClosed"));
            c.error(e, "/sketch");
            return finish(c, input, preview);
        }
        Candidate& cp = cand[pick];
        if (draftAngle > 0) {
            const int s = pick == 0 ? 1 : -1;
            Vec3 pull;
            if (normalMode) {
                pull = s > 0 ? Vec3(-n) : n;
            } else {
                const Vec2 chord = ch.segs.back().b - ch.segs.front().a;
                Vec2 dir = chord.norm() > 1e-9 ? Vec2(chord.normalized()) : thin::startTangent(ch.segs.front());
                const Vec2 left(-dir.y(), dir.x());
                const Vec2 p2 = -double(s) * left;
                pull = (p2.x() * F.x + p2.y() * F.y).normalized();
            }
            for (size_t pi = 0; pi < cp.pieces.size(); ++pi) {
                kernel::Shape& ps = cp.pieces[pi];
                std::vector<std::string>& pb = cp.pieceIns[pi].bases;
                const auto cnt = kernel::topology(k_).counts(ps);
                double hMin = 1e300, hMax = -1e300;
                Point3 deep = Point3::Zero();
                for (int v = 0; v < cnt.vertices; ++v) {
                    const Point3 q = kernel::measure(k_).vertexPoint(ps, v);
                    const double h = q.dot(pull);
                    if (h < hMin) {
                        hMin = h;
                        deep = q;
                    }
                    hMax = std::max(hMax, h);
                }
                std::vector<int> faces;
                const std::string pre = c.f.id() + ".";
                for (int fi = 0; fi < int(pb.size()) && fi < cnt.faces; ++fi) {
                    const std::string& b = pb[fi];
                    if (b.rfind(pre, 0) != 0) continue;
                    const bool side = normalMode ? (b.find(".side(wl") != std::string::npos || b.find(".side(wr") != std::string::npos)
                                                 : (b.find(".cap(start)") != std::string::npos || b.find(".cap(end)") != std::string::npos);
                    if (side) faces.push_back(fi);
                }
                if (faces.empty()) continue;
                const double edge = *t - 2 * (hMax - hMin) * std::tan(draftAngle);
                if (edge <= RIB_DRAFT_MIN_EDGE) {
                    c.error(Error("REGEN_RIB_DRAFT_VANISHES").with("ids", chainIds), "/draft");
                    return finish(c, input, preview);
                }
                auto dr = kernel::build(k_).draft(ps, faces, deep, pull, draftAngle, c.cancel);
                if (!dr) {
                    if (c.cancelled) return cancelledResult(cancelledOut);
                    c.kernelError(dr.error());
                    return fail(c, input, cancelledOut, preview);
                }
                c.kernelWarnings(dr->warnings);
                std::vector<Error> dw;
                pb = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *dr, {cp.pieceIns[pi]}, &dw);
                for (auto& w : dw) c.warning(w);
                ps = dr->shape;
            }
        }
        ToolBuild chosen;
        if (cp.pieces.size() == 1) {
            chosen.shape = cp.pieces[0];
            chosen.bases = cp.pieceIns[0].bases;
        } else {
            const kernel::OpResult comb = kernel::booleans(k_).combine(cp.pieces);
            std::vector<Error> cw;
            chosen.bases = naming::assignBases(naming::OpKind::Combine, c.f.id(), comb, cp.pieceIns, &cw);
            chosen.shape = comb.shape;
        }
        chosen.ok = true;
        if (!uniteInto(c, total, chosen)) {
            if (c.cancelled) return cancelledResult(cancelledOut);
            return fail(c, input, cancelledOut, preview);
        }
    }
    total.ok = !total.shape.null();
    return commitTool(c, input, st, "add", total, cancelledOut);
}

}
