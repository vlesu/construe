// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel_occt/occt_build.h"
#include "kernel_occt/occt_convert.h"
#include "kernel_occt/occt_ops.h"

#include "base_geom/geom2.h"
#include "kernel/algorithms.h"
#include "kernel/kernel.h"
#include "kernel/tolerances.h"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepFill.hxx>
#include <GeomAPI_PointsToBSplineSurface.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepGProp.hxx>
#include <BRepLib.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <GeomAPI_IntSS.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <GeomAPI_ProjectPointOnCurve.hxx>
#include <GeomAPI_ProjectPointOnSurf.hxx>
#include <GeomLProp_SLProps.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TColStd_Array1OfReal.hxx>
#include <Geom_Circle.hxx>
#include <Geom_ConicalSurface.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <Geom_Plane.hxx>
#include <Geom_SphericalSurface.hxx>
#include <Geom_ToroidalSurface.hxx>
#include <ShapeFix_Face.hxx>
#include <ShapeFix_Shape.hxx>
#include <ShapeFix_Solid.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <Standard_Failure.hxx>
#include <TColgp_HArray1OfPnt.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <gp_Circ.hxx>
#include <gp_Pln.hxx>

#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::kernel::occt {

namespace {

Error buildError(const std::string& detail) { return Error("KERNEL_BUILD_FAILED").with("detail", detail); }

Vec3 refX(const Vec3& d) { return seamDirection(d); }

Handle(Geom_BSplineSurface) bsplineSurface(const BSplineSurfaceSpec& spec) {
    if (spec.nu < 2 || spec.nv < 2 || spec.P.size() != size_t(spec.nu) * size_t(spec.nv) ||
        spec.Uu.size() != size_t(spec.nu + spec.pu + 1) || spec.Uv.size() != size_t(spec.nv + spec.pv + 1))
        return {};
    NCollection_Array2<gp_Pnt> poles(1, spec.nu, 1, spec.nv);
    for (int i = 0; i < spec.nu; ++i)
        for (int j = 0; j < spec.nv; ++j) poles.SetValue(i + 1, j + 1, toPnt(spec.P[size_t(i) * size_t(spec.nv) + size_t(j)]));
    struct Knots {
        NCollection_Array1<double> k;
        NCollection_Array1<int> m;
    };
    auto knots = [](const std::vector<double>& flat) {
        std::vector<double> ks;
        std::vector<int> ms;
        for (double u : flat)
            if (ks.empty() || u > ks.back()) ks.push_back(u), ms.push_back(1);
            else ++ms.back();
        Knots out{NCollection_Array1<double>(1, int(ks.size())), NCollection_Array1<int>(1, int(ks.size()))};
        for (size_t i = 0; i < ks.size(); ++i) out.k.SetValue(int(i) + 1, ks[i]), out.m.SetValue(int(i) + 1, ms[i]);
        return out;
    };
    const Knots u = knots(spec.Uu), v = knots(spec.Uv);
    try {
        return new Geom_BSplineSurface(poles, u.k, v.k, u.m, v.m, spec.pu, spec.pv);
    } catch (const Standard_Failure&) {
        return {};
    }
}

Handle(Geom_Surface) makeSurface(const SurfaceSpec& s) {
    const Vec3 d = s.dir.normalized();
    gp_Ax3 ax(toPnt(s.point), toDir(d), toDir(refX(d)));
    switch (s.kind) {
        case SurfaceInfo::Kind::Plane: return new Geom_Plane(ax);
        case SurfaceInfo::Kind::Cylinder: return new Geom_CylindricalSurface(ax, s.radius);
        case SurfaceInfo::Kind::Cone: {
            gp_Ax3 c(toPnt(s.point + d), toDir(d), toDir(refX(d)));
            return new Geom_ConicalSurface(c, s.halfAngle, std::tan(s.halfAngle));
        }
        case SurfaceInfo::Kind::Sphere: return new Geom_SphericalSurface(ax, s.radius);
        case SurfaceInfo::Kind::Torus: return new Geom_ToroidalSurface(ax, s.radius, s.minorRadius);
        case SurfaceInfo::Kind::Other: {
            Handle(Geom_BSplineSurface) b = bsplineSurface(s.spline);
            if (!b.IsNull() && b->IsUClosed() && !b->IsUPeriodic()) try {
                    b->SetUPeriodic();
                } catch (const Standard_Failure&) {
                }
            return b;
        }
        default: return {};
    }
}

std::optional<TopoDS_Edge> intersectionEdge(const EdgeSpec& e, const std::vector<Handle(Geom_Surface)>& surfs, const TopoDS_Vertex& V1,
                                            const TopoDS_Vertex& V2, const Point3& p1, const Point3& p2, double tol) {
    const auto& c = e.curve;
    if (c.surfaceA < 0 || c.surfaceB < 0 || size_t(c.surfaceA) >= surfs.size() || size_t(c.surfaceB) >= surfs.size() || c.points.size() < 3)
        return std::nullopt;
    GeomAPI_IntSS ss(surfs[size_t(c.surfaceA)], surfs[size_t(c.surfaceB)], 1e-7);
    if (!ss.IsDone()) return std::nullopt;
    const Point3 pm = c.points[c.points.size() / 2];
    for (int i = 1; i <= ss.NbLines(); ++i) {
        Handle(Geom_Curve) g = ss.Line(i);
        if (e.v1 == e.v2 && !g->IsPeriodic() && g->IsClosed()) {
            Handle(Geom_BSplineCurve) b = Handle(Geom_BSplineCurve)::DownCast(g->Copy());
            if (b.IsNull()) continue;
            b->SetPeriodic();
            g = b;
        }
        auto param = [&](const Point3& q, double* t) {
            GeomAPI_ProjectPointOnCurve pr(toPnt(q), g);
            if (pr.NbPoints() == 0 || pr.LowerDistance() > 100 * tol) return false;
            *t = pr.LowerDistanceParameter();
            return true;
        };
        bool all = true;
        for (const auto& q : c.points) {
            double t;
            if (!param(q, &t)) {
                all = false;
                break;
            }
        }
        double t1, tm, t2;
        if (!all || !param(p1, &t1) || !param(pm, &tm) || !param(p2, &t2)) continue;
        const bool closed = e.v1 == e.v2;
        if (g->IsPeriodic()) {
            const double per = g->Period();
            auto wrap = [&](double t) {
                while (t < t1) t += per;
                while (t >= t1 + per) t -= per;
                return t;
            };
            tm = wrap(tm);
            t2 = closed ? t1 + per : wrap(t2);
            if (!closed && tm > t2) {
                g = g->Reversed();
                if (!param(p1, &t1) || !param(pm, &tm) || !param(p2, &t2)) continue;
                tm = wrap(tm);
                t2 = wrap(t2);
                if (tm > t2) continue;
            }
        } else {
            if (closed) continue;
            if (t1 > tm && tm > t2) {
                g = g->Reversed();
                if (!param(p1, &t1) || !param(pm, &tm) || !param(p2, &t2)) continue;
            }
            if (!(t1 < tm && tm < t2)) continue;
        }
        BRepBuilderAPI_MakeEdge mk(g, V1, V2, t1, t2);
        if (mk.IsDone()) return mk.Edge();
    }
    return std::nullopt;
}

Result<TopoDS_Edge> makeEdge(const EdgeSpec& e, const std::vector<TopoDS_Vertex>& vs, const std::vector<Point3>& pts,
                             const std::vector<Handle(Geom_Surface)>& surfs, double tol) {
    const TopoDS_Vertex &V1 = vs[size_t(e.v1)], &V2 = vs[size_t(e.v2)];
    const Point3 &p1 = pts[size_t(e.v1)], &p2 = pts[size_t(e.v2)];
    switch (e.curve.kind) {
        case CurveSpec::Kind::Line: {
            BRepBuilderAPI_MakeEdge mk(V1, V2);
            if (!mk.IsDone()) break;
            return mk.Edge();
        }
        case CurveSpec::Kind::Circle: {
            const Vec3 a = e.curve.axis.normalized();
            Vec3 x = (p1 - e.curve.center) - (p1 - e.curve.center).dot(a) * a;
            if (x.norm() < 1e-12) break;
            x.normalize();
            const gp_Circ c(gp_Ax2(toPnt(e.curve.center), toDir(a), toDir(x)), e.curve.radius);
            double u2 = TWO_PI;
            if (e.v1 != e.v2) {
                const Vec3 q = p2 - e.curve.center;
                u2 = geom2::sweepFromSinCos(q.dot(a.cross(x)), q.dot(x));
            }
            Handle(Geom_Circle) gc = new Geom_Circle(c);
            BRepBuilderAPI_MakeEdge mk(gc, V1, V2, 0, u2);
            if (mk.IsDone()) return mk.Edge();
            double dmax = 0;
            for (const Point3* p : {&p1, &p2}) {
                GeomAPI_ProjectPointOnCurve pc(toPnt(*p), gc);
                if (pc.NbPoints() == 0) {
                    dmax = std::numeric_limits<double>::infinity();
                    break;
                }
                dmax = std::max(dmax, pc.LowerDistance());
            }
            if (!(dmax <= tol * 10)) break;
            BRep_Builder bb;
            for (const TopoDS_Vertex* V : {&V1, &V2})
                if (BRep_Tool::Tolerance(*V) < dmax * 1.01) bb.UpdateVertex(*V, dmax * 1.01);
            BRepBuilderAPI_MakeEdge mk2(gc, V1, V2, 0, u2);
            if (!mk2.IsDone()) break;
            return mk2.Edge();
        }
        case CurveSpec::Kind::BSpline: {
            const auto& K = e.curve.knots;
            const auto& P = e.curve.poles;
            const int p = e.curve.degree;
            if (p < 1 || P.size() < size_t(p + 1) || K.size() != P.size() + size_t(p) + 1) break;
            std::vector<double> ks;
            std::vector<int> ms;
            for (double k : K) {
                if (!ks.empty() && k - ks.back() <= 1e-15) ++ms.back();
                else ks.push_back(k), ms.push_back(1);
            }
            TColgp_Array1OfPnt poles(1, int(P.size()));
            for (size_t i = 0; i < P.size(); ++i) poles.SetValue(int(i) + 1, toPnt(P[i]));
            TColStd_Array1OfReal kk(1, int(ks.size()));
            TColStd_Array1OfInteger mm(1, int(ms.size()));
            for (size_t i = 0; i < ks.size(); ++i) kk.SetValue(int(i) + 1, ks[i]), mm.SetValue(int(i) + 1, ms[i]);
            Handle(Geom_BSplineCurve) c;
            try {
                c = new Geom_BSplineCurve(poles, kk, mm, p);
            } catch (const Standard_Failure&) {
                break;
            }
            BRepBuilderAPI_MakeEdge mk(c, V1, V2, c->FirstParameter(), c->LastParameter());
            if (!mk.IsDone()) break;
            return mk.Edge();
        }
        case CurveSpec::Kind::Interp: {
            if (auto x = intersectionEdge(e, surfs, V1, V2, p1, p2, tol)) return *x;
            const bool closed = e.v1 == e.v2;
            const auto& q = e.curve.points;
            if (q.size() < (closed ? 3u : 2u)) break;
            Handle(TColgp_HArray1OfPnt) arr = new NCollection_HArray1<gp_Pnt>(1, int(q.size()));
            for (size_t i = 0; i < q.size(); ++i) arr->SetValue(int(i) + 1, toPnt(q[i]));
            GeomAPI_Interpolate in(arr, closed, 1e-9);
            in.Perform();
            if (!in.IsDone()) break;
            Handle(Geom_BSplineCurve) c = in.Curve();
            BRepBuilderAPI_MakeEdge mk(c, V1, V2, c->FirstParameter(), c->LastParameter());
            if (!mk.IsDone()) break;
            return mk.Edge();
        }
    }
    return buildError("edge");
}

bool insideFace(const TopoDS_Face& f, const Point3& p, double tol) {
    Handle(Geom_Surface) s = BRep_Tool::Surface(f);
    GeomAPI_ProjectPointOnSurf pr(toPnt(p), s);
    if (!pr.IsDone() || pr.NbPoints() == 0) return false;
    double u, v;
    pr.LowerDistanceParameters(u, v);
    BRepClass_FaceClassifier cl(f, gp_Pnt2d(u, v), tol);
    return cl.State() == TopAbs_IN;
}

std::optional<TopoDS_Face> capFace(const FaceSpec& fs, const SolidSpec& spec, double tol) {
    const SurfaceSpec& ss = spec.surfaces[size_t(fs.surface)];
    if ((ss.kind != SurfaceInfo::Kind::Sphere && ss.kind != SurfaceInfo::Kind::Cone) || fs.loops.size() != 1 || fs.loops[0].size() != 1)
        return std::nullopt;
    const EdgeSpec& e = spec.edges[size_t(fs.loops[0][0].edge)];
    if (e.curve.kind != CurveSpec::Kind::Circle || e.v1 != e.v2) return std::nullopt;
    const Vec3 a = e.curve.axis.normalized();
    const Vec3 w = e.curve.center - ss.point;
    if ((w - w.dot(a) * a).norm() > tol) return std::nullopt;
    Handle(Geom_Surface) surf;
    double v0 = 0, v1 = 0;
    if (ss.kind == SurfaceInfo::Kind::Sphere) {
        surf = new Geom_SphericalSurface(gp_Ax3(toPnt(ss.point), toDir(a), toDir(seamDirection(a))), ss.radius);
        const double h = w.dot(a) / ss.radius;
        if (std::abs(h) >= 1) return std::nullopt;
        const double vc = std::asin(h), hi = (fs.inside - ss.point).dot(a);
        if (hi > w.dot(a)) v0 = vc, v1 = PI / 2;
        else v0 = -PI / 2, v1 = vc;
    } else {
        const Vec3 d = ss.dir.normalized();
        if (std::abs(std::abs(a.dot(d)) - 1) > 1e-9) return std::nullopt;
        surf = makeSurface(ss);
        const double t = w.dot(d), ti = (fs.inside - ss.point).dot(d), c = std::cos(ss.halfAngle);
        if (!(ti < t)) return std::nullopt;
        v0 = -1 / c;
        v1 = (t - 1) / c;
    }
    BRepBuilderAPI_MakeFace mk(surf, 0, TWO_PI, v0, v1, tol);
    if (!mk.IsDone()) return std::nullopt;
    TopoDS_Face f = mk.Face();
    if (!insideFace(f, fs.inside, tol)) return std::nullopt;
    double u, v;
    GeomAPI_ProjectPointOnSurf pr(toPnt(fs.inside), surf);
    if (!pr.IsDone() || pr.NbPoints() == 0) return std::nullopt;
    pr.LowerDistanceParameters(u, v);
    GeomLProp_SLProps props(surf, u, v, 1, 1e-9);
    if (!props.IsNormalDefined()) return std::nullopt;
    const gp_Dir n = props.Normal();
    if (n.X() * fs.outward.x() + n.Y() * fs.outward.y() + n.Z() * fs.outward.z() < 0) f.Reverse();
    return f;
}

Result<TopoDS_Face> makeFace(const FaceSpec& fs, const Handle(Geom_Surface)& surf, const std::vector<TopoDS_Edge>& edges, double tol) {
    GeomAPI_ProjectPointOnSurf pr(toPnt(fs.inside), surf);
    if (!pr.IsDone() || pr.NbPoints() == 0) return buildError("face inside");
    double u, v;
    pr.LowerDistanceParameters(u, v);
    GeomLProp_SLProps props(surf, u, v, 1, 1e-9);
    if (!props.IsNormalDefined()) return buildError("face normal");
    const gp_Dir n = props.Normal();
    const bool flip = n.X() * fs.outward.x() + n.Y() * fs.outward.y() + n.Z() * fs.outward.z() < 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const bool rev = flip != (attempt == 1);
        BRep_Builder b;
        TopoDS_Face f;
        b.MakeFace(f, surf, tol);
        for (const auto& loop : fs.loops) {
            TopoDS_Wire w;
            b.MakeWire(w);
            for (const auto& le : loop) {
                TopoDS_Edge e = edges[size_t(le.edge)];
                b.Add(w, le.reversed ? TopoDS::Edge(e.Reversed()) : e);
            }
            w.Closed(true);
            b.Add(f, rev ? TopoDS::Wire(w.Reversed()) : w);
        }
        ShapeFix_Face fix(f);
        fix.SetPrecision(tol);
        fix.SetMaxTolerance(1e-3);
        fix.FixOrientationMode() = 0;
        fix.FixAddNaturalBoundMode() = 0;
        fix.Perform();
        TopoDS_Face g = fix.Face();
        if (insideFace(g, fs.inside, tol)) {
            if (flip) g.Reverse();
            return g;
        }
    }
    return buildError("face domain");
}

}

Result<TopoDS_Shape> buildSolidFromFaces(const SolidSpec& spec, const Cancel* cancel) {
    try {
        std::vector<TopoDS_Vertex> vs;
        for (const auto& p : spec.vertices) vs.push_back(BRepBuilderAPI_MakeVertex(toPnt(p)).Vertex());
        std::vector<Handle(Geom_Surface)> surfs;
        for (const auto& s : spec.surfaces) {
            surfs.push_back(makeSurface(s));
            if (surfs.back().IsNull()) return buildError("surface");
        }
        std::vector<TopoDS_Edge> edges;
        for (size_t i = 0; i < spec.edges.size(); ++i) {
            const auto& e = spec.edges[i];
            if (e.v1 < 0 || e.v2 < 0 || size_t(e.v1) >= vs.size() || size_t(e.v2) >= vs.size()) return buildError("edge " + std::to_string(i));
            auto r = makeEdge(e, vs, spec.vertices, surfs, spec.tolerance);
            if (!r) return buildError("edge " + std::to_string(i));
            edges.push_back(*r);
        }
        BRepBuilderAPI_Sewing sew(spec.tolerance);
        for (size_t i = 0; i < spec.faces.size(); ++i) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            const auto& fs = spec.faces[i];
            if (fs.surface < 0 || size_t(fs.surface) >= surfs.size()) return buildError("face " + std::to_string(i));
            for (const auto& l : fs.loops)
                for (const auto& le : l)
                    if (le.edge < 0 || size_t(le.edge) >= edges.size()) return buildError("face " + std::to_string(i));
            if (auto cap = capFace(fs, spec, spec.tolerance)) {
                sew.Add(*cap);
                continue;
            }
            auto f = makeFace(fs, surfs[size_t(fs.surface)], edges, spec.tolerance);
            if (!f) return buildError("face " + std::to_string(i) + " " + *f.error().stringParam("detail"));
            sew.Add(*f);
        }
        if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { sew.Perform(r); })) return Error("KERNEL_CANCELLED");
        if (sew.NbFreeEdges() > 0) return buildError("sewing free edges " + std::to_string(sew.NbFreeEdges()));
        const TopoDS_Shape sewn = sew.SewedShape();
        std::vector<TopoDS_Shell> shells;
        for (TopExp_Explorer ex(sewn, TopAbs_SHELL); ex.More(); ex.Next()) shells.push_back(TopoDS::Shell(ex.Current()));
        if (shells.size() != 1) return buildError("shells " + std::to_string(shells.size()));
        BRepBuilderAPI_MakeSolid ms(shells.front());
        if (!ms.IsDone()) return buildError("solid");
        ShapeFix_Solid fs;
        fs.Init(ms.Solid());
        if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { fs.Perform(r); })) return Error("KERNEL_CANCELLED");
        TopoDS_Shape solid = fs.Solid();
        TopExp_Explorer se(solid, TopAbs_SOLID);
        if (!se.More()) return buildError("solid");
        TopoDS_Solid sol = TopoDS::Solid(se.Current());
        BRepLib::OrientClosedSolid(sol);
        ShapeUpgrade_UnifySameDomain unify(sol, true, true, false);
        unify.Build();
        TopoDS_Shape out = unify.Shape();
        TopExp_Explorer oe(out, TopAbs_SOLID);
        if (!oe.More()) return buildError("unify");
        out = oe.Current();
        if (!BRepCheck_Analyzer(out).IsValid()) {
            ShapeFix_Shape sfs(out);
            sfs.SetPrecision(spec.tolerance);
            sfs.SetMaxTolerance(1e-3);
            if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { sfs.Perform(r); })) return Error("KERNEL_CANCELLED");
            out = sfs.Shape();
            TopExp_Explorer fe(out, TopAbs_SOLID);
            if (!fe.More()) return buildError("invalid");
            out = fe.Current();
            if (!BRepCheck_Analyzer(out).IsValid()) return buildError("invalid");
        }
        GProp_GProps g;
        BRepGProp::VolumeProperties(out, g);
        if (!(g.Mass() > 0)) return buildError("volume");
        return out;
    } catch (const Standard_Failure& e) {
        return buildError(std::string("exception ") + e.what());
    }
}

static std::optional<TopoDS_Face> surfaceFace(const BSplineSurfaceSpec& spec) {
    Handle(Geom_BSplineSurface) surf = bsplineSurface(spec);
    if (surf.IsNull()) return std::nullopt;
    const double tol = KERNEL_SURFACE_SEW_TOL;
    BRepBuilderAPI_MakeFace mf(surf, tol);
    if (!mf.IsDone()) return std::nullopt;
    ShapeFix_Face ff(mf.Face());
    ff.SetPrecision(tol);
    ff.Perform();
    return ff.Face();
}

static Handle(Geom_BSplineSurface) offsetSurface(const Handle(Geom_BSplineSurface)& s, double h) {
    constexpr int n = 40;
    double u0, u1, v0, v1;
    s->Bounds(u0, u1, v0, v1);
    TColgp_Array2OfPnt pts(1, n + 1, 1, n + 1);
    for (int i = 0; i <= n; ++i)
        for (int j = 0; j <= n; ++j) {
            const double u = u0 + (u1 - u0) * i / n, v = v0 + (v1 - v0) * j / n;
            GeomLProp_SLProps pp(s, u, v, 1, 1e-9);
            gp_Dir nd(0, 0, 1);
            if (pp.IsNormalDefined()) {
                nd = pp.Normal();
            } else {
                const double du = (u1 - u0) * 1e-6 * (i == n ? -1 : 1), dv = (v1 - v0) * 1e-6 * (j == n ? -1 : 1);
                GeomLProp_SLProps pq(s, u + (i == 0 || i == n ? du : 0), v + (j == 0 || j == n ? dv : 0), 1, 1e-9);
                if (pq.IsNormalDefined()) nd = pq.Normal();
            }
            pts(i + 1, j + 1) = s->Value(u, v).Translated(gp_Vec(nd) * h);
        }
    auto collapse = [&](bool alongU, int k) {
        const gp_Pnt p0 = alongU ? s->Value(u0 + (u1 - u0) * (k - 1) / n, v0) : s->Value(u0, v0 + (v1 - v0) * (k - 1) / n);
        for (int m = 0; m <= n; ++m) {
            const double t = m / double(n);
            const gp_Pnt q = alongU ? s->Value(u0 + (u1 - u0) * (k - 1) / n, v0 + (v1 - v0) * t) : s->Value(u0 + (u1 - u0) * t, v0 + (v1 - v0) * (k - 1) / n);
            if (q.Distance(p0) > KERNEL_SURFACE_SEW_TOL) return;
        }
        gp_XYZ mean(0, 0, 0);
        for (int m = 1; m <= n + 1; ++m) mean += (alongU ? pts(k, m) : pts(m, k)).XYZ();
        mean /= n + 1;
        for (int m = 1; m <= n + 1; ++m) (alongU ? pts(k, m) : pts(m, k)) = gp_Pnt(mean);
    };
    collapse(true, 1), collapse(true, n + 1), collapse(false, 1), collapse(false, n + 1);
    auto closed = [&](bool alongU) {
        for (int m = 0; m <= n; ++m) {
            const double t = m / double(n);
            const gp_Pnt a = alongU ? s->Value(u0, v0 + (v1 - v0) * t) : s->Value(u0 + (u1 - u0) * t, v0);
            const gp_Pnt b = alongU ? s->Value(u1, v0 + (v1 - v0) * t) : s->Value(u0 + (u1 - u0) * t, v1);
            if (a.Distance(b) > KERNEL_SURFACE_SEW_TOL) return false;
        }
        return true;
    };
    if (closed(true))
        for (int m = 1; m <= n + 1; ++m) pts(n + 1, m) = pts(1, m);
    if (closed(false))
        for (int m = 1; m <= n + 1; ++m) pts(m, n + 1) = pts(m, 1);
    GeomAPI_PointsToBSplineSurface fit;
    fit.Interpolate(pts);
    if (!fit.IsDone()) return nullptr;
    return fit.Surface();
}

Result<TopoDS_Shape> buildThickSurface(const BSplineSurfaceSpec& spec, double back, double front, const Cancel* cancel) {
    try {
        Handle(Geom_BSplineSurface) s = bsplineSurface(spec);
        if (s.IsNull()) return buildError("surface");
        Handle(Geom_BSplineSurface) sb = back == 0 ? s : offsetSurface(s, back), sf = front == 0 ? s : offsetSurface(s, front);
        if (sb.IsNull() || sf.IsNull()) return buildError("offset");
        const double tol = KERNEL_SURFACE_SEW_TOL;
        BRepBuilderAPI_Sewing sew(tol);
        for (const auto& g : {sb, sf}) {
            BRepBuilderAPI_MakeFace mf(g, tol);
            if (!mf.IsDone()) return buildError("surface");
            sew.Add(mf.Face());
        }
        double u0, u1, v0, v1;
        s->Bounds(u0, u1, v0, v1);
        auto iso = [](const Handle(Geom_BSplineSurface)& g, bool u, double t) -> Handle(Geom_Curve) { return u ? g->UIso(t) : g->VIso(t); };
        auto samePlace = [&](const Handle(Geom_Curve)& a, const Handle(Geom_Curve)& b) {
            for (int m = 0; m <= 10; ++m) {
                const double ta = a->FirstParameter() + (a->LastParameter() - a->FirstParameter()) * m / 10,
                             tb = b->FirstParameter() + (b->LastParameter() - b->FirstParameter()) * m / 10;
                if (a->Value(ta).Distance(b->Value(tb)) > tol) return false;
            }
            return true;
        };
        auto point = [&](const Handle(Geom_Curve)& a) {
            const gp_Pnt p = a->Value(a->FirstParameter());
            for (int m = 1; m <= 10; ++m)
                if (a->Value(a->FirstParameter() + (a->LastParameter() - a->FirstParameter()) * m / 10).Distance(p) > tol) return false;
            return true;
        };
        auto end = [](const Handle(Geom_BSplineSurface)& g, bool u, bool last) {
            double a0, a1, b0, b1;
            g->Bounds(a0, a1, b0, b1);
            return u ? (last ? a1 : a0) : (last ? b1 : b0);
        };
        int nWalls = 0;
        for (bool u : {true, false}) {
            const double a = u ? u0 : v0, b = u ? u1 : v1;
            if (samePlace(iso(s, u, a), iso(s, u, b))) continue;
            for (bool last : {false, true}) {
                if (point(iso(s, u, last ? b : a))) continue;
                const TopoDS_Edge e1 = BRepBuilderAPI_MakeEdge(iso(sb, u, end(sb, u, last))).Edge(),
                                  e2 = BRepBuilderAPI_MakeEdge(iso(sf, u, end(sf, u, last))).Edge();
                sew.Add(BRepFill::Face(e1, e2));
                ++nWalls;
            }
        }
        if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { sew.Perform(r); })) return Error("KERNEL_CANCELLED");
        if (sew.NbFreeEdges() > 0) return buildError("not closed " + std::to_string(sew.NbFreeEdges()) + " walls " + std::to_string(nWalls));
        std::vector<TopoDS_Shell> shells;
        for (TopExp_Explorer ex(sew.SewedShape(), TopAbs_SHELL); ex.More(); ex.Next()) shells.push_back(TopoDS::Shell(ex.Current()));
        if (shells.size() != 1) return buildError("shells " + std::to_string(shells.size()));
        BRepBuilderAPI_MakeSolid ms(shells.front());
        if (!ms.IsDone()) return buildError("solid");
        ShapeFix_Solid fs;
        fs.Init(ms.Solid());
        if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { fs.Perform(r); })) return Error("KERNEL_CANCELLED");
        TopExp_Explorer se(fs.Solid(), TopAbs_SOLID);
        if (!se.More()) return buildError("solid");
        TopoDS_Solid sol = TopoDS::Solid(se.Current());
        BRepLib::OrientClosedSolid(sol);
        TopoDS_Shape out = sol;
        if (!BRepCheck_Analyzer(out).IsValid()) {
            ShapeFix_Shape sfs(out);
            sfs.SetPrecision(tol);
            sfs.SetMaxTolerance(1e-3);
            if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { sfs.Perform(r); })) return Error("KERNEL_CANCELLED");
            TopExp_Explorer fe(sfs.Shape(), TopAbs_SOLID);
            if (!fe.More()) return buildError("invalid");
            out = fe.Current();
            if (!BRepCheck_Analyzer(out).IsValid()) return buildError("invalid");
        }
        return out;
    } catch (const Standard_Failure& e) {
        return buildError(std::string("exception ") + e.what());
    }
}

std::optional<Point3> sheetSelfIntersection(const BSplineSurfaceSpec& spec) {
    try {
        Handle(Geom_BSplineSurface) s = bsplineSurface(spec);
        if (s.IsNull()) return std::nullopt;
        constexpr int n = 32;
        double u0, u1, v0, v1;
        s->Bounds(u0, u1, v0, v1);
        std::vector<gp_Pnt> p(size_t((n + 1) * (n + 1)));
        auto at = [&](int i, int j) -> gp_Pnt& { return p[size_t(i * (n + 1) + j)]; };
        for (int i = 0; i <= n; ++i)
            for (int j = 0; j <= n; ++j) at(i, j) = s->Value(u0 + (u1 - u0) * i / n, v0 + (v1 - v0) * j / n);
        const double tol = KERNEL_SURFACE_SEW_TOL;
        auto rowSame = [&](bool alongU, int k) {
            for (int m = 0; m <= n; ++m)
                if ((alongU ? at(k, m) : at(m, k)).Distance(alongU ? at(k, 0) : at(0, k)) > tol) return false;
            return true;
        };
        auto ends = [&](bool alongU) {
            for (int m = 0; m <= n; ++m)
                if ((alongU ? at(0, m) : at(m, 0)).Distance(alongU ? at(n, m) : at(m, n)) > tol) return false;
            return true;
        };
        const bool cu = ends(true), cv = ends(false);
        const bool pu0 = rowSame(true, 0), pu1 = rowSame(true, n), pv0 = rowSame(false, 0), pv1 = rowSame(false, n);
        auto pole = [&](int i, int j) { return (i == 0 && pu0) || (i == n && pu1) || (j == 0 && pv0) || (j == n && pv1); };
        auto spacing = [&](int i, int j) {
            double h = std::numeric_limits<double>::max();
            for (auto [di, dj] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                const int a = i + di, b = j + dj;
                if (a < 0 || a > n || b < 0 || b > n) continue;
                const double d = at(i, j).Distance(at(a, b));
                if (d > tol) h = std::min(h, d);
            }
            return h;
        };
        auto apart = [&](int a, int b, bool closed) {
            int d = std::abs(a - b);
            if (closed) d = std::min(d, n - d);
            return d;
        };
        for (int i = 0; i <= n; ++i)
            for (int j = 0; j <= n; ++j) {
                if (pole(i, j)) continue;
                for (int a = i; a <= n; ++a)
                    for (int b = 0; b <= n; ++b) {
                        if (pole(a, b) || std::max(apart(i, a, cu), apart(j, b, cv)) < 3) continue;
                        if (at(i, j).Distance(at(a, b)) < 0.25 * std::min(spacing(i, j), spacing(a, b))) {
                            const gp_Pnt& q = at(i, j);
                            return Point3(q.X(), q.Y(), q.Z());
                        }
                    }
            }
        return std::nullopt;
    } catch (const Standard_Failure&) {
        return std::nullopt;
    }
}

std::optional<TopoDS_Face> buildSheetFace(const BSplineSurfaceSpec& spec) {
    try {
        return surfaceFace(spec);
    } catch (const Standard_Failure&) {
        return std::nullopt;
    }
}

Result<TopoDS_Shape> buildPrismFromSurface(const BSplineSurfaceSpec& spec, const Vec3& dir, const Cancel* cancel) {
    try {
        const auto face = surfaceFace(spec);
        if (!face) return buildError("surface");
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        BRepPrimAPI_MakePrism mp(*face, gp_Vec(dir.x(), dir.y(), dir.z()));
        if (!mp.IsDone()) return buildError("solid");
        TopExp_Explorer se(mp.Shape(), TopAbs_SOLID);
        if (!se.More()) return buildError("solid");
        ShapeFix_Solid fs;
        fs.Init(TopoDS::Solid(se.Current()));
        if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { fs.Perform(r); })) return Error("KERNEL_CANCELLED");
        TopExp_Explorer fe(fs.Solid(), TopAbs_SOLID);
        if (!fe.More()) return buildError("solid");
        TopoDS_Solid sol = TopoDS::Solid(fe.Current());
        BRepLib::OrientClosedSolid(sol);
        if (!BRepCheck_Analyzer(sol).IsValid()) return buildError("invalid");
        GProp_GProps g;
        BRepGProp::VolumeProperties(sol, g);
        if (!(g.Mass() > 0)) return buildError("volume");
        return TopoDS_Shape(sol);
    } catch (const Standard_Failure& e) {
        return buildError(std::string("exception ") + e.what());
    }
}

Result<TopoDS_Shape> buildSolidFromSurface(const BSplineSurfaceSpec& spec, const Cancel* cancel) {
    try {
        const auto face = surfaceFace(spec);
        if (!face) return buildError("surface");
        const double tol = KERNEL_SURFACE_SEW_TOL;
        BRepBuilderAPI_Sewing sew(tol);
        sew.Add(*face);
        if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { sew.Perform(r); })) return Error("KERNEL_CANCELLED");
        if (sew.NbFreeEdges() > 0) return buildError("not closed");
        std::vector<TopoDS_Shell> shells;
        for (TopExp_Explorer ex(sew.SewedShape(), TopAbs_SHELL); ex.More(); ex.Next()) shells.push_back(TopoDS::Shell(ex.Current()));
        if (shells.empty()) {
            BRep_Builder b;
            TopoDS_Shell sh;
            b.MakeShell(sh);
            for (TopExp_Explorer ex(sew.SewedShape(), TopAbs_FACE); ex.More(); ex.Next()) b.Add(sh, ex.Current());
            sh.Closed(true);
            shells.push_back(sh);
        }
        if (shells.size() != 1) return buildError("shells " + std::to_string(shells.size()));
        BRepBuilderAPI_MakeSolid ms(shells.front());
        if (!ms.IsDone()) return buildError("solid");
        ShapeFix_Solid fs;
        fs.Init(ms.Solid());
        if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { fs.Perform(r); })) return Error("KERNEL_CANCELLED");
        TopExp_Explorer se(fs.Solid(), TopAbs_SOLID);
        if (!se.More()) return buildError("solid");
        TopoDS_Solid sol = TopoDS::Solid(se.Current());
        BRepLib::OrientClosedSolid(sol);
        TopoDS_Shape out = sol;
        if (!BRepCheck_Analyzer(out).IsValid()) {
            ShapeFix_Shape sfs(out);
            sfs.SetPrecision(tol);
            sfs.SetMaxTolerance(1e-3);
            if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { sfs.Perform(r); })) return Error("KERNEL_CANCELLED");
            TopExp_Explorer fe(sfs.Shape(), TopAbs_SOLID);
            if (!fe.More()) return buildError("invalid");
            out = fe.Current();
            if (!BRepCheck_Analyzer(out).IsValid()) return buildError("invalid");
        }
        GProp_GProps g;
        BRepGProp::VolumeProperties(out, g);
        if (!(g.Mass() > 0)) return buildError("volume");
        return out;
    } catch (const Standard_Failure& e) {
        return buildError(std::string("exception ") + e.what());
    }
}

Result<TopoDS_Shell> buildShellFromMesh(const MeshSpec& m, const Cancel* cancel) {
    try {
        BRep_Builder b;
        std::vector<TopoDS_Vertex> vs;
        for (const auto& p : m.vertices) vs.push_back(BRepBuilderAPI_MakeVertex(toPnt(p)).Vertex());
        std::map<std::pair<int, int>, TopoDS_Edge> edgeOf;
        TopoDS_Shell shell;
        b.MakeShell(shell);
        for (size_t t = 0; t < m.triangles.size(); ++t) {
            if (t % 1024 == 0 && cancelled(cancel)) return Error("KERNEL_CANCELLED");
            const auto& tri = m.triangles[t];
            for (int k : tri)
                if (k < 0 || size_t(k) >= vs.size()) return buildError("mesh index");
            const Point3 &a = m.vertices[size_t(tri[0])], &bb = m.vertices[size_t(tri[1])], &c = m.vertices[size_t(tri[2])];
            const Vec3 n = (bb - a).cross(c - a);
            if (n.norm() < 1e-14) return buildError("mesh degenerate");
            TopoDS_Wire w;
            b.MakeWire(w);
            for (int k = 0; k < 3; ++k) {
                const int i = tri[size_t(k)], j = tri[size_t((k + 1) % 3)];
                const auto key = std::make_pair(std::min(i, j), std::max(i, j));
                auto it = edgeOf.find(key);
                if (it == edgeOf.end()) {
                    BRepBuilderAPI_MakeEdge mk(vs[size_t(key.first)], vs[size_t(key.second)]);
                    if (!mk.IsDone()) return buildError("mesh edge");
                    it = edgeOf.emplace(key, mk.Edge()).first;
                }
                b.Add(w, i < j ? it->second : TopoDS::Edge(it->second.Reversed()));
            }
            w.Closed(true);
            BRepBuilderAPI_MakeFace mf(gp_Pln(toPnt(a), toDir(n.normalized())), w, true);
            if (!mf.IsDone()) return buildError("mesh face");
            b.Add(shell, mf.Face());
        }
        shell.Closed(BRep_Tool::IsClosed(shell));
        return shell;
    } catch (const Standard_Failure& e) {
        return buildError(std::string("exception ") + e.what());
    }
}

Result<TopoDS_Shape> buildSolidFromMesh(const MeshSpec& m, const Cancel* cancel) {
    auto built = buildShellFromMesh(m, cancel);
    if (!built) return built.error();
    try {
        BRep_Builder b;
        const TopoDS_Shell& shell = *built;
        if (!shell.Closed()) return buildError("mesh open");
        TopoDS_Solid sol;
        b.MakeSolid(sol);
        b.Add(sol, shell);
        BRepLib::OrientClosedSolid(sol);
        TopoDS_Shape out = sol;
        if (m.triangles.size() <= KERNEL_MESH_UNIFY_MAX) {
            ShapeUpgrade_UnifySameDomain unify(sol, true, true, false);
            unify.SetLinearTolerance(1e-9);
            unify.SetAngularTolerance(1e-9);
            unify.Build();
            TopExp_Explorer ex(unify.Shape(), TopAbs_SOLID);
            if (ex.More() && BRepCheck_Analyzer(ex.Current()).IsValid()) out = ex.Current();
        }
        GProp_GProps g;
        BRepGProp::VolumeProperties(out, g);
        if (!(g.Mass() > 0)) return buildError("volume");
        return out;
    } catch (const Standard_Failure& e) {
        return buildError(std::string("exception ") + e.what());
    }
}

}
