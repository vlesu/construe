// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"

#include "gear/involute.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "sheet/sheet_fwd.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/tolerances.h"
#include "regen/part_queries.h"
#include "regen/regen.h"
#include "regen/spline_tables.h"

#include <cmath>
#include <map>

namespace construe::regen {

using namespace detail;

namespace {

kernel::Segment3 toKernel(const gear::Seg& s, const Plane& pl) {
    kernel::Segment3 k;
    k.id = s.id;
    switch (s.kind) {
        case gear::Seg::Kind::Line:
            k.kind = kernel::Segment3::Kind::Line;
            k.p1 = pl.toWorld(s.a), k.p2 = pl.toWorld(s.b);
            break;
        case gear::Seg::Kind::Arc:
            k.kind = kernel::Segment3::Kind::Arc;
            k.center = pl.toWorld(s.center), k.radius = s.radius;
            k.start = pl.toWorld(s.ccw ? s.a : s.b), k.end = pl.toWorld(s.ccw ? s.b : s.a);
            k.reversed = !s.ccw;
            break;
        case gear::Seg::Kind::Circle:
            k.kind = kernel::Segment3::Kind::Circle;
            k.center = pl.toWorld(s.center), k.radius = s.radius;
            break;
        default:
            k.kind = kernel::Segment3::Kind::Spline;
            for (const auto& p : s.curve.poles) k.poles.push_back(pl.toWorld(p));
            k.weights = s.curve.weights, k.knots = s.curve.knots, k.mults = s.curve.mults, k.degree = s.curve.degree;
            break;
    }
    return k;
}

kernel::Loop3 toKernel(const gear::Loop& l, const Plane& pl) {
    kernel::Loop3 out;
    for (const auto& s : l) out.segments.push_back(toKernel(s, pl));
    return out;
}

gear::Seg circleSeg(const std::string& id, double r) {
    gear::Seg c;
    c.kind = gear::Seg::Kind::Circle;
    c.id = id;
    c.radius = r;
    c.a = c.b = Point2(r, 0);
    return c;
}

gear::Section fillSection(double r0, double r1, bool sector, double t0, double t1) {
    gear::Section s;
    if (!sector) {
        s.outer = {circleSeg("w1", r1)};
        s.holes.push_back({circleSeg("w2", r0)});
        return s;
    }
    auto P = [](double r, double a) { return Point2(r * std::cos(a), r * std::sin(a)); };
    gear::Seg outer, line1, inner, line2;
    outer.kind = gear::Seg::Kind::Arc, outer.id = "w1", outer.radius = r1, outer.a = P(r1, t0), outer.b = P(r1, t1), outer.ccw = true;
    line1.kind = gear::Seg::Kind::Line, line1.id = "w2", line1.a = P(r1, t1), line1.b = P(r0, t1);
    inner.kind = gear::Seg::Kind::Arc, inner.id = "w3", inner.radius = r0, inner.a = P(r0, t1), inner.b = P(r0, t0), inner.ccw = false;
    line2.kind = gear::Seg::Kind::Line, line2.id = "w4", line2.a = P(r0, t0), line2.b = P(r1, t0);
    s.outer = {outer, line1, inner, line2};
    return s;
}

kernel::Profile toProfile(const gear::Section& s, const Plane& pl) {
    kernel::Profile p;
    p.plane = pl;
    p.outer = toKernel(s.outer, pl);
    for (const auto& h : s.holes) p.holes.push_back(toKernel(h, pl));
    return p;
}

}

EvalPtr RegenEngine::evalGear(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& def = c.f.pattern()->def();
    const std::string form = def.value("form", std::string());
    if (form == "rack") return evalGearRack(c, input, st, cancelledOut);
    if (form == "bevel") return evalGearBevel(c, input, st, cancelledOut);
    if (form == "worm") return evalGearWorm(c, input, st, cancelledOut);
    if (form == "wormWheel") return evalGearWormWheel(c, input, st, cancelledOut);
    return evalGearSpur(c, input, st, cancelledOut, def);
}

EvalPtr RegenEngine::evalGearSpur(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut,
                                  const Json& d) {
    const doc::Feature& f = c.f;
    const auto cf = cylinderFaceRef(c, *input, d["face"].get<std::string>(), "/face");
    if (!cf) return finish(c, input);
    const auto& fe = *cf->face;
    const kernel::Shape& sh = *cf->shape;
    const kernel::SurfaceInfo& si = cf->surface;
    const Vec3 a = cf->axis;
    const Vec3 u = a.unitOrthogonal();
    const double rFace = si.radius;
    const bool internal = cf->internal;
    const auto m = c.field(d["module"].get<std::string>(), expr::LENGTH, "/module");
    if (!m) return finish(c, input);
    const auto zv = c.field(d["teeth"].get<std::string>(), expr::DIMLESS, "/teeth");
    if (!zv) return finish(c, input);
    double x = 0;
    if (d.contains("shift")) {
        const auto xv = c.field(d["shift"].get<std::string>(), expr::DIMLESS, "/shift");
        if (!xv) return finish(c, input);
        x = *xv;
    }
    if (std::abs(*zv - std::round(*zv)) > GEAR_TEETH_INT_TOL || std::abs(*zv) > 1e6) {
        c.badValue("teeth", *zv, "/teeth");
        return finish(c, input);
    }
    gear::Params gp{*m, int(std::lround(*zv)), x, internal};
    if (d.contains("helix")) {
        const auto hv = c.field(d["helix"].get<std::string>(), expr::ANGLE, "/helix");
        if (!hv) return finish(c, input);
        gp.beta = *hv;
    }
    gp.left = d.value("hand", std::string("right")) == "left";
    const bool spline = d.contains("spline");
    double splineD = 0, mateZ = 0, reliefDepth = 0, rootReliefDepth = 0;
    std::optional<SplineFit> splineFit;
    if (spline) {
        const Json& sp = d["spline"];
        const std::string centering = sp.value("centering", std::string("flank"));
        const bool round = sp.value("root", std::string("flat")) == "round";
        if (centering == "inner" && round) {
            c.badValue("spline", 0, "/spline/root");
            return finish(c, input);
        }
        gp.rack = gear::splineRack(internal, {centering == "diameter", round, centering == "inner"});
        const auto Dv = c.field(sp["diameter"].get<std::string>(), expr::LENGTH, "/spline/diameter");
        if (!Dv) return finish(c, input);
        splineD = *Dv;
        gp.x = gear::splineShift(splineD, *m, gp.z);
        if (sp.contains("fit")) {
            const Json& fd = sp["fit"];
            auto split = [](const std::string& v) {
                const size_t k = v.find('/');
                return k == std::string::npos ? std::make_pair(v, std::string()) : std::make_pair(v.substr(0, k), v.substr(k + 1));
            };
            const auto [hf, sf] = split(fd.value("flank", std::string()));
            const auto [hd, sd] = split(fd.value("diameter", std::string()));
            splineFit = SplineFit{hf, sf, hd, sd};
            const SplineCentring sc = centering == "diameter" ? SplineCentring::Diameter : centering == "inner" ? SplineCentring::Inner : SplineCentring::Flank;
            if (splineFitError(sc, *splineFit)) {
                c.badValue("spline.fit", 0, "/spline/fit");
                return finish(c, input);
            }
        }
        if (!splineSizeInTable(splineD, *m, gp.z))
            c.warning(Error("REGEN_GEAR_SPLINE_SIZE").with("diameter", splineD).with("module", *m).with("teeth", double(gp.z)));
    } else {
        const std::string rk = d.value("rack", std::string("A"));
        static const std::map<std::string, gear::RackType> racks = {
            {"A", gear::RackType::A},   {"B", gear::RackType::B},   {"C", gear::RackType::C},   {"D", gear::RackType::D},
            {"1", gear::RackType::T1}, {"2", gear::RackType::T2}, {"3", gear::RackType::T3}, {"4", gear::RackType::T4}};
        const auto rt = racks.find(rk);
        gp.rack = gear::basicRack(rt == racks.end() ? gear::RackType::A : rt->second);
        gp.mainLeft = d.value("mainFlank", std::string("right")) == "left";
        if (d.contains("mate")) {
            const Json& md = d["mate"];
            const auto mz = c.field(md["teeth"].get<std::string>(), expr::DIMLESS, "/mate/teeth");
            if (!mz) return finish(c, input);
            if (std::abs(*mz - std::round(*mz)) > GEAR_TEETH_INT_TOL || std::abs(*mz) > 1e6) {
                c.badValue("mate.teeth", *mz, "/mate/teeth");
                return finish(c, input);
            }
            gear::Mate mt;
            mt.z = int(std::lround(*mz)), mateZ = *mz;
            if (md.contains("shift")) {
                const auto mx = c.field(md["shift"].get<std::string>(), expr::DIMLESS, "/mate/shift");
                if (!mx) return finish(c, input);
                mt.x = *mx;
            }
            mt.internal = md.value("internal", false);
            gp.mate = mt;
        }
        if (d.contains("relief")) {
            const Json& rd = d["relief"];
            const auto dv = c.field(rd["depth"].get<std::string>(), expr::LENGTH, "/relief/depth");
            if (!dv) return finish(c, input);
            const auto hv = c.field(rd["height"].get<std::string>(), expr::LENGTH, "/relief/height");
            if (!hv) return finish(c, input);
            gp.relief = {*dv, *hv, rd.value("shape", std::string("linear")) == "parabolic"};
            reliefDepth = *dv;
            if (!(*dv > 0) || !(*hv > 0)) {
                c.badValue("relief", *dv > 0 ? *hv : *dv, "/relief");
                return finish(c, input);
            }
        }
        if (d.contains("rootRelief")) {
            const Json& rd = d["rootRelief"];
            const auto dv = c.field(rd["depth"].get<std::string>(), expr::LENGTH, "/rootRelief/depth");
            if (!dv) return finish(c, input);
            const auto hv = c.field(rd["height"].get<std::string>(), expr::LENGTH, "/rootRelief/height");
            if (!hv) return finish(c, input);
            gp.rootRelief = {*dv, *hv, rd.value("shape", std::string("linear")) == "parabolic"};
            rootReliefDepth = *dv;
            if (!(*dv > 0) || !(*hv > 0)) {
                c.badValue("rootRelief", *dv > 0 ? *hv : *dv, "/rootRelief");
                return finish(c, input);
            }
        }
    }
    auto geo = gear::geometry(gp);
    if (!geo) {
        Error e = geo.error();
        if (e.code == "GEAR_BAD_VALUE") {
            const std::string name = *e.stringParam("name");
            if (name == "shift" && spline) c.badValue("spline.diameter", splineD, "/spline/diameter");
            else if (name == "mate") c.badValue("mate", mateZ, "/mate");
            else if (name == "relief") c.badValue("relief", reliefDepth, "/relief");
            else if (name == "rootRelief") c.badValue("rootRelief", rootReliefDepth, "/rootRelief");
            else if (name == "helix") c.badValue("helix", gp.beta, "/helix");
            else c.badValue(name, name == "module" ? *m : name == "teeth" ? double(gp.z) : x, "/" + name);
        } else {
            c.error(e, "/teeth");
        }
        return finish(c, input);
    }
    const bool add = d.value("operation", std::string("cut")) == "add";
    const double D = 2 * rFace;
    const bool smaller = D < geo->da - GEAR_DIAMETER_TOL, larger = D > geo->da + GEAR_DIAMETER_TOL;
    if (add) {
        if (internal ? D < geo->df - GEAR_DIAMETER_TOL : D > geo->df + GEAR_DIAMETER_TOL) {
            c.error(Error("REGEN_GEAR_ROOT_DIAMETER").with("actual", D).with("expected", geo->df), "/face");
            return finish(c, input);
        }
    } else if (internal ? larger : smaller) {
        c.error(Error("REGEN_GEAR_DIAMETER").with("actual", D).with("expected", geo->da), "/face");
        return finish(c, input);
    }
    if (!add && (internal ? smaller : larger))
        c.warning(Error("REGEN_GEAR_DIAMETER_TRIMMED").with("actual", D).with("expected", geo->da));
    const bool overlapByWidth = gp.beta > 0 && gp.mate;
    if (!overlapByWidth)
        for (const auto& w : geo->warnings) c.warning(w);
    const auto range = kernel::axialRange(k_, sh, fe.face, si.point, a);
    if (!range) {
        c.error(refGeometry("face", "face not cylindrical"), "/face");
        return finish(c, input);
    }
    double width = range->second - range->first;
    if (d.contains("width")) {
        const auto v = c.field(d["width"].get<std::string>(), expr::LENGTH, "/width");
        if (!v) return finish(c, input);
        if (*v <= 0 || *v > width + GEAR_WIDTH_TOL) {
            c.badValue("width", *v, "/width");
            return finish(c, input);
        }
        width = std::min(*v, width);
    }
    if (overlapByWidth) {
        gp.width = width;
        if (auto g2 = gear::geometry(gp)) geo = std::move(g2);
        for (const auto& w : geo->warnings) c.warning(w);
    }
    const bool rev = d.contains("reverse") && d["reverse"].get<bool>();
    const Vec3 dir = rev ? Vec3(-a) : a;
    Plane pl;
    pl.origin = si.point + (rev ? range->second : range->first) * a;
    pl.normal = dir;
    pl.x = u;
    pl.y = dir.cross(u);
    gear::Layout lay;
    if (d.contains("phase")) {
        const auto v = c.field(d["phase"].get<std::string>(), expr::ANGLE, "/phase");
        if (!v) return finish(c, input);
        lay.phase = *v;
    }
    if (d.contains("sector")) {
        const Json& sd = d["sector"];
        lay.sector = true;
        if (sd.contains("faces")) {
            double ang[2] = {0, 0};
            std::optional<naming::EntityRef> refs[2];
            for (int i = 0; i < 2; ++i)
                refs[i] = resolveOne(c, *input, sd["faces"][size_t(i)].get<std::string>(), naming::EntityKind::Face,
                                     "/sector/faces/" + std::to_string(i));
            if (c.hasError()) return finish(c, input);
            for (int i = 0; i < 2; ++i) {
                const std::string sub = "/sector/faces/" + std::to_string(i);
                const auto& r = refs[i];
                const auto& e = input->names.faces.at(r->index);
                const kernel::Shape& bs = input->bodies.at(e.body).shape;
                Vec3 w = kernel::measure(k_).faceCentroid(bs, e.face) - pl.origin;
                w -= w.dot(dir) * dir;
                if (kernel::geometry(k_).faceSurface(bs, e.face).kind != kernel::SurfaceInfo::Kind::Plane || w.norm() < REF_DEGENERATE_TOL) {
                    c.error(refGeometry("sector.faces", "face not planar"), sub);
                    return finish(c, input);
                }
                ang[i] = std::atan2(w.dot(pl.y), w.dot(pl.x));
            }
            lay.start = ang[0];
            lay.angle = std::fmod(ang[1] - ang[0] + 4 * PI, 2 * PI);
        } else {
            const auto s0 = c.field(sd["start"].get<std::string>(), expr::ANGLE, "/sector/start");
            if (!s0) return finish(c, input);
            const auto s1 = c.field(sd["angle"].get<std::string>(), expr::ANGLE, "/sector/angle");
            if (!s1) return finish(c, input);
            lay.start = *s0, lay.angle = *s1;
        }
        if (!(lay.angle > 0) || lay.angle >= 2 * PI - gear::GEAR_ANGLE_TOL) {
            c.badValue("sector", lay.angle, "/sector");
            return finish(c, input);
        }
    }
    const double ra = geo->da / 2;
    const double aux = internal ? 0.5 * std::min(ra, rFace) : std::max(ra, rFace) + *m;
    const double tipShift = add || smaller || larger ? 0.0 : GEAR_TIP_SHIFT * *m;
    auto sec = gear::toolSection(gp, lay, aux, tipShift);
    if (!sec) {
        c.error(sec.error(), lay.sector ? "/sector" : "/teeth");
        return finish(c, input);
    }
    kernel::Extent ext;
    ext.kind = kernel::Extent::Kind::Blind;
    ext.depth = width;
    Plane toolPlane = pl;
    kernel::Extent toolExt = ext;
    {
        const BBox3 bb = kernel::measure(k_).bbox(sh);
        double lo = 1e300, hi = -1e300;
        for (int i = 0; i < 8; ++i) {
            const double t = (bb.corner(static_cast<BBox3::CornerType>(i)) - si.point).dot(a);
            lo = std::min(lo, t), hi = std::max(hi, t);
        }
        const double r0 = rev ? range->second - width : range->first, r1 = rev ? range->second : range->first + width;
        const bool freeLow = r0 <= lo + GEAR_WIDTH_TOL, freeHigh = r1 >= hi - GEAR_WIDTH_TOL;
        const double eStart = (rev ? freeHigh : freeLow) ? *m : 0.0, eEnd = (rev ? freeLow : freeHigh) ? *m : 0.0;
        toolPlane.origin = pl.origin - eStart * dir;
        toolExt.depth = width + eStart + eEnd;
    }
    auto record = [&] {
        GearEntry g;
        g.feature = f.id();
        g.internal = internal;
        g.sector = lay.sector;
        g.module = *m, g.shift = gp.x, g.teeth = gp.z, g.formed = sec->teeth;
        g.rack = gp.rack.designation;
        g.spline = spline;
        g.alpha = gp.rack.alpha, g.alphaN = gp.rack.alphaN > 0 ? gp.rack.alphaN : gp.rack.alpha;
        if (spline) {
            const Json& sp = d["spline"];
            g.centering = sp.value("centering", std::string("flank"));
            g.roundRoot = sp.value("root", std::string("flat")) == "round";
            g.nominal = splineD;
            if (splineFit) {
                const SplineCentring sc = g.centering == "diameter" ? SplineCentring::Diameter
                                          : g.centering == "inner"  ? SplineCentring::Inner
                                                                    : SplineCentring::Flank;
                g.designation = splineDesignation(splineD, *m, sc, *splineFit, internal ? SplinePart::Hub : SplinePart::Shaft);
            }
        }
        g.accuracy = d.value("accuracy", std::string());
        g.origin = pl.origin, g.dir = dir, g.ref = u, g.width = width;
        const double tau = 2 * PI / gp.z;
        g.start = lay.sector ? lay.start : lay.phase;
        g.angle = lay.sector ? sec->teeth * tau : 0;
        g.d = geo->d, g.da = geo->da, g.df = geo->df;
        g.beta = gp.beta, g.left = gp.left;
        const double rf = geo->df / 2, dr = GEAR_FILL_DEPTH * *m;
        const gear::Section fs = internal ? fillSection(ra, rf + dr, g.sector, g.start, g.start + g.angle)
                                          : fillSection(rf - dr, ra, g.sector, g.start, g.start + g.angle);
        if (auto fr2 = kernel::build(k_).extrude(toProfile(fs, pl), ext, false)) g.fill = fr2->shape;
        st->gears.push_back(std::move(g));
    };
    const double addOverlap = GEAR_ADD_OVERLAP * *m;
    const gear::Section ring = internal ? fillSection(ra, rFace + addOverlap, lay.sector, lay.start, lay.start + lay.angle)
                                        : fillSection(rFace - addOverlap, ra, lay.sector, lay.start, lay.start + lay.angle);
    if (sheetIntact(*input) && input->bodies.at(fe.body).id == input->sheet->body) {
        if (gp.beta > 0) {
            c.badValue("helix", gp.beta, "/helix");
            return finish(c, input);
        }
        sheet::Model sm = *input->sheet->model;
        const std::string owner = fe.base.substr(0, fe.base.find('.'));
        const auto wall = sheet::wallOfRim(sm, a, kernel::geometry(k_).closestPointOnFace(sh, fe.face, kernel::measure(k_).faceCentroid(sh, fe.face)));
        if (!wall) {
            c.error(Error("SHEET_GEAR_PLANE").with("id", owner).with("name", fe.full).with("ids", std::vector<std::string>{fe.full}), "/face");
            return finish(c, input);
        }
        const Transform3 toFlat = sheet::fold(sm, *wall).inverse();
        const double T = sm.params.thickness;
        const double z0 = (toFlat * pl.origin).z(), z1 = (toFlat * Point3(pl.origin + width * dir)).z();
        if (std::abs(std::min(z0, z1)) > sheet::SHEET_MATCH_TOL || std::abs(std::max(z0, z1) - T) > sheet::SHEET_MATCH_TOL) {
            c.error(Error("SHEET_GEAR_THICKNESS").with("id", owner).with("name", fe.full).with("actual", width).with("expected", T),
                    d.contains("width") ? "/width" : "/face");
            return finish(c, input);
        }
        const auto label = [&](const std::string& id) { return f.id() + ".side(" + id + ")"; };
        auto toolRegion = sheet::regionFromProfile(toProfile(*sec, pl), toFlat, label);
        auto ringRegion = sheet::regionFromProfile(toProfile(ring, pl), toFlat, label);
        if (!toolRegion || !ringRegion) {
            c.error(Error("SHEET_PROFILE_INVALID").with("detail", std::string("ellipse")), "/face");
            return finish(c, input);
        }
        if (add) sm.pieces[size_t(*wall)].ops.push_back({sheet::PieceOp::Kind::Add, std::move(*ringRegion), {std::move(*toolRegion)}});
        else sheet::addCut(sm, std::move(*toolRegion), f.id(), *wall);
        record();
        return sheetRebuild(c, input, st, cancelledOut, std::move(sm));
    }
    if (add) {
        toolPlane.origin = pl.origin - *m * dir;
        toolExt.depth = width + 2 * *m;
    }
    Result<kernel::OpResult> r = Error("REGEN_INTERNAL");
    if (gp.beta > 0) {
        const double rate = (gp.left ? -1.0 : 1.0) * std::tan(gp.beta) / (geo->d / 2);
        const double before = (pl.origin - toolPlane.origin).dot(dir);
        gear::Layout turned = lay;
        turned.phase -= rate * before, turned.start -= rate * before;
        auto ts = gear::toolSection(gp, turned, aux, tipShift);
        if (!ts) {
            c.error(ts.error(), lay.sector ? "/sector" : "/teeth");
            return finish(c, input);
        }
        kernel::PathSegment ps;
        ps.id = "h1";
        ps.a = toolPlane.origin, ps.b = toolPlane.origin + toolExt.depth * dir;
        kernel::SweepOptions so;
        so.twist = rate * toolExt.depth;
        r = kernel::build(k_).pipeSweepWith(toProfile(*ts, toolPlane), {ps}, so, c.cancel);
    } else {
        r = kernel::build(k_).extrude(toProfile(*sec, toolPlane), toolExt, false);
    }
    if (!r) {
        c.kernelError(r.error());
        return fail(c, input, cancelledOut);
    }
    ToolBuild tb = generatedTool(c, *r);
    if (gp.beta > 0)
        for (auto& b : tb.bases)
            for (size_t p = b.find("/h1)"); p != std::string::npos; p = b.find("/h1)", p)) b.erase(p, 3);
    if (add) {
        auto rr = kernel::build(k_).extrude(toProfile(ring, pl), ext, false);
        if (!rr) {
            c.kernelError(rr.error());
            return fail(c, input, cancelledOut);
        }
        const ToolBuild ringTool = generatedTool(c, *rr);
        auto teeth = kernel::booleans(k_).boolean(kernel::BoolKind::Subtract, ringTool.shape, tb.shape, c.cancel);
        if (!teeth) {
            c.kernelError(teeth.error());
            return fail(c, input, cancelledOut);
        }
        c.kernelWarnings(teeth->warnings);
        std::vector<Error> nw;
        tb.bases = naming::assignBases(naming::OpKind::Boolean, f.id(), *teeth, {inputOf(ringTool.bases), inputOf(tb.bases)}, &nw);
        for (auto& w : nw) c.warning(w);
        tb.shape = teeth->shape;
    }
    return commitTool(c, input, st, add ? "add" : "cut", tb, cancelledOut, {{}, record});
}

}

namespace construe::regen {

using namespace detail;

EvalPtr RegenEngine::evalGearRack(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const doc::Feature& f = c.f;
    const Json& d = f.pattern()->def();
    const auto fr = resolveOne(c, *input, d["face"].get<std::string>(), naming::EntityKind::Face, "/face");
    if (!fr) return finish(c, input);
    const auto& fe = input->names.faces.at(fr->index);
    const kernel::Shape& sh = input->bodies.at(fe.body).shape;
    const kernel::SurfaceInfo si = kernel::geometry(k_).faceSurface(sh, fe.face);
    if (si.kind != kernel::SurfaceInfo::Kind::Plane) {
        c.error(refGeometry("face", "face not planar"), "/face");
        return finish(c, input);
    }
    const Point3 fc = kernel::measure(k_).faceCentroid(sh, fe.face);
    const Vec3 n = kernel::geometry(k_).faceNormalAt(sh, fe.face, fc).normalized();
    const auto er = resolveOne(c, *input, d["edge"].get<std::string>(), naming::EntityKind::Edge, "/edge");
    if (!er) return finish(c, input);
    const auto& ee = input->names.edges.at(er->index);
    const kernel::CurveInfo ci = kernel::geometry(k_).edgeCurve(input->bodies.at(ee.body).shape, ee.logical);
    const double tolIn = GEAR_WIDTH_TOL;
    if (ci.kind != kernel::CurveInfo::Kind::Line || (ci.p2 - ci.p1).norm() < kernel::KERNEL_MIN_DIMENSION) {
        c.error(refGeometry("edge", "edge not straight"), "/edge");
        return finish(c, input);
    }
    if (std::abs((ci.p1 - fc).dot(n)) > tolIn || std::abs((ci.p2 - fc).dot(n)) > tolIn) {
        c.error(refGeometry("edge", "edge not in the face"), "/edge");
        return finish(c, input);
    }
    const bool rev = d.contains("reverse") && d["reverse"].get<bool>();
    const Point3 e0 = rev ? ci.p2 : ci.p1;
    const Vec3 X = (rev ? Vec3(ci.p1 - ci.p2) : Vec3(ci.p2 - ci.p1)).normalized();
    Vec3 w = n.cross(X).normalized();
    if ((fc - e0).dot(w) < 0) w = -w;
    const auto m = c.field(d["module"].get<std::string>(), expr::LENGTH, "/module");
    if (!m) return finish(c, input);
    gear::Params gp;
    gp.m = *m;
    if (d.contains("helix")) {
        const auto hv = c.field(d["helix"].get<std::string>(), expr::ANGLE, "/helix");
        if (!hv) return finish(c, input);
        gp.beta = *hv;
    }
    gp.left = d.value("hand", std::string("right")) == "left";
    {
        const std::string rk = d.value("rack", std::string("A"));
        static const std::map<std::string, gear::RackType> racks = {
            {"A", gear::RackType::A},   {"B", gear::RackType::B},   {"C", gear::RackType::C},   {"D", gear::RackType::D},
            {"1", gear::RackType::T1}, {"2", gear::RackType::T2}, {"3", gear::RackType::T3}, {"4", gear::RackType::T4}};
        const auto rt = racks.find(rk);
        gp.rack = gear::basicRack(rt == racks.end() ? gear::RackType::A : rt->second);
    }
    if (!(gp.m > 0)) {
        c.badValue("module", gp.m, "/module");
        return finish(c, input);
    }
    if (!std::isfinite(gp.beta) || gp.beta < 0 || gp.beta >= gear::GEAR_MAX_HELIX) {
        c.badValue("helix", gp.beta, "/helix");
        return finish(c, input);
    }
    const double pt = PI * gp.m / std::cos(gp.beta);
    int teeth = 0;
    if (d.contains("teeth")) {
        const auto zv = c.field(d["teeth"].get<std::string>(), expr::DIMLESS, "/teeth");
        if (!zv) return finish(c, input);
        if (std::abs(*zv - std::round(*zv)) > GEAR_TEETH_INT_TOL || *zv < 1 || *zv > gear::GEAR_MAX_TEETH) {
            c.badValue("teeth", *zv, "/teeth");
            return finish(c, input);
        }
        teeth = int(std::lround(*zv));
    } else {
        const auto lv = c.field(d["length"].get<std::string>(), expr::LENGTH, "/length");
        if (!lv) return finish(c, input);
        teeth = int(std::floor(*lv / pt + GEAR_TEETH_INT_TOL));
        if (teeth < 1 || teeth > gear::GEAR_MAX_TEETH) {
            c.badValue("length", *lv, "/length");
            return finish(c, input);
        }
    }
    auto sec = gear::rackSection(gp, teeth);
    if (!sec) {
        c.error(sec.error(), "/teeth");
        return finish(c, input);
    }
    const BBox3 bb = kernel::measure(k_).bbox(sh);
    double lo = 1e300, hi = -1e300;
    for (int i = 0; i < 8; ++i) {
        const double t = (bb.corner(static_cast<BBox3::CornerType>(i)) - e0).dot(w);
        lo = std::min(lo, t), hi = std::max(hi, t);
    }
    double w0 = std::max(lo, 0.0), w1 = hi;
    if (d.contains("width")) {
        const auto v = c.field(d["width"].get<std::string>(), expr::LENGTH, "/width");
        if (!v) return finish(c, input);
        if (*v <= 0 || *v > hi - w0 + GEAR_WIDTH_TOL) {
            c.badValue("width", *v, "/width");
            return finish(c, input);
        }
        w1 = w0 + std::min(*v, hi - w0);
    }
    const double s0 = w0 <= lo + GEAR_WIDTH_TOL ? w0 - gp.m : w0, s1 = w1 >= hi - GEAR_WIDTH_TOL ? w1 + gp.m : w1;
    const Point3 pitch0 = e0 - gp.rack.ha * gp.m * n;
    const double sigma = gp.left ? -1.0 : 1.0, tb = std::tan(gp.beta);
    Plane pl;
    pl.x = X, pl.y = n, pl.normal = X.cross(n);
    const bool fromFar = pl.normal.dot(w) < 0;
    const double sa = fromFar ? s1 : s0, sb = fromFar ? s0 : s1;
    pl.origin = pitch0 + sa * w + sigma * sa * tb * X;
    Result<kernel::OpResult> r = Error("REGEN_INTERNAL");
    if (gp.beta > 0) {
        Plane p2 = pl;
        p2.origin = pitch0 + sb * w + sigma * sb * tb * X;
        r = kernel::build(k_).loft({toProfile(*sec, pl), toProfile(*sec, p2)}, c.cancel);
    } else {
        kernel::Extent ext;
        ext.kind = kernel::Extent::Kind::Blind;
        ext.depth = s1 - s0;
        r = kernel::build(k_).extrude(toProfile(*sec, pl), ext, false);
    }
    if (!r) {
        c.kernelError(r.error());
        return fail(c, input, cancelledOut);
    }
    ToolBuild tb2 = generatedTool(c, *r);
    auto record = [&] {
        GearEntry g;
        g.feature = f.id();
        g.form = "rack";
        g.module = gp.m, g.teeth = teeth, g.formed = teeth;
        g.rack = gp.rack.designation;
        g.alpha = gp.rack.alpha, g.alphaN = gp.rack.alphaN > 0 ? gp.rack.alphaN : gp.rack.alpha;
        g.accuracy = d.value("accuracy", std::string());
        g.origin = pitch0 + w0 * w + sigma * w0 * tb * X, g.dir = X, g.ref = n, g.width = w1 - w0;
        g.length = teeth * pt;
        g.beta = gp.beta, g.left = gp.left;
        st->gears.push_back(std::move(g));
    };
    return commitTool(c, input, st, "cut", tb2, cancelledOut, {{}, record});
}

}

namespace construe::regen {

Result<GearPair> gearPair(const GearEntry& a, const GearEntry& b) {
    auto bad = [](const std::string& detail) { return Error("GEAR_PAIR").with("detail", detail); };
    if (!a.form.empty() || !b.form.empty()) return bad("rack");
    if (a.internal && b.internal) return bad("internal");
    if (std::abs(a.module - b.module) > 1e-9 * std::max(a.module, b.module)) return bad("module");
    if (std::abs(a.beta - b.beta) > 1e-9) return bad("helix");
    if (a.beta > 0 && (a.left == b.left) != (a.internal || b.internal)) return bad("hand");
    GearPair out;
    out.a = std::abs((a.internal ? -a.d : a.d) + (b.internal ? -b.d : b.d)) / 2;
    gear::Params p(a.module, a.teeth, a.shift, a.internal);
    for (gear::RackType t : {gear::RackType::A, gear::RackType::B, gear::RackType::C, gear::RackType::D, gear::RackType::T1,
                             gear::RackType::T2, gear::RackType::T3, gear::RackType::T4})
        if (a.rack == gear::basicRack(t).designation) p.rack = gear::basicRack(t);
    p.beta = a.beta;
    p.mate = gear::Mate{b.teeth, b.shift, b.internal};
    auto g = gear::geometry(p);
    if (!g) return bad(g.error().code);
    out.aw = g->aw;
    return out;
}

}

namespace construe::regen {

using namespace detail;

namespace {

gear::Loop scaled(const gear::Loop& l, double k) {
    gear::Loop out = l;
    for (auto& sg : out) {
        sg.a *= k, sg.b *= k, sg.center *= k, sg.radius *= k;
        for (auto& p : sg.curve.poles) p *= k;
    }
    return out;
}

kernel::Profile circleProfile(const Plane& pl, double r) {
    kernel::Profile p;
    p.plane = pl;
    p.outer = toKernel(gear::Loop{circleSeg("c1", r)}, pl);
    return p;
}

Plane axisPlane(const Point3& o, const Vec3& dir, const Vec3& u) { return Plane{o, u, dir.cross(u), dir}; }

}

EvalPtr RegenEngine::evalGearBevel(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const doc::Feature& f = c.f;
    const Json& d = f.pattern()->def();
    const auto fr = resolveOne(c, *input, d["face"].get<std::string>(), naming::EntityKind::Face, "/face");
    if (!fr) return finish(c, input);
    const auto& fe = input->names.faces.at(fr->index);
    const kernel::Shape& sh = input->bodies.at(fe.body).shape;
    const kernel::SurfaceInfo si = kernel::geometry(k_).faceSurface(sh, fe.face);
    if (si.kind != kernel::SurfaceInfo::Kind::Cone) {
        c.error(refGeometry("face", "face not conical"), "/face");
        return finish(c, input);
    }
    const auto m = c.field(d["module"].get<std::string>(), expr::LENGTH, "/module");
    if (!m) return finish(c, input);
    const auto zv = c.field(d["teeth"].get<std::string>(), expr::DIMLESS, "/teeth");
    if (!zv) return finish(c, input);
    if (!d.contains("mate")) {
        c.error(Error("REGEN_BAD_VALUE").with("name", std::string("mate")).with("detail", std::string("required")), "/mate");
        return finish(c, input);
    }
    const auto z2 = c.field(d["mate"]["teeth"].get<std::string>(), expr::DIMLESS, "/mate/teeth");
    if (!z2) return finish(c, input);
    gear::BevelParams bp;
    bp.me = *m, bp.z1 = int(std::lround(*zv)), bp.z2 = int(std::lround(*z2));
    for (const auto& [key, out] : {std::pair<const char*, double*>{"shaftAngle", &bp.sigma}, {"shift", &bp.xe}, {"width", &bp.b}}) {
        if (!d.contains(key)) continue;
        const auto v = c.field(d[key].get<std::string>(), std::string(key) == "shaftAngle" ? expr::Expected(expr::ANGLE)
                                                           : std::string(key) == "width" ? expr::Expected(expr::LENGTH)
                                                                                           : expr::Expected(expr::DIMLESS),
                               "/" + std::string(key));
        if (!v) return finish(c, input);
        *out = *v;
    }
    const auto g = gear::bevelGeometry(bp);
    if (!g) {
        const std::string name = g.error().stringParam("name") ? *g.error().stringParam("name") : std::string("module");
        c.badValue(name, 0, "/" + (name == "mate" ? std::string("mate/teeth") : name));
        return finish(c, input);
    }
    Vec3 dir = si.dir.normalized();
    if ((kernel::measure(k_).faceCentroid(sh, fe.face) - si.point).dot(dir) < 0) dir = -dir;
    const Vec3 u = dir.unitOrthogonal();
    const double k = (g->Re - g->b) / g->Re;
    const Plane po = axisPlane(si.point + g->Re * std::cos(g->delta) * dir, dir, u);
    const Plane pi = axisPlane(si.point + (g->Re - g->b) * std::cos(g->delta) * dir, dir, u);
    gear::Params gp{*m, bp.z1, bp.xe, false};
    gp.rack = gear::basicRack(gear::RackType::A);
    double phase = 0;
    if (d.contains("phase")) {
        const auto v = c.field(d["phase"].get<std::string>(), expr::ANGLE, "/phase");
        if (!v) return finish(c, input);
        phase = *v;
    }
    auto ol = gear::outline(gp, phase);
    if (!ol) {
        c.error(ol.error(), "/teeth");
        return finish(c, input);
    }
    kernel::Profile so, sn;
    so.plane = po, so.outer = toKernel(*ol, po);
    sn.plane = pi, sn.outer = toKernel(scaled(*ol, k), pi);
    auto teeth = kernel::build(k_).loft({sn, so}, c.cancel);
    const double ra = g->dae / 2 + *m;
    auto ring = teeth ? kernel::build(k_).loft({circleProfile(pi, ra * k), circleProfile(po, ra)}, c.cancel) : Result<kernel::OpResult>(teeth.error());
    if (!teeth || !ring) {
        c.kernelError(!teeth ? teeth.error() : ring.error());
        return fail(c, input, cancelledOut);
    }
    const ToolBuild ringTool = generatedTool(c, *ring), teethTool = generatedTool(c, *teeth);
    auto tool = kernel::booleans(k_).boolean(kernel::BoolKind::Subtract, ringTool.shape, teethTool.shape, c.cancel);
    if (!tool) {
        c.kernelError(tool.error());
        return fail(c, input, cancelledOut);
    }
    c.kernelWarnings(tool->warnings);
    ToolBuild tb;
    std::vector<Error> nw;
    tb.bases = naming::assignBases(naming::OpKind::Boolean, f.id(), *tool, {inputOf(ringTool.bases), inputOf(teethTool.bases)}, &nw);
    for (auto& w : nw) c.warning(w);
    tb.shape = tool->shape;
    tb.ok = true;
    auto record = [&] {
        GearEntry e;
        e.feature = f.id();
        e.form = "bevel";
        e.module = *m, e.shift = bp.xe, e.teeth = bp.z1, e.formed = bp.z1, e.mateTeeth = bp.z2;
        e.rack = "ГОСТ 13754-81";
        e.alpha = e.alphaN = gp.rack.alpha;
        e.shaftAngle = bp.sigma, e.coneAngle = g->delta, e.coneDistance = g->Re;
        e.origin = si.point, e.dir = dir, e.ref = u, e.width = g->b, e.start = phase;
        e.d = g->de, e.da = g->dae, e.df = g->dfe;
        e.accuracy = d.value("accuracy", std::string());
        st->gears.push_back(std::move(e));
    };
    return commitTool(c, input, st, "cut", tb, cancelledOut, {{}, record});
}

EvalPtr RegenEngine::evalGearWorm(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const doc::Feature& f = c.f;
    const Json& d = f.pattern()->def();
    const auto cf = cylinderFaceRef(c, *input, d["face"].get<std::string>(), "/face");
    if (!cf) return finish(c, input);
    if (cf->internal) {
        c.error(refGeometry("face", "face not convex"), "/face");
        return finish(c, input);
    }
    const kernel::Shape& sh = *cf->shape;
    const auto m = c.field(d["module"].get<std::string>(), expr::LENGTH, "/module");
    if (!m) return finish(c, input);
    const auto q = c.field(d["diameterFactor"].get<std::string>(), expr::DIMLESS, "/diameterFactor");
    if (!q) return finish(c, input);
    const auto z1 = c.field(d["starts"].get<std::string>(), expr::DIMLESS, "/starts");
    if (!z1) return finish(c, input);
    gear::WormParams wp;
    wp.m = *m, wp.q = *q, wp.z1 = int(std::lround(*z1));
    const auto g = gear::wormGeometry(wp);
    if (!g) {
        const std::string name = g.error().stringParam("name") ? *g.error().stringParam("name") : std::string("module");
        c.badValue(name, 0, "/" + name);
        return finish(c, input);
    }
    const Vec3 a = cf->axis;
    const auto range = kernel::axialRange(k_, sh, cf->face->face, cf->surface.point, a);
    const double s0 = range ? range->first : 0, s1 = range ? range->second : 0;
    const Point3 o = cf->surface.point;
    const Vec3 u = a.unitOrthogonal();
    const double alpha = gear::basicRack(gear::RackType::A).alpha;
    const bool zi = d.value("wormType", std::string("ZA")) == "ZI";
    const double ax = zi ? std::atan(std::tan(alpha) / std::cos(g->gamma)) : alpha;
    const double r1 = g->d1 / 2, rf = g->df1 / 2, rt = g->da1 / 2 + GEAR_TIP_SHIFT * *m;
    auto halfWidth = [&](double r) { return g->px / 4 + (r - r1) * std::tan(ax); };
    ToolBuild tb;
    for (int k = 0; k < wp.z1; ++k) {
        const double s = s0 - 2 * g->pz + k * g->px;
        const Plane pl{o + s * a, a, u, a.cross(u)};
        gear::Seg e1, e2, e3, e4;
        auto P = [&](double ss, double r) { return Point2(ss, r); };
        e1.id = "w1", e1.a = P(-halfWidth(rf), rf), e1.b = P(halfWidth(rf), rf);
        e2.id = "w2", e2.a = e1.b, e2.b = P(halfWidth(rt), rt);
        e3.id = "w3", e3.a = e2.b, e3.b = P(-halfWidth(rt), rt);
        e4.id = "w4", e4.a = e3.b, e4.b = e1.a;
        kernel::Profile pr;
        pr.plane = pl;
        pr.outer = toKernel(gear::Loop{e1, e2, e3, e4}, pl);
        kernel::Axis axis;
        axis.origin = o, axis.direction = a;
        const double turns = (s1 - s0 + 4 * g->pz) / g->pz;
        auto h = kernel::build(k_).helicalSweep(pr, axis, g->pz, turns, c.cancel);
        if (!h) {
            c.kernelError(h.error());
            return fail(c, input, cancelledOut);
        }
        if (!uniteInto(c, tb, generatedTool(c, *h))) return fail(c, input, cancelledOut);
    }
    auto record = [&] {
        GearEntry e;
        e.feature = f.id();
        e.form = "worm";
        e.module = *m, e.teeth = wp.z1, e.formed = wp.z1, e.starts = wp.z1;
        e.diameterFactor = wp.q, e.lead = g->gamma, e.wormType = zi ? "ZI" : "ZA";
        e.rack = "ГОСТ 19036-94";
        e.alpha = e.alphaN = alpha;
        e.origin = o + s0 * a, e.dir = a, e.ref = u, e.width = s1 - s0;
        e.d = g->d1, e.da = g->da1, e.df = g->df1;
        e.accuracy = d.value("accuracy", std::string());
        st->gears.push_back(std::move(e));
    };
    return commitTool(c, input, st, "cut", tb, cancelledOut, {{}, record});
}

EvalPtr RegenEngine::evalGearWormWheel(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const auto m = c.field(d["module"].get<std::string>(), expr::LENGTH, "/module");
    if (!m) return finish(c, input);
    const auto q = c.field(d["diameterFactor"].get<std::string>(), expr::DIMLESS, "/diameterFactor");
    if (!q) return finish(c, input);
    const auto z1 = c.field(d["starts"].get<std::string>(), expr::DIMLESS, "/starts");
    if (!z1) return finish(c, input);
    const auto z2 = c.field(d["teeth"].get<std::string>(), expr::DIMLESS, "/teeth");
    if (!z2) return finish(c, input);
    gear::WormParams wp;
    wp.m = *m, wp.q = *q, wp.z1 = int(std::lround(*z1)), wp.z2 = int(std::lround(*z2));
    if (d.contains("shift")) {
        const auto x = c.field(d["shift"].get<std::string>(), expr::DIMLESS, "/shift");
        if (!x) return finish(c, input);
        wp.x = *x;
    }
    const auto g = gear::wormGeometry(wp);
    if (!g) {
        const std::string name = g.error().stringParam("name") ? *g.error().stringParam("name") : std::string("module");
        c.badValue(name, 0, "/" + name);
        return finish(c, input);
    }
    Json spur = d;
    for (const char* k : {"form", "starts", "diameterFactor", "wormType"}) spur.erase(k);
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g mm", *m * std::cos(g->gamma));
    spur["module"] = buf;
    std::snprintf(buf, sizeof buf, "%.17g rad", g->gamma);
    spur["helix"] = buf;
    spur["hand"] = "right";
    const size_t before = st->gears.size();
    EvalPtr r = evalGearSpur(c, input, st, cancelledOut, spur);
    if (st->gears.size() > before) {
        GearEntry& e = st->gears.back();
        e.form = "wormWheel";
        e.module = *m;
        e.starts = wp.z1, e.diameterFactor = wp.q, e.lead = g->gamma, e.workingDistance = g->aw;
        e.wormType = d.value("wormType", std::string("ZA"));
    }
    return r;
}

}
