// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel_occt/occt_hlr.h"

#include "base_geom/geom2.h"
#include "kernel_occt/occt_convert.h"
#include "kernel_occt/occt_ops.h"
#include "kernel/tolerances.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepLib.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GeomAdaptor_Curve.hxx>
#include <GeomAdaptor_Surface.hxx>
#include <GeomProjLib.hxx>
#include <Geom2d_BSplineCurve.hxx>
#include <Geom2d_BezierCurve.hxx>
#include <Geom2d_Line.hxx>
#include <Geom2d_TrimmedCurve.hxx>
#include <Geom_Circle.hxx>
#include <Geom_Conic.hxx>
#include <Geom_Ellipse.hxx>
#include <Geom_RectangularTrimmedSurface.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <Precision.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <HLRAlgo_Projector.hxx>
#include <IMeshTools_Parameters.hxx>
#include <HLRBRep_Algo.hxx>
#include <HLRBRep_HLRToShape.hxx>
#include <HLRBRep_PolyAlgo.hxx>
#include <HLRBRep_PolyHLRToShape.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>

#include <cmath>
#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace construe::kernel::occt {

namespace {

void addEdge(const TopoDS_Edge& e, double chordTol, std::vector<ViewCurve>& out) {
    BRepAdaptor_Curve c(e);
    const double f = c.FirstParameter(), l = c.LastParameter();
    if (!(l > f)) return;
    if (GCPnts_AbscissaPoint::Length(c, f, l) <= KERNEL_HLR_MIN_LENGTH) return;
    auto p2 = [](const gp_Pnt& p) { return Point2(p.X(), p.Y()); };
    ViewCurve vc;
    if (c.GetType() == GeomAbs_Line) {
        vc.kind = ViewCurve::Kind::Line;
        vc.p1 = p2(c.Value(f));
        vc.p2 = p2(c.Value(l));
        out.push_back(std::move(vc));
        return;
    }
    if (c.GetType() == GeomAbs_Circle) {
        const gp_Circ ci = c.Circle();
        const double az = ci.Axis().Direction().Z();
        if (1 - std::abs(az) <= KERNEL_HLR_PARALLEL_TOL) {
            vc.center = p2(ci.Location());
            vc.radius = ci.Radius();
            const double span = l - f;
            if (span >= 2 * PI - KERNEL_FULL_TURN_TOL) {
                vc.kind = ViewCurve::Kind::Circle;
            } else {
                const gp_Pnt a = c.Value(az > 0 ? f : l);
                vc.kind = ViewCurve::Kind::Arc;
                vc.start = geom2::normalizeAngleSym(std::atan2(a.Y() - ci.Location().Y(), a.X() - ci.Location().X()));
                vc.end = vc.start + span;
            }
            out.push_back(std::move(vc));
            return;
        }
    }
    vc.kind = ViewCurve::Kind::Polyline;
    GCPnts_QuasiUniformDeflection d(c, chordTol, f, l);
    if (d.IsDone() && d.NbPoints() >= 2) {
        for (int i = 1; i <= d.NbPoints(); ++i) vc.points.push_back(p2(d.Value(i)));
    } else {
        vc.points = {p2(c.Value(f)), p2(c.Value(l))};
    }
    vc.points.front() = p2(c.Value(f));
    vc.points.back() = p2(c.Value(l));
    auto farthestFrom = [&](size_t from) {
        size_t best = from;
        for (size_t i = 0; i < vc.points.size(); ++i)
            if ((vc.points[i] - vc.points[from]).norm() > (vc.points[best] - vc.points[from]).norm()) best = i;
        return best;
    };
    const size_t ia = farthestFrom(0), ib = farthestFrom(ia);
    const double far = (vc.points[ib] - vc.points[ia]).norm();
    if (far > KERNEL_HLR_MIN_LENGTH) {
        const Point2 a = vc.points[ia], b = vc.points[ib];
        const Vec2 u = (b - a) / far;
        bool straight = true;
        for (const auto& p : vc.points) straight = straight && std::abs(u.x() * (p.y() - a.y()) - u.y() * (p.x() - a.x())) <= KERNEL_HLR_MIN_LENGTH;
        if (straight) {
            ViewCurve line;
            line.kind = ViewCurve::Kind::Line;
            const bool aFirst = (a - vc.points.front()).norm() <= (b - vc.points.front()).norm();
            line.p1 = aFirst ? a : b;
            line.p2 = aFirst ? b : a;
            out.push_back(std::move(line));
            return;
        }
    }
    out.push_back(std::move(vc));
}

void collect(TopoDS_Shape comp, double chordTol, std::vector<ViewCurve>& out) {
    if (comp.IsNull()) return;
    BRepLib::BuildCurves3d(comp);
    for (TopExp_Explorer ex(comp, TopAbs_EDGE); ex.More(); ex.Next()) addEdge(TopoDS::Edge(ex.Current()), chordTol, out);
}

template <class ToShape>
bool collectAll(ToShape& h, double chordTol, const Cancel* cancel, HlrProjection& out) {
    using Set = TopoDS_Shape (ToShape::*)();
    const std::pair<Set, std::vector<ViewCurve>*> sets[] = {
        {&ToShape::VCompound, &out.visible},              {&ToShape::OutLineVCompound, &out.visible},
        {&ToShape::HCompound, &out.hidden},               {&ToShape::OutLineHCompound, &out.hidden},
        {&ToShape::Rg1LineVCompound, &out.visibleSmooth}, {&ToShape::Rg1LineHCompound, &out.hiddenSmooth}};
    for (const auto& [set, to] : sets) {
        if (cancelled(cancel)) return false;
        collect((h.*set)(), chordTol, *to);
    }
    return !cancelled(cancel);
}

bool collectOf(HLRBRep_HLRToShape& h, const TopoDS_Shape& of, double chordTol, const Cancel* cancel, HlrProjection& out) {
    using Set = TopoDS_Shape (HLRBRep_HLRToShape::*)(const TopoDS_Shape&);
    using H = HLRBRep_HLRToShape;
    const std::pair<Set, std::vector<ViewCurve>*> sets[] = {
        {static_cast<Set>(&H::VCompound), &out.visible},              {static_cast<Set>(&H::OutLineVCompound), &out.visible},
        {static_cast<Set>(&H::HCompound), &out.hidden},               {static_cast<Set>(&H::OutLineHCompound), &out.hidden},
        {static_cast<Set>(&H::Rg1LineVCompound), &out.visibleSmooth}, {static_cast<Set>(&H::Rg1LineHCompound), &out.hiddenSmooth}};
    for (const auto& [set, to] : sets) {
        if (cancelled(cancel)) return false;
        collect((h.*set)(of), chordTol, *to);
    }
    return !cancelled(cancel);
}

std::mutex g_outlineMu;
std::function<void()> g_outlineHook;

std::atomic<bool> g_exactIsoEdges{true};

std::optional<double> constantV(occ::handle<Geom2d_Curve> pc) {
    while (auto t = occ::down_cast<Geom2d_TrimmedCurve>(pc)) pc = t->BasisCurve();
    if (auto l = occ::down_cast<Geom2d_Line>(pc)) {
        if (std::abs(l->Direction().Y()) > Precision::Angular()) return std::nullopt;
        return l->Location().Y();
    }
    auto sameV = [](auto c) -> std::optional<double> {
        const double v = c->Pole(1).Y();
        for (int i = 2; i <= c->NbPoles(); ++i)
            if (std::abs(c->Pole(i).Y() - v) > Precision::PConfusion()) return std::nullopt;
        return v;
    };
    if (auto b = occ::down_cast<Geom2d_BSplineCurve>(pc)) return sameV(b);
    if (auto b = occ::down_cast<Geom2d_BezierCurve>(pc)) return sameV(b);
    return std::nullopt;
}

bool isConic(const occ::handle<Geom_Curve>& c) {
    const GeomAbs_CurveType t = GeomAdaptor_Curve(c).GetType();
    return t == GeomAbs_Line || t == GeomAbs_Circle || t == GeomAbs_Ellipse || t == GeomAbs_Hyperbola || t == GeomAbs_Parabola;
}

bool hasConicVIso(const occ::handle<Geom_Surface>& s) {
    switch (GeomAdaptor_Surface(s).GetType()) {
        case GeomAbs_SurfaceOfExtrusion:
        case GeomAbs_SurfaceOfRevolution:
        case GeomAbs_Cylinder:
        case GeomAbs_Cone:
        case GeomAbs_Sphere:
        case GeomAbs_Torus:
            return true;
        default:
            return false;
    }
}

bool exactIsoEdge(const TopoDS_Edge& e, const NCollection_List<TopoDS_Shape>& ancestors, const gp_Dir& toViewer) {
    if (BRep_Tool::Degenerated(e) || !BRep_Tool::SameParameter(e) || !BRep_Tool::SameRange(e)) return false;
    TopLoc_Location el;
    double f = 0, l = 0;
    const occ::handle<Geom_Curve> c3 = BRep_Tool::Curve(e, el, f, l);
    if (c3.IsNull() || !(l > f) || isConic(c3)) return false;
    std::vector<TopoDS_Face> faces;
    for (const TopoDS_Shape& a : ancestors) {
        const TopoDS_Face& face = TopoDS::Face(a);
        bool seen = false;
        for (const auto& g : faces) seen = seen || g.IsSame(face);
        if (!seen) faces.push_back(face);
    }
    int iso = -1;
    double v = 0;
    occ::handle<Geom_Conic> conic;
    occ::handle<Geom2d_Curve> isoPc;
    TopLoc_Location isoLoc;
    for (size_t i = 0; i < faces.size(); ++i) {
        if (BRep_Tool::IsClosed(e, faces[i])) return false;
        TopLoc_Location fl;
        occ::handle<Geom_Surface> s = BRep_Tool::Surface(faces[i], fl);
        if (auto t = occ::down_cast<Geom_RectangularTrimmedSurface>(s)) s = t->BasisSurface();
        if (s.IsNull()) return false;
        if (GeomAdaptor_Surface(s).GetType() == GeomAbs_Plane) continue;
        if (iso >= 0 || !hasConicVIso(s)) return false;
        double p = 0, q = 0;
        occ::handle<Geom2d_Curve> pc = BRep_Tool::CurveOnSurface(e, faces[i], p, q);
        const auto cv = pc.IsNull() ? std::nullopt : constantV(pc);
        if (!cv) return false;
        occ::handle<Geom_Curve> c = s->VIso(*cv);
        while (auto t = occ::down_cast<Geom_TrimmedCurve>(c)) c = t->BasisCurve();
        conic = occ::down_cast<Geom_Conic>(c);
        if (conic.IsNull() || (conic->DynamicType() != STANDARD_TYPE(Geom_Circle) && conic->DynamicType() != STANDARD_TYPE(Geom_Ellipse)))
            return false;
        iso = int(i);
        v = *cv;
        isoPc = pc;
        isoLoc = fl;
    }
    if (iso < 0) return false;
    if (!conic->Axis().Direction().Transformed(isoLoc.Transformation()).IsParallel(toViewer, Precision::Angular())) return false;
    const double u0 = isoPc->Value(f).X(), u1 = isoPc->Value(l).X();
    const bool rev = u1 < u0;
    occ::handle<Geom_Curve> isoCurve = conic;
    if (rev) isoCurve = conic->Reversed();
    auto sOf = [&](double u) { return rev ? conic->ReversedParameter(u) : u; };
    const double nf = sOf(u0), nl = sOf(u1);
    if (!(nl > nf)) return false;
    const occ::handle<Geom_Curve> inEdge = occ::down_cast<Geom_Curve>(isoCurve->Transformed((el.Inverted() * isoLoc).Transformation()));
    const double tol = BRep_Tool::Tolerance(e);
    constexpr int CHECK_POINTS = 32;
    for (int k = 0; k <= CHECK_POINTS; ++k) {
        const double t = f + (l - f) * k / CHECK_POINTS;
        if (c3->Value(t).Distance(inEdge->Value(sOf(isoPc->Value(t).X()))) > tol) return false;
    }
    std::vector<occ::handle<Geom2d_Curve>> pcs(faces.size());
    for (size_t i = 0; i < faces.size(); ++i) {
        if (int(i) == iso) {
            pcs[i] = new Geom2d_Line(gp_Pnt2d(sOf(0), v), gp_Dir2d(rev ? -1 : 1, 0));
            continue;
        }
        TopLoc_Location fl;
        const occ::handle<Geom_Surface> s = BRep_Tool::Surface(faces[i], fl);
        const occ::handle<Geom_Curve> inFace = occ::down_cast<Geom_Curve>(isoCurve->Transformed((fl.Inverted() * isoLoc).Transformation()));
        pcs[i] = GeomProjLib::Curve2d(inFace, nf, nl, s);
        if (pcs[i].IsNull()) return false;
        constexpr int PC_POINTS = 8;
        for (int k = 0; k <= PC_POINTS; ++k) {
            const double t = nf + (nl - nf) * k / PC_POINTS;
            const gp_Pnt2d uv = pcs[i]->Value(t);
            if (s->Value(uv.X(), uv.Y()).Distance(inFace->Value(t)) > tol) return false;
        }
    }
    BRep_Builder b;
    b.UpdateEdge(e, inEdge, el, tol);
    for (size_t i = 0; i < faces.size(); ++i) b.UpdateEdge(e, pcs[i], faces[i], tol);
    b.Range(e, nf, nl);
    return true;
}

}

int exactIsoEdges(TopoDS_Shape& shape, const gp_Dir& toViewer) {
    TopTools_IndexedDataMapOfShapeListOfShape edgeFaces;
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, edgeFaces);
    int n = 0;
    for (int i = 1; i <= edgeFaces.Extent(); ++i)
        n += exactIsoEdge(TopoDS::Edge(edgeFaces.FindKey(i)), edgeFaces.FindFromIndex(i), toViewer) ? 1 : 0;
    return n;
}

void setExactIsoEdgesForTest(bool on) { g_exactIsoEdges = on; }

void setOutlineHookForTest(std::function<void()> hook) { g_outlineHook = std::move(hook); }

void ensureSharedStatics() {
    static const bool created = [] {
        (void)BRepLib::Plane();
        return true;
    }();
    (void)created;
}

Result<HlrProjection> hlrProject(const std::vector<std::pair<TopoDS_Shape, gp_Trsf>>& items, const ViewDirection& view,
                                 const HlrParams& params, const Cancel* cancel, size_t selected) {
    ensureSharedStatics();
    HlrProjection out;
    if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
    if (items.empty()) return out;
    const HLRAlgo_Projector projector(viewFrame(view));
    const gp_Dir toViewer = viewFrame(view).Direction();
    std::vector<TopoDS_Shape> scene;
    try {
        for (const auto& [shape, trsf] : items) {
            TopoDS_Shape copy = BRepBuilderAPI_Copy(shape,  false,  false).Shape();
            if (g_exactIsoEdges) exactIsoEdges(copy, toViewer.Transformed(trsf.Inverted()));
            BRepLib::EncodeRegularity(copy, KERNEL_TANGENT_EDGE_ANGLE);
            copy.Move(TopLoc_Location(trsf));
            scene.push_back(copy);
        }
    } catch (const Standard_Failure& e) {
        return Error("KERNEL_HLR_FAILED").with("detail", std::string(e.what()));
    }
    std::string exactFailure;
    try {
        occ::handle<HLRBRep_Algo> algo = new HLRBRep_Algo();
        TopoDS_Compound sel;
        if (selected > 0) {
            BRep_Builder sb;
            sb.MakeCompound(sel);
            for (size_t i = 0; i < selected && i < scene.size(); ++i) sb.Add(sel, scene[i]);
            algo->Add(sel);
            for (size_t i = selected; i < scene.size(); ++i) algo->Add(scene[i]);
        } else {
            for (const auto& s : scene) algo->Add(s);
        }
        algo->Projector(projector);
        {
            const std::lock_guard lk(g_outlineMu);
            if (g_outlineHook) g_outlineHook();
            algo->Update();
        }
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        algo->Hide();
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        HLRBRep_HLRToShape h(algo);
        if (!(selected > 0 ? collectOf(h, sel, params.chordTol, cancel, out) : collectAll(h, params.chordTol, cancel, out)))
            return Error("KERNEL_CANCELLED");
        if (selected == 0) promoteOuterContour(out);
        return out;
    } catch (const Standard_Failure& e) {
        exactFailure = e.what();
    }
    if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
    if (selected > 0) return Error("KERNEL_HLR_FAILED").with("detail", exactFailure);
    out = HlrProjection{};
    try {
        TopoDS_Compound comp;
        BRep_Builder b;
        b.MakeCompound(comp);
        for (const auto& s : scene) b.Add(comp, s);
        IMeshTools_Parameters mp;
        mp.Deflection = params.chordTol;
        mp.Angle = KERNEL_HLR_POLY_ANGLE;
        mp.Relative = false;
        mp.InParallel = false;
        if (!runCancellable(cancel, [&](const Message_ProgressRange& r) { BRepMesh_IncrementalMesh mesh(comp, mp, r); }))
            return Error("KERNEL_CANCELLED");
        occ::handle<HLRBRep_PolyAlgo> algo = new HLRBRep_PolyAlgo();
        algo->Load(comp);
        algo->Projector(projector);
        algo->Update();
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        HLRBRep_PolyHLRToShape h;
        h.Update(algo);
        if (!collectAll(h, params.chordTol, cancel, out)) return Error("KERNEL_CANCELLED");
    } catch (const Standard_Failure& e) {
        return Error("KERNEL_HLR_FAILED").with("detail", std::string(e.what()));
    }
    promoteOuterContour(out);
    out.warnings.push_back(Error("KERNEL_HLR_APPROXIMATE").with("detail", exactFailure));
    return out;
}

}
