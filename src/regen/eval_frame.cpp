// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_geom/spline.h"
#include "regen/eval_common.h"
#include "regen/frame.h"
#include "regen/motion.h"
#include "regen/thin_profile.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "regen/regen.h"
#include "sketch/sketch3d.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <numbers>
#include <set>

namespace construe::regen {

namespace frame {

Point2 Placement::apply(const Point2& s) const {
    Point2 d = s - anchor;
    if (mirror) d.x() = -d.x();
    const double c = std::cos(angle), sn = std::sin(angle);
    return Point2(c * d.x() - sn * d.y(), sn * d.x() + c * d.y()) + offset;
}

std::optional<Point2> anchorPoint(const Section& s, const std::string& anchor) {
    if (anchor == "centroid") return s.centroid;
    if (anchor.size() != 7 || anchor.rfind("bbox:", 0) != 0) return std::nullopt;
    const char v = anchor[5], u = anchor[6];
    const double uu = u == 'l' ? s.u0 : u == 'r' ? s.u1 : u == 'c' ? (s.u0 + s.u1) / 2 : NAN;
    const double vv = v == 'b' ? s.v0 : v == 't' ? s.v1 : v == 'm' ? (s.v0 + s.v1) / 2 : NAN;
    if (std::isnan(uu) || std::isnan(vv)) return std::nullopt;
    return Point2(uu, vv);
}

MemberFrame memberFrame(const Point3& start, const Point3& end, const Vec3& sketchNormal) {
    MemberFrame f;
    f.origin = start;
    f.z = (end - start).normalized();
    f.y = (sketchNormal - sketchNormal.dot(f.z) * f.z).normalized();
    f.x = f.y.cross(f.z);
    return f;
}

std::array<double, 4> symmetryMatrix(const std::string& code) {
    auto rot = [](double deg) {
        const double a = deg * std::numbers::pi / 180, c = std::cos(a), s = std::sin(a);
        return std::array<double, 4>{c, -s, s, c};
    };
    auto mir = [](double deg) {
        const double a = 2 * deg * std::numbers::pi / 180, c = std::cos(a), s = std::sin(a);
        return std::array<double, 4>{c, s, s, -c};
    };
    if (code == "r90") return rot(90);
    if (code == "r180") return rot(180);
    if (code == "r270") return rot(270);
    if (code == "m0") return mir(0);
    if (code == "m45") return mir(45);
    if (code == "m90") return mir(90);
    if (code == "m135") return mir(135);
    return {1, 0, 0, 1};
}

namespace {
double angleOf(const Point2& d) { return std::atan2(d.y(), d.x()); }
double distanceTo(const BoundarySegment& s, const Point2& p) {
    using K = BoundarySegment::Kind;
    if (s.kind == K::Line) {
        const Point2 d = s.p2 - s.p1;
        const double l2 = d.squaredNorm();
        const double t = l2 > 0 ? std::clamp((p - s.p1).dot(d) / l2, 0.0, 1.0) : 0.0;
        return (p - (s.p1 + t * d)).norm();
    }
    const double onCircle = std::abs((p - s.center).norm() - s.radius);
    if (s.kind == K::Circle) return onCircle;
    const double two = 2 * std::numbers::pi;
    double a0 = angleOf(s.start - s.center), a1 = angleOf(s.end - s.center), a = angleOf(p - s.center);
    double span = std::fmod(a1 - a0 + 2 * two, two), at = std::fmod(a - a0 + 2 * two, two);
    if (span < 1e-15) span = two;
    if (at <= span + 1e-12) return onCircle;
    return std::min((p - s.start).norm(), (p - s.end).norm());
}
std::vector<Point2> samples(const BoundarySegment& s) {
    using K = BoundarySegment::Kind;
    std::vector<Point2> out;
    if (s.kind == K::Line) {
        for (int i = 0; i <= 4; ++i) out.push_back(s.p1 + (s.p2 - s.p1) * (i / 4.0));
        return out;
    }
    double a0 = 0, span = 2 * std::numbers::pi;
    if (s.kind == K::Arc) {
        a0 = angleOf(s.start - s.center);
        span = std::fmod(angleOf(s.end - s.center) - a0 + 4 * std::numbers::pi, 2 * std::numbers::pi);
        if (span < 1e-15) span = 2 * std::numbers::pi;
    }
    for (int i = 0; i <= 8; ++i) {
        const double a = a0 + span * i / 8;
        out.push_back(s.center + s.radius * Point2(std::cos(a), std::sin(a)));
    }
    return out;
}
}

std::vector<std::string> sectionSymmetry(const std::vector<std::vector<BoundarySegment>>& loops, const Point2& c) {
    std::vector<Point2> pts;
    double size = 1;
    for (const auto& l : loops)
        for (const auto& s : l) {
            if (s.kind == BoundarySegment::Kind::Other) return {};
            for (const auto& p : samples(s)) pts.push_back(p), size = std::max(size, (p - c).norm());
        }
    const double tol = FRAME_SYMMETRY_TOL * size;
    std::vector<std::string> out;
    for (const char* code : {"r90", "r180", "r270", "m0", "m45", "m90", "m135"}) {
        const auto M = symmetryMatrix(code);
        bool ok = !pts.empty();
        for (size_t i = 0; i < pts.size() && ok; ++i) {
            const Point2 d = pts[i] - c;
            const Point2 q = c + Point2(M[0] * d.x() + M[1] * d.y(), M[2] * d.x() + M[3] * d.y());
            double best = INFINITY;
            for (const auto& l : loops)
                for (const auto& s : l) best = std::min(best, distanceTo(s, q));
            ok = best <= tol;
        }
        if (ok) out.push_back(code);
    }
    return out;
}

namespace {
bool tooFlat(const EndPlane& p, const Vec3& u) { return std::abs(p.m.dot(u)) < FRAME_MIN_CUT_COS; }
double maxDot(const std::vector<Vec3>& pts, const Vec3& d) {
    double m = -INFINITY;
    for (const auto& p : pts) m = std::max(m, p.dot(d));
    return pts.empty() ? 0.0 : m;
}
}

JointResult joint(const Point3& P, const EndInfo& a, const EndInfo& b, Corner corner, double gap) {
    JointResult r;
    const double cs = a.u.dot(b.u);
    if (cs > 1 - FRAME_PARALLEL_TOL) {
        r.kind = JointKind::Overlap;
        return r;
    }
    if (corner == Corner::None) return r;
    auto miter = [&] {
        const Vec3 m = (b.u - a.u).normalized();
        r.a = {P - m * (gap / 2), m};
        r.b = {P + m * (gap / 2), -m};
    };
    if (corner == Corner::Miter || cs < -(1 - FRAME_PARALLEL_TOL)) {
        miter();
    } else {
        const bool aThrough = corner == Corner::Butt1;
        const EndInfo& T = aThrough ? a : b;
        const EndInfo& C = aThrough ? b : a;
        const Vec3 w = (C.u - C.u.dot(T.u) * T.u).normalized();
        const double h = maxDot(T.corners, w);
        const EndPlane pc{P + w * (h + gap), -w};
        const double e = std::max(0.0, maxDot(C.corners, -T.u));
        const EndPlane pt{P - T.u * e, -T.u};
        (aThrough ? r.a : r.b) = pt;
        (aThrough ? r.b : r.a) = pc;
    }
    if (tooFlat(r.a, a.u) || tooFlat(r.b, b.u)) {
        r.kind = JointKind::Overlap;
        return r;
    }
    r.kind = JointKind::Processed;
    return r;
}

}

using namespace detail;
using namespace frame;

namespace {

std::vector<std::vector<BoundarySegment>> regionBoundary(const sketch::Region& r) {
    std::vector<std::vector<BoundarySegment>> out;
    auto loop = [&](const sketch::Loop& l) {
        std::vector<BoundarySegment> segs;
        for (const auto& s : l.segments) {
            BoundarySegment b;
            using K = sketch::Segment::Kind;
            if (s.kind == K::Line) b.kind = BoundarySegment::Kind::Line, b.p1 = s.p1, b.p2 = s.p2;
            else if (s.kind == K::Arc) b.kind = BoundarySegment::Kind::Arc, b.center = s.center, b.radius = s.radius, b.start = s.start, b.end = s.end;
            else if (s.kind == K::Circle) b.kind = BoundarySegment::Kind::Circle, b.center = s.center, b.radius = s.radius;
            else b.kind = BoundarySegment::Kind::Other;
            segs.push_back(b);
        }
        out.push_back(std::move(segs));
    };
    loop(r.outer);
    for (const auto& h : r.holes) loop(h);
    return out;
}

Section sectionQuantities(const kernel::Kernel& k, const sketch::Region& r, const kernel::Shape& unit) {
    Section s;
    const auto mp = kernel::mass(k).massProperties(unit);
    s.centroid = Point2(mp.centroid.x(), mp.centroid.y());
    bool first = true, fallback = false;
    auto add = [&](const Point2& p) {
        if (first) s.u0 = s.u1 = p.x(), s.v0 = s.v1 = p.y(), first = false;
        s.u0 = std::min(s.u0, p.x()), s.u1 = std::max(s.u1, p.x()), s.v0 = std::min(s.v0, p.y()), s.v1 = std::max(s.v1, p.y());
    };
    auto loop = [&](const sketch::Loop& l) {
        for (const auto& g : l.segments) switch (g.kind) {
                case sketch::Segment::Kind::Line: add(g.p1), add(g.p2); break;
                case sketch::Segment::Kind::Circle:
                    add(g.center + Point2(g.radius, g.radius)), add(g.center - Point2(g.radius, g.radius));
                    break;
                case sketch::Segment::Kind::Arc: {
                    add(g.start), add(g.end);
                    const double rr = (g.start - g.center).norm();
                    const double a0 = std::atan2(g.start.y() - g.center.y(), g.start.x() - g.center.x());
                    const double a1 = std::atan2(g.end.y() - g.center.y(), g.end.x() - g.center.x());
                    double sweep = std::fmod(a1 - a0 + 4 * PI, 2 * PI);
                    if (sweep <= 0) sweep += 2 * PI;
                    for (int q = 0; q < 4; ++q) {
                        const double ang = q * PI / 2;
                        if (std::fmod(ang - a0 + 4 * PI, 2 * PI) < sweep) add(g.center + rr * Point2(std::cos(ang), std::sin(ang)));
                    }
                    break;
                }
                default: fallback = true; break;
            }
    };
    loop(r.outer);
    for (const auto& h : r.holes) loop(h);
    if (fallback) {
        const BBox3 b = kernel::measure(k).bbox(unit);
        s.u0 = b.min().x(), s.u1 = b.max().x(), s.v0 = b.min().y(), s.v1 = b.max().y();
    }
    return s;
}

std::vector<std::string> cutBases(const kernel::OpResult& r, const std::vector<std::string>& target, const std::string& cap) {
    std::vector<std::string> out;
    for (const auto& origins : r.history.faceOrigins) {
        std::string base;
        for (const auto& o : origins) {
            if (o.kind != kernel::Origin::Kind::FromFace) continue;
            if (o.input.operand == 1) {
                base = cap;
                break;
            }
            if (o.input.face >= 0 && size_t(o.input.face) < target.size() && (base.empty() || target[size_t(o.input.face)] < base))
                base = target[size_t(o.input.face)];
        }
        out.push_back(base.empty() ? cap : base);
    }
    return out;
}

Result<kernel::OpResult> halfSpaceTool(const kernel::Kernel& k, const Point3& o, const Vec3& n, double size) {
    Plane tp;
    tp.origin = o, tp.normal = n.normalized();
    tp.x = (std::abs(tp.normal.x()) < 0.9 ? Vec3::UnitX() : Vec3::UnitY()).cross(tp.normal).normalized();
    tp.y = tp.normal.cross(tp.x);
    const std::vector<Point2> sq{{-size, -size}, {size, -size}, {size, size}, {-size, size}};
    kernel::Profile prof;
    prof.plane = tp;
    for (int i = 0; i < 4; ++i) {
        kernel::Segment3 sg;
        sg.id = "t" + std::to_string(i + 1);
        sg.p1 = tp.toWorld(sq[size_t(i)]), sg.p2 = tp.toWorld(sq[size_t((i + 1) % 4)]);
        prof.outer.segments.push_back(sg);
    }
    return kernel::build(k).extrude(prof, kernel::Extent{kernel::Extent::Kind::Blind, 2 * size, {}}, false);
}

Vec3 curveDerivative(const approx::Curve3& c, double t0, double t1, double t) {
    const double h = 1e-6 * std::max(1.0, t1 - t0);
    const double a = std::max(t0, t - h), b = std::min(t1, t + h);
    return (approx::eval(c, b) - approx::eval(c, a)) / (b - a);
}
Vec3 splineTangent(const approx::Curve3& c, double t0, double t1, double t) { return curveDerivative(c, t0, t1, t).normalized(); }

struct SplineMemberCurve {
    std::string code = "FRAME_SEGMENT_NOT_FOUND";
    std::shared_ptr<const approx::Curve3> curve;
    Point3 S = Point3::Zero(), E = Point3::Zero();
    double length = 0;
};
SplineMemberCurve splineMember(const doc::Document& d, const std::string& sk, const std::string& ent, const SketchEntry& se) {
    SplineMemberCurve out;
    const auto f = d.active().find(sk);
    if (!f || !f->sketchData()) return out;
    const sketch::Entity* e = nullptr;
    for (const auto& x : f->sketchData()->entities)
        if (x.id == ent) e = &x;
    if (!e || e->construction) return out;
    const bool ellipse = sketch::isEllipseType(e->type);
    if (!ellipse && !sketch::isSplineType(e->type)) return out;
    if (e->type == sketch::EntityType::Ellipse) {
        out.code = "FRAME_CURVE_UNSUPPORTED";
        return out;
    }
    auto cv = detail::sketchCurve3(*e, se, FRAME_SPLINE_TOL);
    if (!cv) return out;
    if (!*cv || (*cv)->closed) {
        out.code = "FRAME_CURVE_UNSUPPORTED";
        return out;
    }
    approx::Curve3 c = std::move(**cv);
    Point2 a, b;
    if (ellipse) {
        a = se.result.state.points.at(e->start), b = se.result.state.points.at(e->end);
    } else {
        const spline::Flat fl = spline::expand(sketch::splineCurve(*e, se.result.state));
        a = spline::eval(fl, fl.a), b = spline::eval(fl, fl.b);
    }
    out.S = se.frame.toWorld(a), out.E = se.frame.toWorld(b);
    if ((out.S - out.E).norm() < FRAME_JOINT_TOL) {
        out.code = "FRAME_CURVE_UNSUPPORTED";
        return out;
    }
    c.P.front() = out.S, c.P.back() = out.E;
    static constexpr std::array<double, 5> gx{-0.9061798459386640, -0.5384693101056831, 0.0, 0.5384693101056831, 0.9061798459386640};
    static constexpr std::array<double, 5> gw{0.2369268850561891, 0.4786286704993665, 0.5688888888888889, 0.4786286704993665, 0.2369268850561891};
    const double t0 = c.t0(), t1 = c.t1(), h = (t1 - t0) / FRAME_SPLINE_SAMPLES;
    for (int i = 0; i < FRAME_SPLINE_SAMPLES; ++i) {
        const double mid = t0 + h * (i + 0.5);
        for (size_t k = 0; k < gx.size(); ++k) out.length += gw[k] * h / 2 * curveDerivative(c, t0, t1, mid + gx[k] * h / 2).norm();
    }
    out.curve = std::make_shared<const approx::Curve3>(std::move(c));
    out.code.clear();
    return out;
}

std::optional<thin::Chain> loopChain(const sketch::Loop& l) {
    thin::Chain ch;
    ch.closed = true;
    for (const auto& g : l.segments) {
        thin::Seg s;
        s.id = g.id;
        using K = sketch::Segment::Kind;
        if (g.kind == K::Line) {
            s.kind = thin::Seg::Kind::Line;
            s.a = g.reversed ? g.p2 : g.p1, s.b = g.reversed ? g.p1 : g.p2;
        } else if (g.kind == K::Arc) {
            s.kind = thin::Seg::Kind::Arc;
            s.c = g.center, s.r = (g.start - g.center).norm();
            s.a = g.reversed ? g.end : g.start, s.b = g.reversed ? g.start : g.end, s.ccw = !g.reversed;
        } else if (g.kind == K::Circle) {
            s.kind = thin::Seg::Kind::Circle;
            s.c = g.center, s.r = g.radius;
        } else {
            return std::nullopt;
        }
        ch.segs.push_back(s);
    }
    double area = 0;
    std::vector<Point2> pts;
    for (const auto& s : ch.segs)
        for (const auto& p : thin::samplePoints(thin::Chain{{s}, false}, 4)) pts.push_back(p);
    for (size_t i = 0; i < pts.size(); ++i) {
        const Point2& a = pts[i];
        const Point2& b = pts[(i + 1) % pts.size()];
        area += a.x() * b.y() - b.x() * a.y();
    }
    if (area < 0 && !(ch.segs.size() == 1 && ch.segs[0].kind == thin::Seg::Kind::Circle)) {
        std::reverse(ch.segs.begin(), ch.segs.end());
        for (auto& s : ch.segs) std::swap(s.a, s.b), s.ccw = !s.ccw;
    }
    return ch;
}

}

std::optional<ProfileSection> RegenEngine::profileSection(const doc::Document& d, const std::string& library, const std::string& row,
                                                         const Cancel* cancel) {
    ProfileSection sd;
    const doc::LibraryPart* lp = d.libraryPart(library);
    const doc::VariantTable* vt = lp && lp->document ? lp->document->variantTable(lp->sizesTable) : nullptr;
    if (!lp) {
        sd.error = Error("FRAME_PROFILE_NOT_FOUND").with("library", library);
        return sd;
    }
    if (!lp->profile.is_object()) {
        sd.error = Error("FRAME_NOT_PROFILE").with("library", library);
        return sd;
    }
    if (!vt || std::none_of(vt->variants.begin(), vt->variants.end(), [&](const doc::VariantRow& r) { return r.name == row; })) {
        sd.error = Error("FRAME_PROFILE_SIZE").with("size", row);
        return sd;
    }
    doc::Document pd = *lp->document;
    for (auto& t : pd.variantTables())
        if (t.id == lp->sizesTable) t.active = row;
    sd.element = libraryCopyElement(*lp);
    sd.title = lp->title;
    pd.activeElement() = sd.element;
    auto pr = regenerate(pd, 0, cancel, false);
    if (!pr) return std::nullopt;
    const std::string sketchId = lp->profile["sketch"].get<std::string>();
    const SketchEntry* se = nullptr;
    if (pr->final)
        if (auto s = pr->final->sketches.find(sketchId); s != pr->final->sketches.end()) se = &s->second;
    std::vector<const sketch::Region*> top;
    if (se)
        for (const auto& r : se->result.profiles.regions)
            if (r.depth == 0) top.push_back(&r);
    const Error bad = Error("FRAME_PROFILE_SECTION").with("library", library).with("size", row);
    if (top.size() != 1) {
        sd.error = bad;
        return sd;
    }
    sd.region = *top.front();
    Plane xy;
    auto unit = kernel::build(k_).extrude(toKernelProfile(sd.region, xy), kernel::Extent{kernel::Extent::Kind::Blind, 1.0, {}}, false);
    if (!unit) {
        sd.error = bad;
        return sd;
    }
    sd.quantities = sectionQuantities(k_, sd.region, unit->shape);
    sd.symmetry = sectionSymmetry(regionBoundary(sd.region), sd.quantities.centroid);
    if (lp->profile.contains("anchors"))
        for (const auto& a : lp->profile["anchors"]) {
            const std::string name = a["name"].get<std::string>();
            const auto p = se->result.state.points.find(a["point"].get<std::string>());
            if (p != se->result.state.points.end()) sd.anchors[name] = p->second;
            sd.anchorLabels.emplace_back(name, a.value("label", name));
        }
    return sd;
}

EvalPtr RegenEngine::evalFrame(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& def = c.f.pattern()->def();
    const Json& groups = def["groups"];
    const std::string fid = c.f.id();

    struct Member {
        std::string id, group, segment;
        size_t gi = 0;
        bool extracted = false;
        std::string library, row, anchor;
        Placement pl;
        Point3 S = Point3::Zero(), E = Point3::Zero();
        Vec3 n = Vec3::UnitZ();
        double L = 0;
        bool arc = false;
        Point3 C = Point3::Zero();
        Vec3 axis = Vec3::UnitZ();
        double rho = 0, phi = 0;
        bool spline = false;
        std::shared_ptr<const approx::Curve3> curve;
        double t0 = 0, t1 = 0;
        std::optional<Error> error;
        const ProfileSection* sec = nullptr;
        MemberFrame frame, endFrame;
        double r = 0;
        std::array<std::vector<Vec3>, 2> corners;
        std::array<std::optional<EndPlane>, 2> ends;
        std::array<bool, 2> trimmed{false, false};
        bool built = false;
        kernel::Shape body;
        std::vector<std::string> bases;
        double blank = 0;
        std::array<EndPlane, 2> planes;
        std::array<std::string, 2> capBases;
    };
    struct JointOverride {
        std::string a, b;
        std::optional<std::string> corner, through;
        std::optional<double> gap;
    };
    struct Trim {
        std::string member, mode;
        int end = 0;
        std::vector<std::string> to;
        double gap = 0;
    };
    struct Plate {
        std::string id, kind;
        bool extracted = false;
        double thickness = 0, inset = 0, chamfer = 0;
        std::array<double, 2> legs{0, 0};
        std::string member, fit = "outer", sketch, position = "center";
        int end = 0;
        std::array<std::string, 2> members;
        std::optional<Error> error;
        bool built = false;
        kernel::Shape body;
        std::vector<std::string> bases;
        MemberFrame world;
        std::string material;
        Json ownMaterial;
    };
    std::vector<JointOverride> overrides;
    std::vector<Trim> trims;
    std::vector<Plate> plates;
    std::vector<Member> members;
    std::vector<Corner> corners(groups.size(), Corner::Miter);
    std::vector<double> gaps(groups.size(), 0.0);
    struct BendTech {
        bool on = false;
        double radius = 0, grip = 0;
    };
    std::vector<BendTech> bends(groups.size());
    for (size_t gi = 0; gi < groups.size(); ++gi) {
        const Json& g = groups[gi];
        const std::string gp = "/groups/" + std::to_string(gi);
        const std::string corner = g.value("corner", std::string("miter"));
        corners[gi] = corner == "butt1" ? Corner::Butt1 : corner == "butt2" ? Corner::Butt2 : corner == "none" ? Corner::None : Corner::Miter;
        if (g.contains("gap"))
            if (auto v = c.field(g["gap"].get<std::string>(), expr::LENGTH, gp + "/gap")) gaps[gi] = *v;
        if (g.contains("bend")) {
            const Json& b = g["bend"];
            const auto radius = c.field(b["radius"].get<std::string>(), expr::LENGTH, gp + "/bend/radius");
            std::optional<double> grip = 0.0;
            if (b.contains("grip")) grip = c.field(b["grip"].get<std::string>(), expr::LENGTH, gp + "/bend/grip");
            if (radius && grip) {
                if (*radius > 0 && *grip >= 0) bends[gi] = {true, *radius, *grip};
                else c.warning(Error("FRAME_BEND_INVALID").with("group", g["id"].get<std::string>()));
            }
        }
        const Json members0 = g.contains("members") ? g["members"] : Json::object();
        for (const auto& sref : g["segments"]) {
            Member m;
            m.segment = sref.get<std::string>();
            m.group = g["id"].get<std::string>();
            m.id = m.group + ":" + m.segment;
            m.gi = gi;
            const Json ov = members0.contains(m.segment) ? members0[m.segment] : Json::object();
            const std::string mp = gp + "/members/" + m.segment;
            auto pick = [&](const char* key) -> std::pair<const Json*, std::string> {
                if (ov.contains(key)) return {&ov[key], mp + "/" + key};
                if (g.contains(key)) return {&g[key], gp + "/" + key};
                return {nullptr, {}};
            };
            const auto [prof, profPath] = pick("profile");
            m.library = (*prof)["library"].get<std::string>();
            m.row = (*prof)["size"].get<std::string>();
            m.anchor = pick("anchor").first->get<std::string>();
            if (const auto [a, ap] = pick("angle"); a)
                if (auto v = c.field(a->get<std::string>(), expr::ANGLE, ap)) m.pl.angle = *v;
            if (const auto [o, op] = pick("offset"); o)
                for (int k = 0; k < 2; ++k)
                    if (auto v = c.field((*o)[size_t(k)].get<std::string>(), expr::LENGTH, op + "/" + std::to_string(k))) m.pl.offset[k] = *v;
            if (const auto [mi, mip] = pick("mirror"); mi) m.pl.mirror = mi->get<bool>();
            m.extracted = ov.value("extracted", false);
            members.push_back(std::move(m));
        }
    }
    if (def.contains("joints"))
        for (size_t ji = 0; ji < def["joints"].size(); ++ji) {
            const Json& j = def["joints"][ji];
            JointOverride o;
            o.a = j["members"][0].get<std::string>(), o.b = j["members"][1].get<std::string>();
            if (j.contains("corner")) o.corner = j["corner"].get<std::string>();
            if (j.contains("through")) o.through = j["through"].get<std::string>();
            if (j.contains("gap")) o.gap = c.field(j["gap"].get<std::string>(), expr::LENGTH, "/joints/" + std::to_string(ji) + "/gap");
            overrides.push_back(std::move(o));
        }
    if (def.contains("trims"))
        for (size_t ti = 0; ti < def["trims"].size(); ++ti) {
            const Json& j = def["trims"][ti];
            Trim t;
            t.member = j["member"].get<std::string>();
            t.end = j["end"].get<std::string>() == "end" ? 1 : 0;
            for (const auto& x : j["to"]) t.to.push_back(x.get<std::string>());
            t.mode = j.value("mode", std::string("plane"));
            if (j.contains("gap"))
                if (auto v = c.field(j["gap"].get<std::string>(), expr::LENGTH, "/trims/" + std::to_string(ti) + "/gap")) t.gap = *v;
            trims.push_back(std::move(t));
        }
    if (def.contains("plates"))
        for (size_t pi = 0; pi < def["plates"].size(); ++pi) {
            const Json& j = def["plates"][pi];
            const std::string pp = "/plates/" + std::to_string(pi);
            Plate p;
            p.id = j["id"].get<std::string>(), p.kind = j["kind"].get<std::string>();
            if (auto v = c.field(j["thickness"].get<std::string>(), expr::LENGTH, pp + "/thickness")) p.thickness = *v;
            if (j.contains("inset"))
                if (auto v = c.field(j["inset"].get<std::string>(), expr::LENGTH, pp + "/inset")) p.inset = *v;
            if (j.contains("chamfer"))
                if (auto v = c.field(j["chamfer"].get<std::string>(), expr::LENGTH, pp + "/chamfer")) p.chamfer = *v;
            if (j.contains("legs"))
                for (int k = 0; k < 2; ++k)
                    if (auto v = c.field(j["legs"][size_t(k)].get<std::string>(), expr::LENGTH, pp + "/legs/" + std::to_string(k))) p.legs[size_t(k)] = *v;
            p.member = j.value("member", std::string());
            p.end = j.value("end", std::string("start")) == "end" ? 1 : 0;
            p.fit = j.value("fit", std::string("outer"));
            if (j.contains("members")) p.members = {j["members"][0].get<std::string>(), j["members"][1].get<std::string>()};
            p.sketch = j.value("sketch", std::string());
            p.position = j.value("position", std::string("center"));
            p.extracted = j.value("extracted", false);
            if (j.contains("material") && j["material"].is_object()) p.ownMaterial = j["material"];
            plates.push_back(std::move(p));
        }
    if (c.hasError()) return finish(c, input);
    auto memberError = [&](Member& m, Error e) {
        e.with("member", m.id);
        m.error = e;
        c.warning(e);
    };
    auto plateError = [&](Plate& p, Error e) {
        e.with("plate", p.id);
        p.error = e;
        c.warning(e);
    };
    std::set<std::string> seen;
    for (auto& m : members) {
        const size_t colon = m.segment.find(':');
        const std::string sk = m.segment.substr(0, colon), ent = m.segment.substr(colon + 1);
        if (!seen.insert(m.segment).second) {
            memberError(m, Error("FRAME_SEGMENT_DUPLICATE").with("ref", m.segment));
            continue;
        }
        const auto it = input->sketches.find(sk);
        const WorldCurve* curve = nullptr;
        if (it != input->sketches.end())
            for (const auto& cv : it->second.curves)
                if (cv.id == ent) curve = &cv;
        if (!curve && it != input->sketches.end() && it->second.space) {
            const auto& cvs = it->second.space->curves;
            const bool exists = std::any_of(cvs.begin(), cvs.end(), [&](const auto& cv) { return cv.id == ent && !cv.construction; });
            memberError(m, Error(exists ? "FRAME_CURVE_UNSUPPORTED" : "FRAME_SEGMENT_NOT_FOUND").with("ref", m.segment));
            continue;
        }
        if (!curve && it != input->sketches.end()) {
            const auto res = splineMember(c.d, sk, ent, it->second);
            if (res.code.empty()) {
                m.spline = true;
                m.curve = res.curve, m.t0 = res.curve->t0(), m.t1 = res.curve->t1();
                m.S = res.S, m.E = res.E, m.n = it->second.frame.normal, m.L = res.length;
                if (m.L < FRAME_MIN_LENGTH) memberError(m, Error("FRAME_SEGMENT_DEGENERATE").with("ref", m.segment));
                continue;
            }
            if (res.code != "FRAME_SEGMENT_NOT_FOUND") {
                memberError(m, Error(res.code).with("ref", m.segment));
                continue;
            }
        }
        if (!curve) {
            memberError(m, Error("FRAME_SEGMENT_NOT_FOUND").with("ref", m.segment));
            continue;
        }
        if (curve->kind == WorldCurve::Kind::Circle) {
            memberError(m, Error("FRAME_CURVE_UNSUPPORTED").with("ref", m.segment));
            continue;
        }
        m.S = curve->a, m.E = curve->b, m.n = it->second.frame.normal;
        if (it->second.space) {
            const Vec3 z = (m.E - m.S).normalized();
            m.n = curve->kind == WorldCurve::Kind::Arc ? curve->axis.normalized()
                  : std::abs(z.dot(Vec3::UnitZ())) > 1 - FRAME_PARALLEL_TOL ? Vec3(Vec3::UnitY()) : Vec3(Vec3::UnitZ());
        }
        m.L = (m.E - m.S).norm();
        if (curve->kind == WorldCurve::Kind::Arc) {
            m.arc = true;
            m.C = curve->center, m.rho = curve->radius, m.axis = curve->axis.normalized();
            const Vec3 ra = m.S - m.C, rb = m.E - m.C;
            m.phi = std::atan2(m.axis.dot(ra.cross(rb)), ra.dot(rb));
            if (m.phi <= 0) m.phi += 2 * PI;
            m.L = m.rho * m.phi;
        }
        if (m.L < FRAME_MIN_LENGTH) memberError(m, Error("FRAME_SEGMENT_DEGENERATE").with("ref", m.segment));
    }
    std::map<std::string, ProfileSection> sections;
    for (auto& m : members) {
        if (m.error) continue;
        const std::string key = m.library + "#" + m.row;
        auto it = sections.find(key);
        if (it == sections.end()) {
            auto sd = profileSection(c.d, m.library, m.row, c.cancel);
            if (!sd) return cancelledResult(cancelledOut);
            it = sections.emplace(key, std::move(*sd)).first;
        }
        if (it->second.error) {
            memberError(m, *it->second.error);
            continue;
        }
        m.sec = &it->second;
        std::optional<Point2> a;
        if (m.anchor.rfind("point:", 0) == 0) {
            if (auto p = m.sec->anchors.find(m.anchor.substr(6)); p != m.sec->anchors.end()) a = p->second;
        } else {
            a = anchorPoint(m.sec->quantities, m.anchor);
        }
        if (!a) {
            memberError(m, Error("FRAME_ANCHOR").with("anchor", m.anchor));
            continue;
        }
        m.pl.anchor = *a;
        if (m.spline) {
            m.frame = memberFrame(m.S, m.S + splineTangent(*m.curve, m.t0, m.t1, m.t0), m.n);
            m.endFrame = memberFrame(m.E, m.E + splineTangent(*m.curve, m.t0, m.t1, m.t1), m.n);
        } else if (m.arc) {
            auto tangent = [&](const Point3& X) { return Vec3(m.axis.cross(X - m.C) / m.rho); };
            m.frame = memberFrame(m.S, m.S + tangent(m.S), m.n);
            m.endFrame = memberFrame(m.E, m.E + tangent(m.E), m.n);
        } else {
            m.frame = memberFrame(m.S, m.E, m.n);
            m.endFrame = m.frame;
            m.endFrame.origin = m.E;
        }
        const Section& q = m.sec->quantities;
        for (const Point2& s : {Point2(q.u0, q.v0), Point2(q.u1, q.v0), Point2(q.u1, q.v1), Point2(q.u0, q.v1)}) {
            const Point2 p = m.pl.apply(s);
            m.r = std::max(m.r, p.norm());
            m.corners[0].push_back(p.x() * m.frame.x + p.y() * m.frame.y);
            m.corners[1].push_back(p.x() * m.endFrame.x + p.y() * m.endFrame.y);
        }
    }
    auto memberIndex = [&](const std::string& id) -> int {
        for (size_t i = 0; i < members.size(); ++i)
            if (members[i].id == id) return int(i);
        return -1;
    };
    for (const auto& t : trims)
        if (const int i = memberIndex(t.member); i >= 0) members[size_t(i)].trimmed[size_t(t.end)] = true;
    struct Node {
        Point3 at;
        std::vector<std::pair<size_t, int>> ends;
        std::string kind = "free";
        int joint = -1;
    };
    std::vector<Node> nodes;
    for (size_t i = 0; i < members.size(); ++i) {
        if (members[i].error) continue;
        for (int e = 0; e < 2; ++e) {
            if (members[i].trimmed[size_t(e)]) continue;
            const Point3 p = e == 0 ? members[i].S : members[i].E;
            auto it = std::find_if(nodes.begin(), nodes.end(), [&](const Node& n) { return (n.at - p).norm() < FRAME_JOINT_TOL; });
            if (it == nodes.end()) nodes.push_back({p, {}, "free", -1}), it = nodes.end() - 1;
            it->ends.emplace_back(i, e);
        }
    }
    auto endInfo = [&](size_t i, int e) {
        EndInfo x;
        x.u = e == 0 ? members[i].frame.z : Vec3(-members[i].endFrame.z);
        x.corners = members[i].corners[size_t(e)];
        return x;
    };
    for (auto& n : nodes) {
        if (n.ends.size() >= 3) {
            n.kind = "many";
            bool handled = true;
            for (size_t x = 0; x < n.ends.size() && handled; ++x)
                for (size_t y = x + 1; y < n.ends.size() && handled; ++y) {
                    const std::string& a = members[n.ends[x].first].id;
                    const std::string& b = members[n.ends[y].first].id;
                    handled = std::any_of(overrides.begin(), overrides.end(),
                                          [&](const JointOverride& o) { return (o.a == a && o.b == b) || (o.a == b && o.b == a); });
                }
            if (handled) continue;
            std::vector<std::string> ids;
            for (const auto& [i, e] : n.ends) ids.push_back(members[i].id);
            c.warning(Error("FRAME_JOINT_MANY").with("at", pointText(n.at)).with("members", ids));
            continue;
        }
        if (n.ends.size() != 2) continue;
        const auto [ia, ea] = n.ends[0];
        const auto [ib, eb] = n.ends[1];
        const bool same = members[ia].gi == members[ib].gi;
        Corner corner = same ? corners[members[ia].gi] : Corner::Butt1;
        double gap = same ? gaps[members[ia].gi] : gaps[members[ib].gi];
        for (size_t k = 0; k < overrides.size(); ++k) {
            const JointOverride& o = overrides[k];
            if (!((o.a == members[ia].id && o.b == members[ib].id) || (o.a == members[ib].id && o.b == members[ia].id))) continue;
            n.joint = int(k);
            if (o.corner) corner = *o.corner == "miter" ? Corner::Miter : *o.corner == "none" ? Corner::None : Corner::Butt1;
            const bool butt = corner == Corner::Butt1 || corner == Corner::Butt2;
            if (butt && o.through) corner = *o.through == members[ib].id ? Corner::Butt2 : Corner::Butt1;
            else if (butt && o.corner) corner = Corner::Butt1;
            if (o.gap) gap = *o.gap;
            break;
        }
        const JointResult jr = joint(n.at, endInfo(ia, ea), endInfo(ib, eb), corner, gap);
        if (jr.kind == JointKind::Overlap) {
            n.kind = "overlap";
            c.warning(Error("FRAME_JOINT_OVERLAP").with("at", pointText(n.at)).with("members", std::vector<std::string>{members[ia].id, members[ib].id}));
            continue;
        }
        if (jr.kind == JointKind::Free) {
            n.kind = "none";
            continue;
        }
        n.kind = corner == Corner::Miter ? "miter" : corner == Corner::Butt1 ? "butt1" : corner == Corner::Butt2 ? "butt2" : "none";
        members[ia].ends[size_t(ea)] = jr.a;
        members[ib].ends[size_t(eb)] = jr.b;
    }
    bool cancelledNow = false;
    auto buildMember = [&](Member& m, const std::array<EndPlane, 2>& planes, std::string& detail) -> bool {
        m.built = false;
        kernel::Shape body;
        std::vector<std::string> bases;
        std::array<std::string, 2> capBases;
        auto sectionPlane = [&](double z0) {
            Plane sp;
            const Point2 p0 = m.pl.apply(Point2::Zero());
            const Point2 px = m.pl.apply(Point2(1, 0)) - p0, py = m.pl.apply(Point2(0, 1)) - p0;
            sp.origin = Point3(p0.x(), p0.y(), z0);
            sp.x = Vec3(px.x(), px.y(), 0), sp.y = Vec3(py.x(), py.y(), 0), sp.normal = sp.x.cross(sp.y);
            return sp;
        };
        auto generated = [&](const kernel::OpResult& r) {
            body = r.shape;
            bases = naming::assignBases(naming::OpKind::Generate, fid, r, {});
            for (size_t i = 0; i < r.history.faceOrigins.size() && i < bases.size(); ++i)
                for (const auto& o : r.history.faceOrigins[i])
                    if (o.kind == kernel::Origin::Kind::Profile && o.role != kernel::ProfileRole::Side)
                        capBases[o.role == kernel::ProfileRole::CapStart ? 0 : 1] = bases[i];
        };
        std::array<std::optional<std::tuple<Point3, Vec3, double>>, 2> cuts;
        double blank = 0;
        if (!m.arc && !m.spline) {
            double z0 = 0, z1 = m.L;
            for (int e = 0; e < 2; ++e) {
                const Point3 ql = m.frame.toLocal(planes[size_t(e)].q);
                const Vec3 ml = m.frame.dirToLocal(planes[size_t(e)].m);
                const double cz = std::abs(ml.z());
                const double t = ql.dot(ml) / ml.z();
                const bool perpendicular = cz > 1 - 1e-12;
                const double ext = perpendicular ? 0.0 : m.r / cz + FRAME_EXTEND_MARGIN;
                if (e == 0) z0 = t - ext;
                else z1 = t + ext;
                if (!perpendicular) cuts[size_t(e)] = std::make_tuple(Point3(0, 0, t), ml, 2 * (m.r / cz + FRAME_EXTEND_MARGIN));
            }
            if (!(z1 - z0 > FRAME_MIN_LENGTH)) {
                detail = "empty";
                return false;
            }
            auto ex = kernel::build(k_).extrude(toKernelProfile(m.sec->region, sectionPlane(z0)), kernel::Extent{kernel::Extent::Kind::Blind, z1 - z0, {}}, m.pl.mirror);
            if (!ex) {
                detail = ex.error().code;
                return false;
            }
            generated(*ex);
        } else if (m.spline) {
            std::array<double, 2> ext{0, 0}, sAlong{0, 0};
            for (int e = 0; e < 2; ++e) {
                const MemberFrame& F = e == 0 ? m.frame : m.endFrame;
                const Vec3 out = e == 0 ? Vec3(-F.z) : F.z;
                const EndPlane& pl = planes[size_t(e)];
                const double cz = std::abs(pl.m.dot(out));
                const double sE = (pl.q - F.origin).dot(pl.m) / pl.m.dot(out);
                sAlong[size_t(e)] = sE;
                if (cz > 1 - 1e-12 && std::abs(sE) < 1e-9) continue;
                ext[size_t(e)] = std::max(0.0, sE) + m.r / cz + FRAME_EXTEND_MARGIN;
                cuts[size_t(e)] = std::make_tuple(m.frame.toLocal(F.origin + sE * out), m.frame.dirToLocal(pl.m), 2 * (m.r / cz + FRAME_EXTEND_MARGIN));
            }
            blank = m.L + sAlong[0] + sAlong[1];
            std::vector<kernel::PathSegment> path;
            auto line = [&](const char* id, const Point3& a, const Point3& b) {
                kernel::PathSegment ps;
                ps.id = id, ps.a = a, ps.b = b;
                path.push_back(ps);
            };
            const Point3 sl = m.frame.toLocal(m.S), el = m.frame.toLocal(m.E);
            if (ext[0] > 0) line("x0", sl - ext[0] * Vec3::UnitZ(), sl);
            kernel::PathSegment sp;
            sp.id = "c";
            sp.degree = m.curve->p, sp.knots = m.curve->U, sp.t0 = m.t0, sp.t1 = m.t1;
            for (const Point3& q : m.curve->P) sp.poles.push_back(m.frame.toLocal(q));
            sp.a = sl, sp.b = el;
            path.push_back(sp);
            if (ext[1] > 0) line("x1", el, el + ext[1] * m.frame.dirToLocal(m.endFrame.z));
            auto sw = kernel::build(k_).pipeSweep(toKernelProfile(m.sec->region, sectionPlane(-ext[0])), path, c.cancel);
            if (!sw) {
                if (sw.error().code == "KERNEL_CANCELLED") cancelledNow = true;
                detail = sw.error().code;
                return false;
            }
            kernel::OpResult r = *sw;
            for (auto& origins : r.history.faceOrigins)
                for (auto& o : origins)
                    if (o.kind == kernel::Origin::Kind::Profile && o.role == kernel::ProfileRole::Side)
                        if (const size_t slash = o.segment.find('/'); slash != std::string::npos) o.segment.resize(slash);
            generated(r);
        } else {
            std::array<double, 2> delta{0, 0}, sAlong{0, 0};
            for (int e = 0; e < 2; ++e) {
                const MemberFrame& F = e == 0 ? m.frame : m.endFrame;
                const Vec3 out = e == 0 ? Vec3(-F.z) : F.z;
                const Point3 P = F.origin;
                const EndPlane& pl = planes[size_t(e)];
                const double cz = std::abs(pl.m.dot(out));
                const double sE = (pl.q - P).dot(pl.m) / pl.m.dot(out);
                sAlong[size_t(e)] = sE;
                if (cz > 1 - 1e-12 && std::abs(sE) < 1e-9) continue;
                delta[size_t(e)] = std::min(PI / 2, (std::abs(sE) + m.r / cz + FRAME_EXTEND_MARGIN) / std::max(m.rho - m.r, m.rho / 4));
                const double half = 2 * (m.r / cz + FRAME_EXTEND_MARGIN) + 2 * delta[size_t(e)] * (m.rho + m.r);
                cuts[size_t(e)] = std::make_tuple(m.frame.toLocal(P + sE * out), m.frame.dirToLocal(pl.m), half);
            }
            blank = m.rho * m.phi + sAlong[0] + sAlong[1];
            const double total = m.phi + delta[0] + delta[1];
            if (total > 2 * PI - 1e-6) {
                detail = "angle";
                return false;
            }
            Plane sp = sectionPlane(0);
            const Point3 cl = m.frame.toLocal(m.C);
            const Vec3 al = m.frame.dirToLocal(m.axis);
            const Eigen::AngleAxisd back(-delta[0], al);
            sp.origin = cl + back * (sp.origin - cl), sp.x = back * sp.x, sp.y = back * sp.y, sp.normal = back * sp.normal;
            auto rv = kernel::build(k_).revolve(toKernelProfile(m.sec->region, sp), kernel::Axis{cl, al}, kernel::RevolveExtent{kernel::RevolveExtent::Kind::Angle, total});
            if (!rv) {
                detail = rv.error().code;
                return false;
            }
            generated(*rv);
        }
        for (int e = 0; e < 2; ++e) {
            if (!cuts[size_t(e)]) continue;
            const auto& [o, ml, size] = *cuts[size_t(e)];
            auto tool = halfSpaceTool(k_, o, ml, size);
            if (!tool) {
                detail = tool.error().code;
                return false;
            }
            auto cut = kernel::booleans(k_).boolean(kernel::BoolKind::Subtract, body, tool->shape, c.cancel);
            if (!cut) {
                if (cut.error().code == "KERNEL_CANCELLED") cancelledNow = true;
                detail = cut.error().code;
                return false;
            }
            bases = cutBases(*cut, bases, capBases[size_t(e)]);
            body = cut->shape;
        }
        if (body.null() || kernel::mass(k_).volume(body) <= 0) {
            detail = "empty";
            return false;
        }
        if (!m.arc && !m.spline) {
            const BBox3 bb = kernel::measure(k_).bbox(body);
            blank = bb.max().z() - bb.min().z();
        }
        m.body = body, m.bases = bases, m.blank = blank, m.planes = planes, m.built = true;
        m.capBases = capBases;
        return true;
    };
    auto initialPlanes = [&](const Member& m) {
        std::array<EndPlane, 2> planes;
        for (int e = 0; e < 2; ++e)
            planes[size_t(e)] = m.ends[size_t(e)] ? *m.ends[size_t(e)] : EndPlane{e == 0 ? m.S : m.E, e == 0 ? Vec3(-m.frame.z) : m.endFrame.z};
        return planes;
    };
    auto buildOrError = [&](Member& m, const std::array<EndPlane, 2>& planes) {
        std::string detail;
        if (buildMember(m, planes, detail)) return true;
        if (!cancelledNow) memberError(m, Error("FRAME_MEMBER_BUILD").with("detail", detail));
        return false;
    };
    for (auto& m : members) {
        if (m.error) continue;
        if (cancelled(c.cancel)) return cancelledResult(cancelledOut);
        buildOrError(m, initialPlanes(m));
        if (cancelledNow) return cancelledResult(cancelledOut);
    }
    auto memberWorld = [](const MemberFrame& f) {
        Motion3 w;
        w.R.col(0) = f.x, w.R.col(1) = f.y, w.R.col(2) = f.z, w.t = f.origin;
        return w;
    };
    auto inverse = [](const Motion3& m) { return Motion3{m.R.transpose(), -(m.R.transpose() * m.t)}; };
    auto moved = [&](const kernel::Shape& s, const Motion3& m) -> std::optional<kernel::Shape> {
        auto r = kernel::build(k_).transform(s, toKernel(m));
        if (!r) return std::nullopt;
        return r->shape;
    };
    auto polygonPlate = [&](Plate& p, const std::vector<Point2>& poly, double z0, double t) {
        kernel::Profile prof;
        prof.plane.origin = Point3(0, 0, z0);
        prof.plane.x = Vec3::UnitX(), prof.plane.y = Vec3::UnitY(), prof.plane.normal = Vec3::UnitZ();
        for (size_t i = 0; i < poly.size(); ++i) {
            kernel::Segment3 sg;
            sg.id = "e" + std::to_string(i + 1);
            sg.p1 = prof.plane.toWorld(poly[i]), sg.p2 = prof.plane.toWorld(poly[(i + 1) % poly.size()]);
            prof.outer.segments.push_back(sg);
        }
        auto ex = kernel::build(k_).extrude(prof, kernel::Extent{kernel::Extent::Kind::Blind, t, {}}, false);
        if (!ex) {
            plateError(p, Error("FRAME_PLATE_BUILD").with("detail", ex.error().code));
            return;
        }
        p.body = ex->shape, p.bases = naming::assignBases(naming::OpKind::Generate, fid, *ex, {}), p.built = true;
    };
    auto builtMember = [&](const std::string& id) -> Member* {
        const int i = memberIndex(id);
        return i >= 0 && members[size_t(i)].built ? &members[size_t(i)] : nullptr;
    };
    for (auto& p : plates) {
        if (p.kind == "cap") continue;
        if (!(p.thickness > 0)) {
            plateError(p, Error("FRAME_PLATE_THICKNESS"));
            continue;
        }
        if (p.kind == "gusset") {
            Member* a = builtMember(p.members[0]);
            Member* b = builtMember(p.members[1]);
            if (!a || !b) {
                plateError(p, Error("FRAME_PLATE_MEMBER").with("member", !a ? p.members[0] : p.members[1]));
                continue;
            }
            int ea = -1, eb = -1;
            for (int i = 0; i < 2 && ea < 0; ++i)
                for (int j = 0; j < 2 && ea < 0; ++j)
                    if (((i == 0 ? a->S : a->E) - (j == 0 ? b->S : b->E)).norm() < FRAME_JOINT_TOL) ea = i, eb = j;
            if (ea < 0) {
                plateError(p, Error("FRAME_GUSSET_JOINT"));
                continue;
            }
            const Point3 P = ea == 0 ? a->S : a->E;
            const EndInfo ia = endInfo(size_t(memberIndex(a->id)), ea), ib = endInfo(size_t(memberIndex(b->id)), eb);
            const Vec3 nrm = ia.u.cross(ib.u);
            const double sn = nrm.norm(), cs = ia.u.dot(ib.u);
            if (sn < FRAME_MIN_CUT_COS) {
                plateError(p, Error("FRAME_GUSSET_JOINT"));
                continue;
            }
            const Vec3 n = nrm / sn;
            const double alpha = std::atan2(sn, cs);
            const double l1 = p.legs[0], l2 = p.legs[1], ch = p.chamfer;
            if (!(l1 > 0 && l2 > 0 && ch >= 0 && ch < std::min(l1, l2))) {
                plateError(p, Error("FRAME_GUSSET_SIZE"));
                continue;
            }
            Point3 O = P;
            double z0 = -p.thickness / 2;
            if (p.position == "center") {
                const Vec3 wa = (ib.u - cs * ia.u).normalized(), wb = (ia.u - cs * ib.u).normalized();
                double ha = -INFINITY, hb = -INFINITY;
                for (const auto& v : ia.corners) ha = std::max(ha, v.dot(wa));
                for (const auto& v : ib.corners) hb = std::max(hb, v.dot(wb));
                O = P + (hb / sn) * ia.u + (ha / sn) * ib.u;
            } else {
                double top = -INFINITY, bottom = INFINITY;
                for (const auto* ci : {&ia.corners, &ib.corners})
                    for (const auto& v : *ci) top = std::max(top, v.dot(n)), bottom = std::min(bottom, v.dot(n));
                z0 = p.position == "top" ? top : bottom - p.thickness;
            }
            p.world.origin = O, p.world.z = n, p.world.x = ia.u, p.world.y = n.cross(ia.u);
            const Point2 dirB(std::cos(alpha), std::sin(alpha));
            std::vector<Point2> poly;
            if (ch > 0) poly = {Point2(ch, 0), Point2(l1, 0), l2 * dirB, ch * dirB};
            else poly = {Point2(0, 0), Point2(l1, 0), l2 * dirB};
            p.material = a->id;
            polygonPlate(p, poly, z0, p.thickness);
        } else {
            const auto it = input->sketches.find(p.sketch);
            std::vector<const sketch::Region*> top;
            if (it != input->sketches.end())
                for (const auto& r : it->second.result.profiles.regions)
                    if (r.depth == 0) top.push_back(&r);
            if (top.size() != 1) {
                plateError(p, Error("FRAME_SHEET_SECTION").with("sketch", p.sketch));
                continue;
            }
            const Plane& fr = it->second.frame;
            p.world.origin = fr.origin, p.world.x = fr.x, p.world.y = fr.y, p.world.z = fr.normal;
            const double z0 = p.position == "front" ? 0.0 : p.position == "back" ? -p.thickness : -p.thickness / 2;
            Plane local;
            local.origin = Point3(0, 0, z0), local.x = Vec3::UnitX(), local.y = Vec3::UnitY(), local.normal = Vec3::UnitZ();
            auto ex = kernel::build(k_).extrude(toKernelProfile(*top.front(), local), kernel::Extent{kernel::Extent::Kind::Blind, p.thickness, {}}, false);
            if (!ex) {
                plateError(p, Error("FRAME_PLATE_BUILD").with("detail", ex.error().code));
                continue;
            }
            p.body = ex->shape, p.bases = naming::assignBases(naming::OpKind::Generate, fid, *ex, {}), p.built = true;
            for (const auto& m : members)
                if (m.built) {
                    p.material = m.id;
                    break;
                }
        }
    }
    std::map<std::string, kernel::Shape> preTrim;
    for (const auto& m : members)
        if (m.built)
            if (auto w = moved(m.body, memberWorld(m.frame))) preTrim[m.id] = *w;
    std::map<size_t, std::vector<const Trim*>> byMember;
    for (const auto& t : trims) {
        const int i = memberIndex(t.member);
        if (i < 0 || !members[size_t(i)].built) continue;
        byMember[size_t(i)].push_back(&t);
    }
    for (auto& [mi, ts] : byMember) {
        Member& m = members[mi];
        std::array<EndPlane, 2> planes = m.planes;
        std::vector<std::pair<int, kernel::Shape>> copeTools;
        bool bad = false;
        for (const Trim* t : ts) {
            std::vector<kernel::Shape> targets;
            std::vector<std::optional<std::pair<Point3, Vec3>>> mids;
            for (const auto& to : t->to) {
                std::optional<kernel::Shape> s;
                std::optional<std::pair<Point3, Vec3>> mid;
                if (auto pt = preTrim.find(to); pt != preTrim.end()) s = pt->second;
                for (const auto& p : plates)
                    if (p.id == to && p.kind != "cap" && p.built) {
                        s = moved(p.body, memberWorld(p.world));
                        const BBox3 b = kernel::measure(k_).bbox(p.body);
                        mid = std::make_pair(p.world.toWorld(Point3(0, 0, (b.min().z() + b.max().z()) / 2)), p.world.z);
                    }
                for (const auto& ap : input->assemblyParts)
                    if (ap.path == to && ap.local) {
                        std::vector<kernel::Shape> parts;
                        for (const auto& b : ap.local->bodies)
                            if (auto w = moved(b.shape, ap.world)) parts.push_back(*w);
                        if (!parts.empty()) s = parts.size() == 1 ? parts.front() : kernel::booleans(k_).combine(parts).shape;
                    }
                if (const auto slash = to.find('/'); !s && to[0] == 'f' && slash != std::string::npos && to.substr(0, slash) != fid)
                    if (auto fr = input->frames.find(to.substr(0, slash)); fr != input->frames.end()) {
                        const std::string mid = to.substr(slash + 1);
                        std::shared_ptr<const PartState> ms;
                        for (const auto& [id, st] : fr->second.members)
                            if (id == mid) ms = st;
                        if (ms && !ms->bodies.empty() && fr->second.report.contains("members"))
                            for (const auto& rm : fr->second.report["members"]) {
                                if (rm.value("id", std::string()) != mid || !rm.contains("world") || rm["world"].size() != 12) continue;
                                Motion3 w;
                                for (int r = 0; r < 3; ++r)
                                    for (int col = 0; col < 3; ++col) w.R(r, col) = rm["world"][size_t(r * 3 + col)].get<double>();
                                for (int r = 0; r < 3; ++r) w.t[r] = rm["world"][size_t(9 + r)].get<double>();
                                s = moved(ms->bodies.front().shape, w);
                            }
                    }
                if (!s) {
                    memberError(m, Error("FRAME_TRIM_TARGET").with("target", to));
                    bad = true;
                    break;
                }
                targets.push_back(*s);
                mids.push_back(mid);
            }
            if (bad) break;
            const MemberFrame& F = t->end == 0 ? m.frame : m.endFrame;
            const Point3 X = F.origin;
            const Vec3 out = t->end == 0 ? Vec3(-F.z) : F.z;
            if (t->mode == "cope") {
                double far = 0;
                for (const auto& s : targets) {
                    const BBox3 b = kernel::measure(k_).bbox(s);
                    for (int k = 0; k < 8; ++k) {
                        const Point3 q((k & 1) ? b.max().x() : b.min().x(), (k & 2) ? b.max().y() : b.min().y(), (k & 4) ? b.max().z() : b.min().z());
                        far = std::max(far, (q - X).dot(out));
                    }
                }
                planes[size_t(t->end)] = EndPlane{X + out * (far + FRAME_EXTEND_MARGIN), out};
                for (const auto& s : targets) copeTools.emplace_back(t->end, s);
                continue;
            }
            std::optional<double> best;
            Vec3 bestN = Vec3::Zero();
            for (size_t ti = 0; ti < targets.size(); ++ti) {
                const kernel::Shape& s = targets[ti];
                Point3 X1 = X;
                if (mids[ti]) X1 = X - (X - mids[ti]->first).dot(mids[ti]->second) * mids[ti]->second;
                const int nf = kernel::topology(k_).counts(s).faces;
                for (int f = 0; f < nf; ++f) {
                    const kernel::SurfaceInfo si = kernel::geometry(k_).faceSurface(s, f);
                    if (si.kind != kernel::SurfaceInfo::Kind::Plane) continue;
                    const Vec3 nf3 = kernel::geometry(k_).faceNormalAt(s, f, kernel::measure(k_).faceCentroid(s, f)).normalized();
                    const double den = out.dot(nf3);
                    if (!(den < -FRAME_MIN_CUT_COS)) continue;
                    const double sHit = (si.point - X1).dot(nf3) / den;
                    if (sHit < -m.L) continue;
                    if (kernel::geometry(k_).distanceToFace(s, f, X1 + out * sHit) > FRAME_TRIM_TOL) continue;
                    if (!best || sHit < *best) best = sHit, bestN = nf3;
                }
            }
            if (!best) {
                memberError(m, Error("FRAME_TRIM_MISS").with("end", std::string(t->end == 0 ? "start" : "end")));
                bad = true;
                break;
            }
            const Point3 hit = X + out * *best;
            planes[size_t(t->end)] = t->mode == "square" ? EndPlane{hit - out * (t->gap / std::max(-out.dot(bestN), FRAME_MIN_CUT_COS)), out}
                                                         : EndPlane{hit + bestN * t->gap, Vec3(-bestN)};
        }
        if (bad) {
            m.built = false;
            continue;
        }
        if (cancelled(c.cancel)) return cancelledResult(cancelledOut);
        if (!buildOrError(m, planes)) {
            if (cancelledNow) return cancelledResult(cancelledOut);
            continue;
        }
        if (!copeTools.empty()) {
            const double before = kernel::mass(k_).volume(m.body);
            const Motion3 toLocal = inverse(memberWorld(m.frame));
            for (const auto& [ce, w] : copeTools) {
                auto tl = moved(w, toLocal);
                auto cut = tl ? kernel::booleans(k_).boolean(kernel::BoolKind::Subtract, m.body, *tl, c.cancel) : Result<kernel::OpResult>(Error("KERNEL_OPERATION_FAILED"));
                if (!cut) {
                    if (cut.error().code == "KERNEL_CANCELLED") return cancelledResult(cancelledOut);
                    memberError(m, Error("FRAME_MEMBER_BUILD").with("detail", cut.error().code));
                    m.built = false;
                    break;
                }
                m.bases = cutBases(*cut, m.bases, m.capBases[size_t(ce)]);
                m.body = cut->shape;
            }
            if (m.built && !(before - kernel::mass(k_).volume(m.body) > FRAME_TRIM_MIN_VOLUME)) {
                memberError(m, Error("FRAME_TRIM_MISS").with("end", std::string(copeTools.front().first == 0 ? "start" : "end")));
                m.built = false;
            }
            if (m.built) {
                auto comps = kernel::booleans(k_).components(m.body);
                if (comps.size() > 1) {
                    bool coped[2] = {false, false};
                    for (const auto& ct : copeTools) coped[ct.first ? 1 : 0] = true;
                    const Point3 s0 = toLocal.apply(m.frame.origin), s1 = toLocal.apply(m.endFrame.origin);
                    const Point3 ref = coped[0] && coped[1] ? Point3((s0 + s1) / 2) : coped[0] ? s1 : s0;
                    size_t best = 0;
                    double bestD = std::numeric_limits<double>::infinity();
                    for (size_t i = 0; i < comps.size(); ++i)
                        if (const double d = kernel::measure(k_).distanceToShape(comps[i].first, ref); d < bestD) bestD = d, best = i;
                    std::vector<std::string> bases;
                    for (int fi : comps[best].second) bases.push_back(fi >= 0 && size_t(fi) < m.bases.size() ? m.bases[size_t(fi)] : std::string());
                    m.body = comps[best].first;
                    m.bases = std::move(bases);
                }
                const BBox3 bb = kernel::measure(k_).bbox(m.body);
                if (!m.arc && !m.spline) m.blank = bb.max().z() - bb.min().z();
            }
        }
    }
    for (auto& p : plates) {
        if (p.kind != "cap") continue;
        if (!(p.thickness > 0)) {
            plateError(p, Error("FRAME_PLATE_THICKNESS"));
            continue;
        }
        Member* m = builtMember(p.member);
        if (!m) {
            plateError(p, Error("FRAME_PLATE_MEMBER").with("member", p.member));
            continue;
        }
        const sketch::Region& reg = m->sec->region;
        if (p.fit == "inner" && reg.holes.size() != 1) {
            plateError(p, Error("FRAME_CAP_NO_HOLE"));
            continue;
        }
        auto chain = loopChain(p.fit == "inner" ? reg.holes.front() : reg.outer);
        std::optional<std::vector<thin::Seg>> segs;
        if (chain) {
            if (std::abs(p.inset) > 0) {
                thin::Failure fl;
                segs = thin::offsetChain(*chain, p.inset, "o", "oj", fl);
            } else {
                segs = chain->segs;
            }
        }
        if (!segs || segs->empty()) {
            plateError(p, Error("FRAME_CAP_CONTOUR"));
            continue;
        }
        const MemberFrame& F = p.end == 0 ? m->frame : m->endFrame;
        const EndPlane& pl = m->planes[size_t(p.end)];
        const Point3 ql = F.toLocal(pl.q);
        const Vec3 ml = F.dirToLocal(pl.m).normalized();
        const double cz = std::abs(ml.z());
        const double tz = ql.dot(ml) / ml.z();
        const double lo = p.fit == "inner" ? -p.thickness : 0.0, hi = p.fit == "inner" ? 0.0 : p.thickness;
        const bool perpendicular = cz > 1 - 1e-12;
        const double sgn = ml.z() > 0 ? 1.0 : -1.0;
        double z0, z1;
        if (perpendicular) {
            z0 = tz + sgn * lo, z1 = tz + sgn * hi;
            if (z0 > z1) std::swap(z0, z1);
        } else {
            const double reach = m->r / cz + FRAME_EXTEND_MARGIN + p.thickness / cz;
            z0 = tz - reach, z1 = tz + reach;
        }
        Plane sp;
        {
            const Point2 p0 = m->pl.apply(Point2::Zero());
            const Point2 px = m->pl.apply(Point2(1, 0)) - p0, py = m->pl.apply(Point2(0, 1)) - p0;
            sp.origin = Point3(p0.x(), p0.y(), z0);
            sp.x = Vec3(px.x(), px.y(), 0), sp.y = Vec3(py.x(), py.y(), 0), sp.normal = sp.x.cross(sp.y);
        }
        kernel::Profile prof;
        prof.plane = sp;
        for (const auto& sg : *segs) prof.outer.segments.push_back(thin::toSegment3(sg, sp));
        auto ex = kernel::build(k_).extrude(prof, kernel::Extent{kernel::Extent::Kind::Blind, z1 - z0, {}}, m->pl.mirror);
        if (!ex) {
            plateError(p, Error("FRAME_PLATE_BUILD").with("detail", ex.error().code));
            continue;
        }
        kernel::Shape body = ex->shape;
        std::vector<std::string> bases = naming::assignBases(naming::OpKind::Generate, fid, *ex, {});
        std::array<std::string, 2> capB;
        for (size_t i = 0; i < ex->history.faceOrigins.size() && i < bases.size(); ++i)
            for (const auto& o : ex->history.faceOrigins[i])
                if (o.kind == kernel::Origin::Kind::Profile && o.role != kernel::ProfileRole::Side)
                    capB[o.role == kernel::ProfileRole::CapStart ? 0 : 1] = bases[i];
        bool ok = true;
        if (!perpendicular) {
            const double size = 2 * (m->r / cz + FRAME_EXTEND_MARGIN + p.thickness / cz);
            for (int k = 0; k < 2 && ok; ++k) {
                const Point3 o = ql + ml * (k == 0 ? hi : lo);
                auto tool = halfSpaceTool(k_, o, k == 0 ? ml : Vec3(-ml), size);
                auto cut = tool ? kernel::booleans(k_).boolean(kernel::BoolKind::Subtract, body, tool->shape, c.cancel) : Result<kernel::OpResult>(tool.error());
                if (!cut) {
                    if (cut.error().code == "KERNEL_CANCELLED") return cancelledResult(cancelledOut);
                    plateError(p, Error("FRAME_PLATE_BUILD").with("detail", cut.error().code));
                    ok = false;
                    break;
                }
                bases = cutBases(*cut, bases, capB[size_t(k)]);
                body = cut->shape;
            }
        }
        if (!ok) continue;
        if (body.null() || kernel::mass(k_).volume(body) <= 0) {
            plateError(p, Error("FRAME_PLATE_BUILD").with("detail", std::string("empty")));
            continue;
        }
        MemberFrame W;
        W.origin = pl.q, W.z = pl.m.normalized();
        Vec3 x = F.x - F.x.dot(W.z) * W.z;
        if (x.norm() < 1e-9) x = F.y - F.y.dot(W.z) * W.z;
        W.x = x.normalized(), W.y = W.z.cross(W.x);
        auto inPlate = moved(body, inverse(memberWorld(W)) * memberWorld(F));
        if (!inPlate) {
            plateError(p, Error("FRAME_PLATE_BUILD").with("detail", std::string("transform")));
            continue;
        }
        p.body = *inPlate, p.bases = bases, p.world = W, p.material = m->id, p.built = true;
    }
    FrameEntry fe;
    Json jm = Json::array();
    auto vec = [](const Vec3& v) { return Json::array({v.x(), v.y(), v.z()}); };
    auto worldJson = [](const MemberFrame& f) {
        Json w = Json::array();
        for (int r = 0; r < 3; ++r)
            for (const Vec3* col : {&f.x, &f.y, &f.z}) w.push_back((*col)[r]);
        for (int r = 0; r < 3; ++r) w.push_back(f.origin[r]);
        return w;
    };
    for (auto& m : members) {
        Json rec{{"id", m.id}, {"group", m.group}, {"segment", m.segment}, {"library", m.library}, {"row", m.row}};
        if (m.error || !m.built) {
            rec["error"] = {{"code", m.error ? m.error->code : std::string("FRAME_MEMBER_BUILD")}};
            jm.push_back(rec);
            continue;
        }
        if (m.extracted) rec["extracted"] = true;
        auto ms = std::make_shared<PartState>();
        ms->bodies.push_back({fid, m.body, m.bases});
        ms->names = naming::computeNames(k_, {{fid, m.body, m.bases}});
        if (!m.extracted) fe.members.emplace_back(m.id, ms);
        const auto& planes = m.planes;
        rec["element"] = m.sec->element;
        rec["title"] = m.sec->title;
        rec["length"] = m.L;
        rec["world"] = worldJson(m.frame);
        rec["ends"] = Json::array({Json{{"q", vec(planes[0].q)}, {"m", vec(planes[0].m)}},
                                        Json{{"q", vec(planes[1].q)}, {"m", vec(planes[1].m)}}});
        std::optional<double> neutral;
        if (m.arc && bends[m.gi].on) {
            const Point2 pc = m.pl.apply(m.sec->quantities.centroid);
            Vec3 d = m.frame.toWorld(Point3(pc.x(), pc.y(), 0)) - m.C;
            d -= d.dot(m.axis.normalized()) * m.axis.normalized();
            neutral = d.norm();
            m.blank += (*neutral - m.rho) * m.phi + 2 * bends[m.gi].grip;
            if (std::abs(*neutral - bends[m.gi].radius) > FRAME_BEND_RADIUS_TOL)
                c.warning(Error("FRAME_BEND_RADIUS").with("member", m.id).with("radius", *neutral).with("machine", bends[m.gi].radius));
        }
        rec["blank"] = m.blank;
        if (m.arc) {
            Json we = Json::array();
            for (int r = 0; r < 3; ++r)
                for (const Vec3* col : {&m.endFrame.x, &m.endFrame.y, &m.endFrame.z}) we.push_back((*col)[r]);
            rec["bend"] = {{"radius", m.rho}, {"angle", m.phi}, {"endWorld", we}, {"center", vec(m.C)}, {"axis", vec(m.axis)}};
            if (neutral) {
                rec["bend"]["neutral"] = *neutral;
                rec["bend"]["grip"] = bends[m.gi].grip;
                rec["bend"]["machine"] = bends[m.gi].radius;
            }
        }
        if (m.spline) {
            Json we = Json::array(), pts = Json::array();
            for (int r = 0; r < 3; ++r)
                for (const Vec3* col : {&m.endFrame.x, &m.endFrame.y, &m.endFrame.z}) we.push_back((*col)[r]);
            for (int i = 0; i <= FRAME_SPLINE_POINTS; ++i) {
                const Point3 q = i == 0 ? m.S : i == FRAME_SPLINE_POINTS ? m.E : approx::eval(*m.curve, m.t0 + (m.t1 - m.t0) * i / FRAME_SPLINE_POINTS);
                pts.push_back(vec(q));
            }
            rec["spline"] = {{"endWorld", we}, {"points", pts}};
        }
        rec["area"] = m.sec->region.area;
        rec["symmetry"] = m.sec->symmetry;
        Json se = Json::array();
        const double cs = std::cos(-m.pl.angle), sn = std::sin(-m.pl.angle);
        for (int e = 0; e < 2; ++e) {
            const Vec3 ml = (e == 0 ? m.frame : m.endFrame).dirToLocal(planes[size_t(e)].m);
            double du = cs * ml.x() - sn * ml.y(), dv = sn * ml.x() + cs * ml.y();
            if (m.pl.mirror) du = -du;
            se.push_back(Json::array({du, dv, ml.z()}));
        }
        rec["sectionEnds"] = se;
        rec["mirror"] = m.pl.mirror;
        Json coped = Json::array();
        for (const auto& t : trims)
            if (t.member == m.id && t.mode == "cope") coped.push_back(t.end == 0 ? "start" : "end");
        if (!coped.empty()) rec["coped"] = coped;
        jm.push_back(rec);
    }
    Json jp = Json::array();
    for (auto& p : plates) {
        Json rec{{"id", p.id}, {"kind", p.kind}, {"thickness", p.thickness}};
        if (p.kind == "cap") rec["member"] = p.member, rec["end"] = p.end == 0 ? "start" : "end";
        if (p.kind == "gusset") rec["members"] = Json::array({p.members[0], p.members[1]});
        if (p.kind == "sheet") rec["sketch"] = p.sketch;
        if (!p.built) {
            rec["error"] = {{"code", p.error ? p.error->code : std::string("FRAME_PLATE_BUILD")}};
            jp.push_back(rec);
            continue;
        }
        if (p.extracted) rec["extracted"] = true;
        auto ps = std::make_shared<PartState>();
        ps->bodies.push_back({fid, p.body, p.bases});
        ps->names = naming::computeNames(k_, {{fid, p.body, p.bases}});
        if (!p.extracted) fe.members.emplace_back(p.id, ps);
        rec["world"] = worldJson(p.world);
        const BBox3 bb = kernel::measure(k_).bbox(p.body);
        rec["size"] = Json::array({bb.max().x() - bb.min().x(), bb.max().y() - bb.min().y()});
        rec["area"] = kernel::mass(k_).volume(p.body) / p.thickness;
        if (const int mi = memberIndex(p.material); mi >= 0) {
            rec["library"] = members[size_t(mi)].library;
            rec["element"] = members[size_t(mi)].sec->element;
        }
        if (!p.ownMaterial.is_null()) rec["material"] = p.ownMaterial;
        jp.push_back(rec);
    }
    Json jn = Json::array();
    for (const auto& n : nodes) {
        Json ids = Json::array();
        for (const auto& [i, e] : n.ends) ids.push_back(members[i].id);
        Json rn{{"at", Json::array({n.at.x(), n.at.y(), n.at.z()})}, {"members", ids}, {"corner", n.kind}};
        if (n.joint >= 0) rn["joint"] = n.joint;
        jn.push_back(rn);
    }
    for (const auto& t : trims) {
        const int i = memberIndex(t.member);
        if (i < 0 || !members[size_t(i)].built) continue;
        const Member& m = members[size_t(i)];
        const Point3 at = t.end == 0 ? m.frame.origin : m.endFrame.origin;
        for (const auto& to : t.to) {
            if (std::any_of(plates.begin(), plates.end(), [&](const Plate& p) { return p.id == to; })) continue;
            Json rn{{"at", Json::array({at.x(), at.y(), at.z()})}};
            if (const int j = memberIndex(to); j >= 0) {
                if (!members[size_t(j)].built) continue;
                rn["members"] = Json::array({t.member, to});
                rn["corner"] = "tee";
            } else {
                rn["members"] = Json::array({t.member});
                rn["corner"] = "part";
                rn["target"] = to;
            }
            jn.push_back(rn);
        }
    }
    {
        std::vector<std::array<int, 2>> link(members.size(), {-1, -1});
        for (const auto& n : nodes) {
            if (n.ends.size() != 2 || (n.kind != "miter" && n.kind != "butt1" && n.kind != "butt2")) continue;
            const auto [ia, ea] = n.ends[0];
            const auto [ib, eb] = n.ends[1];
            const Member &A = members[ia], &B = members[ib];
            if (A.gi != B.gi || !A.built || !B.built || A.extracted || B.extracted || A.spline || B.spline || !(A.arc || B.arc)) continue;
            const Vec3 ua = ea == 0 ? A.frame.z : Vec3(-A.endFrame.z), ub = eb == 0 ? B.frame.z : Vec3(-B.endFrame.z);
            if (ua.dot(ub) > -(1 - FRAME_PARALLEL_TOL)) continue;
            link[ia][size_t(ea)] = int(ib), link[ib][size_t(eb)] = int(ia);
        }
        std::vector<bool> done(members.size(), false);
        for (size_t i = 0; i < members.size(); ++i) {
            if (done[i] || (link[i][0] < 0 && link[i][1] < 0)) continue;
            std::vector<size_t> comp{i};
            done[i] = true;
            for (size_t q = 0; q < comp.size(); ++q)
                for (int e = 0; e < 2; ++e)
                    if (const int j = link[comp[q]][size_t(e)]; j >= 0 && !done[size_t(j)]) done[size_t(j)] = true, comp.push_back(size_t(j));
            auto degree = [&](size_t k) { return int(link[k][0] >= 0) + int(link[k][1] >= 0); };
            std::sort(comp.begin(), comp.end());
            const auto startIt = std::find_if(comp.begin(), comp.end(), [&](size_t k) { return degree(k) == 1; });
            if (startIt == comp.end()) continue;
            std::vector<size_t> path{*startIt};
            for (int prev = -1, cur = int(*startIt);;) {
                int next = -1;
                for (int e = 0; e < 2; ++e)
                    if (link[size_t(cur)][size_t(e)] >= 0 && link[size_t(cur)][size_t(e)] != prev) next = link[size_t(cur)][size_t(e)];
                if (next < 0) break;
                prev = cur, cur = next;
                path.push_back(size_t(cur));
            }
            double L = 0, grip = 0;
            Json ids = Json::array();
            for (size_t k : path) {
                double b = jm[k]["blank"].get<double>();
                if (jm[k].contains("bend") && jm[k]["bend"].contains("grip")) {
                    const double g = jm[k]["bend"]["grip"].get<double>();
                    b -= 2 * g;
                    grip = std::max(grip, g);
                }
                L += b;
                ids.push_back(members[k].id);
            }
            L += 2 * grip;
            jm[path.front()]["chain"] = {{"members", ids}, {"blank", L}};
            for (size_t q = 1; q < path.size(); ++q) jm[path[q]]["chainOf"] = members[path.front()].id;
        }
    }
    fe.report = {{"members", jm}, {"nodes", jn}};
    if (!plates.empty()) fe.report["plates"] = jp;
    if (std::none_of(members.begin(), members.end(), [](const Member& m) { return m.built; })) c.warning(Error("FRAME_EMPTY"));
    st->frames[fid] = std::move(fe);
    return finish(c, st);
}

}
