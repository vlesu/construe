// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel_occt/occt_develop.h"

#include "base_geom/constants.h"
#include "base_geom/spline.h"
#include "kernel_occt/occt_convert.h"
#include "kernel_occt/occt_ops.h"
#include "kernel/tolerances.h"

#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepLib.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepTools.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <ElSLib.hxx>
#include <GeomLProp_SLProps.hxx>
#include <Geom2dAPI_Interpolate.hxx>
#include <Geom2dAPI_ProjectPointOnCurve.hxx>
#include <Geom2dAdaptor_Curve.hxx>
#include <Geom2dConvert.hxx>
#include <Geom2dConvert_CompCurveToBSplineCurve.hxx>
#include <Geom2d_BSplineCurve.hxx>
#include <Geom2d_Circle.hxx>
#include <Geom2d_Line.hxx>
#include <Geom2d_TrimmedCurve.hxx>
#include <Geom_Circle.hxx>
#include <Geom_ConicalSurface.hxx>
#include <Geom_Line.hxx>
#include <Geom_OffsetSurface.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <Geom_Plane.hxx>
#include <ShapeFix_Face.hxx>
#include <TColStd_HArray1OfReal.hxx>
#include <TColgp_HArray1OfPnt2d.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_DataMapOfShapeShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax3.hxx>
#include <gp_Cone.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Pln.hxx>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

namespace construe::kernel::occt {

namespace {

constexpr int FIT_START = 16;
constexpr int FIT_MAX = 4096;
constexpr int RANGE_SAMPLES = 64;

gp_Ax3 frameOf(const DevelopMap& m, double shift) {
    return gp_Ax3(toPnt(m.origin + shift * m.axis), toDir(m.axis), toDir(m.xRef));
}

Handle(Geom_Surface) innerSurface(const DevelopMap& m, double inner) {
    switch (m.kind) {
        case DevelopMap::Kind::Plane: return new Geom_Plane(frameOf(m, inner));
        case DevelopMap::Kind::Cylinder: return new Geom_CylindricalSurface(frameOf(m, 0), m.radius + inner);
        case DevelopMap::Kind::Cone: {
            const double a = m.halfAngle;
            return new Geom_ConicalSurface(frameOf(m, -inner * std::sin(a)), a, m.radius + inner * std::cos(a));
        }
    }
    return nullptr;
}

struct ConeParams {
    double rho0 = 0, s = 1;
    Vec2 ref = Vec2(0, 1);
    double uRef = 0;
    gp_Pnt2d operator()(const Vec2& p) const {
        const Vec2 q(p.x(), p.y() + rho0);
        const double phi = std::atan2(ref.x() * q.y() - ref.y() * q.x(), ref.dot(q));
        return gp_Pnt2d(uRef - phi / s, q.norm() - rho0);
    }
};

Handle(Geom2d_BSplineCurve) frameCurve(const TopoDS_Edge& e, const TopoDS_Face& f, const Plane& frame) {
    double t0 = 0, t1 = 0;
    Handle(Geom2d_Curve) pc = BRep_Tool::CurveOnSurface(e, f, t0, t1);
    if (pc.IsNull()) return nullptr;
    Handle(Geom2d_BSplineCurve) bs = Geom2dConvert::CurveToBSplineCurve(new Geom2d_TrimmedCurve(pc, t0, t1));
    TopLoc_Location loc;
    Handle(Geom_Surface) s = BRep_Tool::Surface(f, loc);
    Handle(Geom_Plane) pl = Handle(Geom_Plane)::DownCast(s);
    if (pl.IsNull()) return nullptr;
    const gp_Ax3 ax = pl->Position().Transformed(loc.Transformation());
    const Vec3 o = fromPnt(ax.Location()), X = fromDir(ax.XDirection()), Y = fromDir(ax.YDirection());
    for (int i = 1; i <= bs->NbPoles(); ++i) {
        const gp_Pnt2d p = bs->Pole(i);
        const Point2 q = frame.toLocal(o + p.X() * X + p.Y() * Y);
        bs->SetPole(i, gp_Pnt2d(q.x(), q.y()));
    }
    return bs;
}

Result<Handle(Geom2d_Curve)> imageCurve(const Handle(Geom2d_BSplineCurve)& c, const DevelopMap& m, const ConeParams& cp,
                                        const Handle(Geom_Surface)& S) {
    if (m.kind != DevelopMap::Kind::Cone) {
        Handle(Geom2d_BSplineCurve) out = Handle(Geom2d_BSplineCurve)::DownCast(c->Copy());
        const double k = m.kind == DevelopMap::Kind::Cylinder ? 1 / m.radius : 1.0;
        for (int i = 1; i <= out->NbPoles(); ++i) {
            const gp_Pnt2d p = out->Pole(i);
            out->SetPole(i, gp_Pnt2d(p.X() * k, p.Y()));
        }
        if (out->Degree() == 1 && out->NbPoles() == 2) {
            const double t0 = out->FirstParameter(), t1 = out->LastParameter();
            const gp_Vec2d d((out->Pole(2).XY() - out->Pole(1).XY()) / (t1 - t0));
            if (d.Magnitude() > 0) {
                const double sp = d.Magnitude();
                Handle(Geom2d_Line) ln = new Geom2d_Line(gp_Pnt2d(out->Pole(1).XY() - d.XY() * t0), gp_Dir2d(d));
                return Handle(Geom2d_Curve)(new Geom2d_TrimmedCurve(ln, t0 * sp, t1 * sp));
            }
        }
        return Handle(Geom2d_Curve)(out);
    }
    const double t0 = c->FirstParameter(), t1 = c->LastParameter();
    auto dev = [&](double t) {
        const gp_Pnt2d p = c->Value(t);
        return Vec2(p.X(), p.Y());
    };
    auto onSurface = [&](const gp_Pnt2d& uv) { return fromPnt(S->Value(uv.X(), uv.Y())); };
    const Vec2 apex(0, -cp.rho0);
    bool ray = true, ring = true;
    const Vec2 d0 = (dev(t0) - apex).normalized();
    const double r0 = (dev(t0) - apex).norm();
    for (int i = 1; i <= RANGE_SAMPLES; ++i) {
        const Vec2 q = dev(t0 + (t1 - t0) * i / RANGE_SAMPLES) - apex;
        if (std::abs(d0.x() * q.y() - d0.y() * q.x()) > 1e-12 * std::max(1.0, q.norm()) || d0.dot(q) <= 0) ray = false;
        if (std::abs(q.norm() - r0) > 1e-12 * std::max(1.0, r0)) ring = false;
    }
    const gp_Pnt2d A = cp(dev(t0)), B = cp(dev(t1));
    if (ray || ring) {
        const gp_Vec2d d((B.XY() - A.XY()) / (t1 - t0));
        if (d.Magnitude() > 0) {
            Handle(Geom2d_Line) ln = new Geom2d_Line(gp_Pnt2d(A.XY() - d.XY() * t0), gp_Dir2d(d));
            const double sp = d.Magnitude();
            bool linear = true;
            for (int i = 1; i < RANGE_SAMPLES && linear; ++i) {
                const double t = t0 + (t1 - t0) * i / RANGE_SAMPLES;
                linear = (onSurface(ln->Value(t * sp)) - onSurface(cp(dev(t)))).norm() <= KERNEL_DEVELOP_FIT_TOL;
            }
            if (linear) {
                return Handle(Geom2d_Curve)(new Geom2d_TrimmedCurve(ln, t0 * sp, t1 * sp));
            }
        }
    }
    std::vector<double> knots;
    for (int k = 1; k <= c->NbKnots(); ++k)
        if (c->Knot(k) > t0 && c->Knot(k) < t1) knots.push_back(c->Knot(k));
    knots.insert(knots.begin(), t0);
    knots.push_back(t1);
    const int spans = int(knots.size()) - 1;
    for (int n = FIT_START; n <= FIT_MAX; n *= 2) {
        const int per = std::max(4, n / spans);
        Geom2dConvert_CompCurveToBSplineCurve joined;
        double worst = 0;
        bool done = true;
        for (int sp = 0; sp < spans && done; ++sp) {
            const double a = knots[size_t(sp)], b = knots[size_t(sp) + 1];
            Handle(NCollection_HArray1<gp_Pnt2d>) pts = new NCollection_HArray1<gp_Pnt2d>(1, per + 1);
            Handle(NCollection_HArray1<double>) prm = new NCollection_HArray1<double>(1, per + 1);
            for (int i = 0; i <= per; ++i) {
                const double t = a + (b - a) * i / per;
                pts->SetValue(i + 1, cp(dev(t)));
                prm->SetValue(i + 1, t);
            }
            Geom2dAPI_Interpolate ip(pts, prm, false, 1e-12);
            ip.Perform();
            if (!ip.IsDone()) {
                done = false;
                break;
            }
            Handle(Geom2d_BSplineCurve) fit = ip.Curve();
            for (int i = 0; i < per; ++i)
                for (double f : {0.25, 0.5, 0.75}) {
                    const double t = a + (b - a) * (i + f) / per;
                    worst = std::max(worst, (onSurface(fit->Value(t)) - onSurface(cp(dev(t)))).norm());
                }
            if (!joined.Add(fit, 1e-9, false)) done = false;
        }
        if (done && worst <= KERNEL_DEVELOP_FIT_TOL) return Handle(Geom2d_Curve)(joined.BSplineCurve());
    }
    return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid")).with("detail", std::string("fit"));
}

Handle(Geom_Curve) isoCurve(const Handle(Geom2d_Curve)& c, const Handle(Geom_Surface)& S, const DevelopMap& m) {
    Handle(Geom2d_TrimmedCurve) tc = Handle(Geom2d_TrimmedCurve)::DownCast(c);
    if (tc.IsNull()) return nullptr;
    Handle(Geom2d_Line) ln = Handle(Geom2d_Line)::DownCast(tc->BasisCurve());
    if (ln.IsNull()) return nullptr;
    const gp_Pnt2d o = ln->Location();
    const gp_Dir2d d = ln->Direction();
    gp_Pnt P;
    gp_Vec du, dv;
    S->D1(o.X(), o.Y(), P, du, dv);
    if (m.kind == DevelopMap::Kind::Plane) return new Geom_Line(P, gp_Dir(du.Normalized() * d.X() + dv.Normalized() * d.Y()));
    constexpr double ISO_TOL = 1e-14;
    if (std::abs(d.X()) <= ISO_TOL) return new Geom_Line(P, gp_Dir(dv * d.Y()));
    if (std::abs(d.Y()) > ISO_TOL) return nullptr;
    Handle(Geom_Curve) iso = S->VIso(o.Y());
    Handle(Geom_Circle) circ = Handle(Geom_Circle)::DownCast(iso);
    if (circ.IsNull()) return nullptr;
    gp_Ax2 ax = circ->Position();
    ax.Rotate(ax.Axis(), o.X());
    if (d.X() < 0) ax = gp_Ax2(ax.Location(), -ax.Direction(), ax.XDirection());
    return new Geom_Circle(ax, circ->Radius());
}

}

Result<MappedFace> mapFace(const TopoDS_Face& f, const Plane& frame, const DevelopMap& m, double inner) {
    auto domain = [](const char* detail) {
        return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("region")).with("detail", std::string(detail));
    };
    {
        std::vector<std::pair<TopoDS_Edge, Handle(Geom2d_BSplineCurve)>> curves;
        Vec2 sum = Vec2::Zero();
        int count = 0;
        for (TopExp_Explorer ex(f, TopAbs_EDGE); ex.More(); ex.Next()) {
            const TopoDS_Edge e = TopoDS::Edge(ex.Current());
            bool seen = false;
            for (const auto& c : curves) seen = seen || c.first.IsSame(e);
            if (seen) continue;
            Handle(Geom2d_BSplineCurve) c = frameCurve(e, f, frame);
            if (c.IsNull()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid"));
            for (int i = 0; i < RANGE_SAMPLES; ++i) {
                const gp_Pnt2d p = c->Value(c->FirstParameter() + (c->LastParameter() - c->FirstParameter()) * i / RANGE_SAMPLES);
                sum += Vec2(p.X(), p.Y());
                ++count;
            }
            curves.push_back({e, c});
        }
        if (count == 0) return MappedFace{};
        ConeParams cp;
        if (m.kind == DevelopMap::Kind::Cone) {
            cp.s = std::sin(m.halfAngle);
            cp.rho0 = m.radius / cp.s;
            const Vec2 c = sum / count + Vec2(0, cp.rho0);
            if (c.norm() < KERNEL_MIN_DIMENSION) return domain("apex");
            cp.ref = c.normalized();
            cp.uRef = std::atan2(cp.ref.x(), cp.ref.y()) / cp.s;
        }
        double uMin = HUGE_VAL, uMax = -HUGE_VAL, rhoMin = HUGE_VAL;
        for (const auto& [e, c] : curves)
            for (int i = 0; i <= RANGE_SAMPLES; ++i) {
                const gp_Pnt2d p = c->Value(c->FirstParameter() + (c->LastParameter() - c->FirstParameter()) * i / RANGE_SAMPLES);
                double u = p.X();
                if (m.kind == DevelopMap::Kind::Cylinder) u /= m.radius;
                if (m.kind == DevelopMap::Kind::Cone) {
                    const Vec2 q(p.X(), p.Y() + cp.rho0);
                    if (q.norm() < KERNEL_MIN_DIMENSION) return domain("apex");
                    u = cp(Vec2(p.X(), p.Y())).X();
                    rhoMin = std::min(rhoMin, q.norm());
                }
                uMin = std::min(uMin, u), uMax = std::max(uMax, u);
            }
        if (m.kind != DevelopMap::Kind::Plane && uMax - uMin >= 2 * PI - KERNEL_MIN_ANGLE) return domain("angle");
        if (m.kind == DevelopMap::Kind::Cone) {
            const gp_Pnt apex3 = toPnt(frame.toWorld(Point2(0, -cp.rho0)));
            TopLoc_Location loc;
            Handle(Geom_Plane) pl = Handle(Geom_Plane)::DownCast(BRep_Tool::Surface(f, loc));
            double ua = 0, va = 0;
            ElSLib::Parameters(pl->Pln().Transformed(loc.Transformation()), apex3, ua, va);
            BRepClass_FaceClassifier fc(f, gp_Pnt2d(ua, va), KERNEL_MIN_DIMENSION);
            if (fc.State() != TopAbs_OUT) return domain("apex");
        }
        if (m.kind == DevelopMap::Kind::Cone && rhoMin * std::sin(m.halfAngle) + inner * std::cos(m.halfAngle) < KERNEL_MIN_DIMENSION)
            return domain("apex");
        const Handle(Geom_Surface) S = innerSurface(m, inner);
        NCollection_DataMap<TopoDS_Shape, TopoDS_Shape, TopTools_ShapeMapHasher> vmap;
        auto vertexAt = [&](const TopoDS_Vertex& v, const gp_Pnt2d& uv) {
            if (vmap.IsBound(v)) return TopoDS::Vertex(vmap.Find(v));
            TopoDS_Vertex nv = BRepBuilderAPI_MakeVertex(S->Value(uv.X(), uv.Y())).Vertex();
            vmap.Bind(v, nv);
            return nv;
        };
        BRep_Builder bb;
        TopoDS_Face nf;
        bb.MakeFace(nf, S, KERNEL_DEVELOP_FIT_TOL);
        DevelopedPiece piece;
        NCollection_DataMap<TopoDS_Shape, TopoDS_Shape, TopTools_ShapeMapHasher> emap;
        for (TopExp_Explorer we(f, TopAbs_WIRE); we.More(); we.Next()) {
            TopoDS_Wire w;
            bb.MakeWire(w);
            for (BRepTools_WireExplorer ex(TopoDS::Wire(we.Current()), f); ex.More(); ex.Next()) {
                const TopoDS_Edge e = ex.Current();
                TopoDS_Edge ne;
                if (emap.IsBound(e)) {
                    ne = TopoDS::Edge(emap.Find(e));
                } else {
                    Handle(Geom2d_BSplineCurve) c;
                    for (const auto& [ce, cc] : curves)
                        if (ce.IsSame(e)) c = cc;
                    auto img = imageCurve(c, m, cp, S);
                    if (!img) return img.error();
                    TopoDS_Vertex v0, v1;
                    TopExp::Vertices(TopoDS::Edge(e.Oriented(TopAbs_FORWARD)), v0, v1);
                    const double p0 = (*img)->FirstParameter(), p1 = (*img)->LastParameter();
                    const TopoDS_Vertex n0 = vertexAt(v0, (*img)->Value(p0));
                    const TopoDS_Vertex n1 = v0.IsSame(v1) ? n0 : vertexAt(v1, (*img)->Value(p1));
                    if (Handle(Geom_Curve) c3 = isoCurve(*img, S, m); !c3.IsNull()) {
                        BRepBuilderAPI_MakeEdge me(c3, n0, n1, p0, p1);
                        if (!me.IsDone()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid"));
                        ne = me.Edge();
                        bb.UpdateEdge(ne, *img, S, TopLoc_Location(), KERNEL_DEVELOP_FIT_TOL);
                    } else {
                        BRepBuilderAPI_MakeEdge me(*img, S, n0, n1, p0, p1);
                        if (!me.IsDone()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid"));
                        ne = me.Edge();
                    }
                    emap.Bind(e, ne);
                    piece.edges.push_back({ne, e});
                }
                bb.Add(w, e.Orientation() == TopAbs_REVERSED ? TopoDS::Edge(ne.Reversed()) : ne);
            }
            bb.Add(nf, w);
        }
        BRepLib::BuildCurves3d(nf, KERNEL_DEVELOP_FIT_TOL, GeomAbs_C1, 14, 0);
        ShapeFix_Face sf(nf);
        sf.FixOrientationMode() = 1;
        sf.Perform();
        TopoDS_Face fixed = sf.Face();
        if (!BRepCheck_Analyzer(fixed).IsValid()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid"));
        std::vector<std::pair<TopoDS_Shape, TopoDS_Shape>> edges;
        for (TopExp_Explorer ex(fixed, TopAbs_EDGE); ex.More(); ex.Next()) {
            bool seen = false;
            for (const auto& x : edges) seen = seen || x.first.IsSame(ex.Current());
            if (seen) continue;
            for (const auto& [ne, e] : piece.edges)
                if (ne.IsSame(ex.Current())) edges.push_back({ex.Current(), e});
        }
        piece.edges = std::move(edges);
        MappedFace mf;
        mf.face = fixed;
        mf.edges = std::move(piece.edges);
        mf.surface = S;
        if (m.kind == DevelopMap::Kind::Cone) mf.coneRho0 = cp.rho0, mf.coneRef = cp.ref, mf.coneURef = cp.uRef;
        mf.uCentre = m.kind == DevelopMap::Kind::Cone ? cp.uRef : m.kind == DevelopMap::Kind::Cylinder ? (sum / count).x() / m.radius : 0;
        return mf;
    }
}

Result<std::vector<DevelopedPiece>> developFaces(const std::vector<TopoDS_Face>& planar, const Plane& frame, const DevelopMap& m,
                                                 double inner, double thickness, const Cancel* cancel) {
    std::vector<DevelopedPiece> out;
    BRep_Builder bb;
    for (const TopoDS_Face& f : planar) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        auto mapped = mapFace(f, frame, m, inner);
        if (!mapped) return mapped.error();
        if (mapped->face.IsNull()) continue;
        const TopoDS_Face fixed = mapped->face;
        DevelopedPiece piece;
        piece.edges = std::move(mapped->edges);
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        BRepOffsetAPI_MakeThickSolid mk;
        mk.MakeThickSolidBySimple(fixed, thickness);
        if (!mk.IsDone()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid"));
        TopoDS_Shape solid;
        for (TopExp_Explorer ex(mk.Shape(), TopAbs_SOLID); ex.More(); ex.Next()) solid = ex.Current();
        if (solid.IsNull()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid"));
        TopoDS_Solid sol = TopoDS::Solid(solid);
        if (m.kind != DevelopMap::Kind::Plane)
            for (TopExp_Explorer fx(sol, TopAbs_FACE); fx.More(); fx.Next()) {
                const TopoDS_Face of = TopoDS::Face(fx.Current());
                TopLoc_Location loc;
                const Handle(Geom_Surface) fs = BRep_Tool::Surface(of, loc);
                if (of.IsSame(fixed) || !loc.IsIdentity() ||
                    (Handle(Geom_CylindricalSurface)::DownCast(fs).IsNull() && Handle(Geom_ConicalSurface)::DownCast(fs).IsNull()))
                    continue;
                for (TopExp_Explorer ex(of, TopAbs_EDGE); ex.More(); ex.Next()) {
                    const TopoDS_Edge oe = TopoDS::Edge(ex.Current());
                    double f0 = 0, f1 = 0;
                    Handle(Geom2d_Curve) pc = BRep_Tool::CurveOnSurface(oe, of, f0, f1);
                    if (pc.IsNull()) continue;
                    Handle(Geom2d_Curve) probe = Handle(Geom2d_TrimmedCurve)::DownCast(pc).IsNull()
                                                     ? Handle(Geom2d_Curve)(new Geom2d_TrimmedCurve(pc, f0, f1))
                                                     : pc;
                    if (Handle(Geom_Curve) c3 = isoCurve(probe, fs, m); !c3.IsNull())
                        bb.UpdateEdge(oe, c3, TopLoc_Location(), BRep_Tool::Tolerance(oe));
                }
            }
        BRepLib::OrientClosedSolid(sol);
        piece.solid = sol;
        piece.base = fixed;
        out.push_back(std::move(piece));
    }
    return out;
}

namespace {

Point2 developedOf(const DevelopMap& m, const MappedFace& f, double u, double v) {
    switch (m.kind) {
        case DevelopMap::Kind::Plane: return {u, v};
        case DevelopMap::Kind::Cylinder: return {m.radius * u, v};
        case DevelopMap::Kind::Cone: {
            const double phi = (f.coneURef - u) * std::sin(m.halfAngle), rho = v + f.coneRho0;
            const Vec2 q = rho * Vec2(std::cos(phi) * f.coneRef.x() - std::sin(phi) * f.coneRef.y(),
                                      std::sin(phi) * f.coneRef.x() + std::cos(phi) * f.coneRef.y());
            return {q.x(), q.y() - f.coneRho0};
        }
    }
    return {u, v};
}

constexpr int CLASSIFY_SAMPLES = 32;

double distToLine(const Point2& p, const Point2& a, const Point2& b) {
    const Vec2 d = (b - a).normalized();
    return std::abs(d.x() * (p - a).y() - d.y() * (p - a).x());
}

std::optional<std::pair<Point2, double>> circleThrough(const Point2& a, const Point2& b, const Point2& c) {
    const double d = 2 * ((b - a).x() * (c - a).y() - (b - a).y() * (c - a).x());
    if (std::abs(d) < 1e-14) return std::nullopt;
    const double A = (b - a).squaredNorm(), C = (c - a).squaredNorm();
    const Vec2 o((c - a).y() * A - (b - a).y() * C, (b - a).x() * C - (c - a).x() * A);
    const Point2 ctr = a + o / d;
    return std::make_pair(ctr, (a - ctr).norm());
}

Result<Curve2> classify(const std::function<Point2(double)>& dev, double t0, double t1, bool& flip) {
    std::vector<Point2> pts;
    for (int i = 0; i <= CLASSIFY_SAMPLES; ++i) pts.push_back(dev(t0 + (t1 - t0) * i / CLASSIFY_SAMPLES));
    const Point2 a = pts.front(), b = pts.back(), mid = pts[CLASSIFY_SAMPLES / 2];
    const double tol = KERNEL_DEVELOP_FIT_TOL;
    Curve2 c;
    flip = false;
    const bool closed = (b - a).norm() <= tol;
    if (!closed) {
        double dev0 = 0;
        for (const Point2& p : pts) dev0 = std::max(dev0, distToLine(p, a, b));
        if (dev0 <= tol) {
            c.kind = Curve2::Kind::Line;
            c.p1 = a, c.p2 = b;
            return c;
        }
    }
    const auto circ = closed ? circleThrough(a, pts[CLASSIFY_SAMPLES / 3], pts[2 * CLASSIFY_SAMPLES / 3]) : circleThrough(a, mid, b);
    if (circ) {
        double d = 0;
        for (const Point2& p : pts) d = std::max(d, std::abs((p - circ->first).norm() - circ->second));
        if (d <= tol) {
            c.center = circ->first, c.radius = circ->second;
            const Vec2 u = pts[1] - a, w = pts[2] - pts[1];
            const bool ccw = closed ? (u.x() * w.y() - u.y() * w.x()) > 0 : ((mid - a).x() * (b - mid).y() - (mid - a).y() * (b - mid).x()) > 0;
            if (closed) {
                c.kind = Curve2::Kind::Circle;
                flip = !ccw;
                return c;
            }
            c.kind = Curve2::Kind::Arc;
            c.start = ccw ? a : b, c.end = ccw ? b : a;
            flip = !ccw;
            return c;
        }
    }
    for (int n = FIT_START; n <= FIT_MAX; n *= 2) {
        Handle(NCollection_HArray1<gp_Pnt2d>) nodes = new NCollection_HArray1<gp_Pnt2d>(1, n + 1);
        for (int i = 0; i <= n; ++i) {
            const Point2 p = dev(t0 + (t1 - t0) * i / n);
            nodes->SetValue(i + 1, gp_Pnt2d(p.x(), p.y()));
        }
        Geom2dAPI_Interpolate in(nodes, false, 1e-12);
        in.Perform();
        if (!in.IsDone()) continue;
        Handle(Geom2d_BSplineCurve) bs = in.Curve();
        double worst = 0;
        for (int i = 0; i < n && worst <= tol; ++i) {
            const Point2 p = dev(t0 + (t1 - t0) * (i + 0.5) / n);
            Geom2dAPI_ProjectPointOnCurve pr(gp_Pnt2d(p.x(), p.y()), bs);
            worst = std::max(worst, pr.NbPoints() > 0 ? pr.LowerDistance() : HUGE_VAL);
        }
        if (worst > tol) continue;
        c.kind = Curve2::Kind::Spline;
        c.spline.degree = bs->Degree();
        for (int i = 1; i <= bs->NbPoles(); ++i) c.spline.poles.push_back(Point2(bs->Pole(i).X(), bs->Pole(i).Y()));
        for (int i = 1; i <= bs->NbKnots(); ++i) c.spline.knots.push_back(bs->Knot(i)), c.spline.mults.push_back(bs->Multiplicity(i));
        c.p1 = c.spline.poles.front(), c.p2 = c.spline.poles.back();
        return c;
    }
    return Error("KERNEL_OPERATION_FAILED").with("name", std::string("sectionCurvesOnFace")).with("detail", std::string("fit"));
}

std::vector<Point2> traversal(const DevelopedCurve& sc) {
    const Curve2& c = sc.curve;
    std::vector<Point2> p;
    switch (c.kind) {
        case Curve2::Kind::Line: p = {c.p1, c.p2}; break;
        case Curve2::Kind::Arc:
        case Curve2::Kind::Circle: {
            double a0 = 0, a1 = 2 * PI;
            if (c.kind == Curve2::Kind::Arc) {
                a0 = std::atan2((c.start - c.center).y(), (c.start - c.center).x());
                a1 = std::atan2((c.end - c.center).y(), (c.end - c.center).x());
                while (a1 <= a0) a1 += 2 * PI;
            }
            for (int i = 0; i <= CLASSIFY_SAMPLES; ++i) {
                const double t = a0 + (a1 - a0) * i / CLASSIFY_SAMPLES;
                p.push_back(c.center + c.radius * Vec2(std::cos(t), std::sin(t)));
            }
            break;
        }
        case Curve2::Kind::Spline: {
            const spline::Flat f = spline::expand(c.spline);
            for (int i = 0; i <= CLASSIFY_SAMPLES; ++i) p.push_back(spline::eval(f, f.a + (f.b - f.a) * i / CLASSIFY_SAMPLES));
            break;
        }
        default: break;
    }
    if (sc.reversed) std::reverse(p.begin(), p.end());
    return p;
}

double loopArea(const std::vector<DevelopedCurve>& loop) {
    double a = 0;
    for (const auto& c : loop) {
        const auto p = traversal(c);
        for (size_t i = 0; i + 1 < p.size(); ++i) a += p[i].x() * p[i + 1].y() - p[i + 1].x() * p[i].y();
    }
    return a / 2;
}

void reverseLoop(std::vector<DevelopedCurve>& loop) {
    std::reverse(loop.begin(), loop.end());
    for (auto& c : loop) c.reversed = !c.reversed;
}

bool lessPoint(const Point2& a, const Point2& b) {
    if (std::abs(a.x() - b.x()) > KERNEL_DEVELOP_FIT_TOL) return a.x() < b.x();
    return a.y() < b.y() - KERNEL_DEVELOP_FIT_TOL;
}

void canonicalStart(std::vector<DevelopedCurve>& loop) {
    if (loop.empty()) return;
    size_t best = 0;
    for (size_t i = 1; i < loop.size(); ++i)
        if (lessPoint(traversal(loop[i]).front(), traversal(loop[best]).front())) best = i;
    std::rotate(loop.begin(), loop.begin() + long(best), loop.end());
}

}

Result<std::vector<DevelopedSection>> sectionOfMappedFace(const TopoDS_Shape& tool, const MappedFace& face, const DevelopMap& m,
                                                       const Cancel* cancel) {
    std::vector<DevelopedSection> out;
    if (face.face.IsNull()) return out;
    BRepAlgoAPI_Common common;
    NCollection_List<TopoDS_Shape> args, tools;
    args.Append(face.face);
    tools.Append(tool);
    common.SetArguments(args);
    common.SetTools(tools);
    common.SetRunParallel(occtParallel());
    common.SetNonDestructive(true);
    if (!buildCancellable(common, cancel)) return Error("KERNEL_CANCELLED");
    if (!common.IsDone() || common.HasErrors()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("sectionCurvesOnFace"));
    const bool periodic = m.kind != DevelopMap::Kind::Plane;
    auto meanU = [](const TopoDS_Face& f) {
        double sum = 0;
        int n = 0;
        for (TopExp_Explorer ex(f, TopAbs_EDGE); ex.More(); ex.Next()) {
            double t0 = 0, t1 = 0;
            Handle(Geom2d_Curve) pc = BRep_Tool::CurveOnSurface(TopoDS::Edge(ex.Current()), f, t0, t1);
            if (pc.IsNull()) continue;
            for (int i = 0; i <= 4; ++i) sum += pc->Value(t0 + (t1 - t0) * i / 4).X(), ++n;
        }
        return n ? sum / n : 0.0;
    };
    const double uCentre = periodic ? face.uCentre : 0;
    for (TopExp_Explorer fx(common.Shape(), TopAbs_FACE); fx.More(); fx.Next()) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        const TopoDS_Face F = TopoDS::Face(fx.Current());
        const double shift = periodic ? 2 * PI * std::round((uCentre - meanU(F)) / (2 * PI)) : 0;
        const TopoDS_Wire outerW = BRepTools::OuterWire(F);
        DevelopedSection reg;
        for (TopExp_Explorer wx(F, TopAbs_WIRE); wx.More(); wx.Next()) {
            const TopoDS_Wire W = TopoDS::Wire(wx.Current());
            std::vector<DevelopedCurve> loop;
            for (BRepTools_WireExplorer ex(W, F); ex.More(); ex.Next()) {
                const TopoDS_Edge E = ex.Current();
                if (BRep_Tool::Degenerated(E)) continue;
                double t0 = 0, t1 = 0;
                Handle(Geom2d_Curve) pc = BRep_Tool::CurveOnSurface(E, F, t0, t1);
                if (pc.IsNull()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("sectionCurvesOnFace"));
                auto dev = [&](double t) {
                    const gp_Pnt2d q = pc->Value(t);
                    return developedOf(m, face, q.X() + shift, q.Y());
                };
                bool flip = false;
                auto c = classify(dev, t0, t1, flip);
                if (!c) return c.error();
                DevelopedCurve sc;
                sc.curve = std::move(*c);
                sc.reversed = (E.Orientation() == TopAbs_REVERSED) != flip;
                loop.push_back(std::move(sc));
            }
            if (loop.empty()) continue;
            if (W.IsSame(outerW)) {
                if (loopArea(loop) < 0) reverseLoop(loop);
                canonicalStart(loop);
                reg.outer = std::move(loop);
            } else {
                if (loopArea(loop) > 0) reverseLoop(loop);
                canonicalStart(loop);
                reg.holes.push_back(std::move(loop));
            }
        }
        if (reg.outer.empty()) continue;
        std::sort(reg.holes.begin(), reg.holes.end(),
                  [](const auto& x, const auto& y) { return lessPoint(traversal(x.front()).front(), traversal(y.front()).front()); });
        out.push_back(std::move(reg));
    }
    std::sort(out.begin(), out.end(), [](const DevelopedSection& x, const DevelopedSection& y) {
        return lessPoint(traversal(x.outer.front()).front(), traversal(y.outer.front()).front());
    });
    return out;
}

Result<RuledDevelopment> developRuledFace(const TopoDS_Face& face, int index, double tol, const Cancel* cancel) {
    TopLoc_Location loc;
    Handle(Geom_Surface) S = BRep_Tool::Surface(face, loc);
    if (S.IsNull()) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("surfaceType")).with("face", double(index));
    const gp_Trsf tr = loc.Transformation();
    double u0 = 0, u1 = 0, v0 = 0, v1 = 0;
    BRepTools::UVBounds(face, u0, u1, v0, v1);
    auto at = [&](double u, double v) { return fromPnt(S->Value(u, v).Transformed(tr)); };
    auto straight = [&](bool alongV) {
        for (int i = 0; i <= 8; ++i) {
            const double c = alongV ? u0 + (u1 - u0) * i / 8 : v0 + (v1 - v0) * i / 8;
            const Point3 a = alongV ? at(c, v0) : at(u0, c), b = alongV ? at(c, v1) : at(u1, c);
            const bool point = (b - a).norm() < KERNEL_MIN_DIMENSION;
            const Vec3 d = point ? Vec3::Zero() : Vec3((b - a).normalized());
            for (int j = 1; j < 8; ++j) {
                const double t = alongV ? v0 + (v1 - v0) * j / 8 : u0 + (u1 - u0) * j / 8;
                const Point3 p = alongV ? at(c, t) : at(t, c);
                if (((p - a) - (p - a).dot(d) * d).norm() > tol) return false;
            }
        }
        return true;
    };
    bool alongV = straight(true);
    if (!alongV && !straight(false)) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("surfaceType")).with("face", double(index));
    const double s0 = alongV ? u0 : v0, s1 = alongV ? u1 : v1, t0 = alongV ? v0 : u0, t1 = alongV ? v1 : u1;
    auto rail = [&](double s, bool second) { return alongV ? at(s, second ? t1 : t0) : at(second ? t1 : t0, s); };
    auto place = [](const Point2& A, const Point2& B, double r1, double r2, bool left) {
        const double d = (B - A).norm();
        const double x = (d * d + r1 * r1 - r2 * r2) / (2 * d), h2 = r1 * r1 - x * x;
        const double h = h2 > 0 ? std::sqrt(h2) : 0;
        const Vec2 e = (B - A) / d, n(-e.y(), e.x());
        return Point2(A + x * e + (left ? h : -h) * n);
    };
    double worst = 0;
    for (int N = 8; N <= 4096; N *= 2) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        std::vector<Point3> P(size_t(N) + 1), Q(size_t(N) + 1);
        for (int i = 0; i <= N; ++i) P[size_t(i)] = rail(s0 + (s1 - s0) * i / N, false), Q[size_t(i)] = rail(s0 + (s1 - s0) * i / N, true);
        RuledDevelopment out;
        out.rulings.resize(size_t(N) + 1);
        out.rulings[0] = {P[0], Q[0], Point2(0, 0), Point2(0, (Q[0] - P[0]).norm())};
        bool ok = true;
        worst = 0;
        for (int i = 0; i < N; ++i) {
            const Ruling& a = out.rulings[size_t(i)];
            const Point3 &p0 = P[size_t(i)], &q0 = Q[size_t(i)], &p1 = P[size_t(i) + 1], &q1 = Q[size_t(i) + 1];
            Ruling& b = out.rulings[size_t(i) + 1];
            b.p = p1, b.q = q1;
            const double dPQ1 = (q1 - p0).norm(), dQP1 = (p1 - q0).norm();
            if (dPQ1 <= dQP1) {
                b.Q = place(a.P, a.Q, dPQ1, (q1 - q0).norm(), false);
                b.P = place(a.P, b.Q, (p1 - p0).norm(), (p1 - q1).norm(), false);
                const double d = dQP1, dd = (b.P - a.Q).norm();
                worst = std::max(worst, std::abs(dd - d));
                out.maxStrain = std::max(out.maxStrain, d > 0 ? std::abs(dd - d) / d : 0.0);
            } else {
                b.P = place(a.P, a.Q, (p1 - p0).norm(), dQP1, false);
                b.Q = place(b.P, a.Q, (q1 - p1).norm(), (q1 - q0).norm(), false);
                const double d = dPQ1, dd = (b.Q - a.P).norm();
                worst = std::max(worst, std::abs(dd - d));
                out.maxStrain = std::max(out.maxStrain, d > 0 ? std::abs(dd - d) / d : 0.0);
            }
            const double sm = s0 + (s1 - s0) * (i + 0.5) / N;
            for (bool second : {false, true}) {
                const Point3 m = rail(sm, second), A = second ? q0 : p0, B = second ? q1 : p1;
                const double L = (B - A).norm();
                const double sag = L > 0 ? ((m - A) - (m - A).dot((B - A) / L) * (B - A) / L).norm() : (m - A).norm();
                ok = ok && sag <= tol;
            }
        }
        if (ok && worst <= tol) return out;
    }
    return Error("KERNEL_NOT_DEVELOPABLE").with("face", double(index)).with("actual", worst);
}

Result<Developability> developabilityOf(const TopoDS_Face& face, int index) {
    BRepAdaptor_Surface a(face);
    Developability d;
    auto ax = [&](const gp_Ax3& p) {
        d.map.origin = fromPnt(p.Location());
        d.map.axis = fromDir(p.Direction());
        d.map.xRef = fromDir(p.XDirection());
    };
    switch (a.GetType()) {
        case GeomAbs_Plane:
            d.kind = SurfaceInfo::Kind::Plane;
            d.map.kind = DevelopMap::Kind::Plane;
            ax(a.Plane().Position());
            return d;
        case GeomAbs_Cylinder:
            d.kind = SurfaceInfo::Kind::Cylinder;
            d.map.kind = DevelopMap::Kind::Cylinder;
            ax(a.Cylinder().Position());
            d.map.radius = a.Cylinder().Radius();
            return d;
        case GeomAbs_Cone: {
            const gp_Cone c = a.Cone();
            d.kind = SurfaceInfo::Kind::Cone;
            d.map.kind = DevelopMap::Kind::Cone;
            ax(c.Position());
            d.map.radius = c.RefRadius();
            d.map.halfAngle = c.SemiAngle();
            if (d.map.halfAngle < 0) {
                d.map.axis = -d.map.axis;
                d.map.halfAngle = -d.map.halfAngle;
            }
            return d;
        }
        default: break;
    }
    double u0, u1, v0, v1;
    BRepTools::UVBounds(face, u0, u1, v0, v1);
    GeomLProp_SLProps pr(BRep_Tool::Surface(face), 2, 1e-9);
    double kmax = 0;
    const int n = KERNEL_DEVELOP_GRID;
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
            pr.SetParameters(u0 + (u1 - u0) * (i + 0.5) / n, v0 + (v1 - v0) * (j + 0.5) / n);
            if (pr.IsCurvatureDefined()) kmax = std::max(kmax, std::abs(pr.GaussianCurvature()));
        }
    const gp_Pnt p0 = a.Value(u0, v0), p1 = a.Value(u1, v1);
    const double L = std::max(p0.Distance(p1), KERNEL_MIN_DIMENSION);
    d.gaussian = kmax;
    switch (a.GetType()) {
        case GeomAbs_Sphere: d.kind = SurfaceInfo::Kind::Sphere; break;
        case GeomAbs_Torus: d.kind = SurfaceInfo::Kind::Torus; break;
        default: d.kind = SurfaceInfo::Kind::Other; break;
    }
    if (kmax * L * L <= KERNEL_DEVELOP_CURV_TOL && d.kind == SurfaceInfo::Kind::Other) {
        d.map.kind = DevelopMap::Kind::Plane;
        return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("surfaceType")).with("face", static_cast<double>(index));
    }
    return Error("KERNEL_NOT_DEVELOPABLE").with("face", static_cast<double>(index)).with("gaussian", kmax);
}

}
