// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/kernel.h"
#include "kernel/kernel_face_copy.h"
#include "kernel/kernel_mesh_shell.h"
#include "kernel/kernel_sheet.h"
#include "kernel_occt/occt_kernel.h"
#include "kernel_occt/module_key.h"
#include "kernel_occt/occt_shell_check.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_hlr_select.h"
#include "kernel/kernel_forming.h"
#include "kernel/kernel_helix.h"
#include "kernel/kernel_ray.h"
#include "kernel/kernel_mass.h"
#include "kernel/algorithms.h"
#include "kernel/exchange.h"
#include "kernel/healing.h"
#include "kernel/kernel_info.h"
#include "kernel/origins.h"
#include "kernel/tessellation.h"
#include "kernel/tolerances.h"
#include "base_error/log.h"
#include "kernel_occt/occt_build.h"
#include "kernel_occt/occt_develop.h"
#include "kernel_occt/occt_face_blend.h"
#include "kernel_occt/occt_section_blend.h"
#include "kernel_occt/occt_knurl.h"
#include "kernel_occt/occt_brep.h"
#include "kernel_occt/occt_hlr.h"
#include "kernel_occt/occt_convert.h"
#include "kernel_occt/occt_ops.h"

#include "base_ids/ids.h"
#include "base_geom/spline.h"
#include <cstdio>
#include "base_geom/tolerance.h"
#include "base_geom/geom2.h"

#include <BinTools.hxx>
#include <BRepAdaptor_CompCurve.hxx>
#include <BRepFill_TypeOfContact.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GeomAPI_PointsToBSpline.hxx>
#include <TColgp_HArray1OfPnt.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_BooleanOperation.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Defeaturing.hxx>
#include <Message_ProgressIndicator.hxx>
#include <BRepAlgoAPI_Section.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <Geom_SurfaceOfRevolution.hxx>
#include <Geom_SurfaceOfLinearExtrusion.hxx>
#include <BRepBuilderAPI_NurbsConvert.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepExtrema_ExtPC.hxx>
#include <BRepTopAdaptor_FClass2d.hxx>
#include <ElSLib.hxx>
#include <BRepAlgoAPI_Splitter.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepGProp.hxx>
#include <BRepGProp_Domain.hxx>
#include <BRepGProp_Face.hxx>
#include <BRepGProp_Sinert.hxx>
#include <BRepGProp_Vinert.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BOPAlgo_ArgumentAnalyzer.hxx>
#include <BOPAlgo_CheckResult.hxx>
#include <BOPAlgo_Options.hxx>
#include <BRepOffsetAPI_DraftAngle.hxx>
#include <BRepOffsetAPI_MakeOffsetShape.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepLProp_SLProps.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <ShapeFix_Shape.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <gp_Dir2d.hxx>
#include <gp_Pnt2d.hxx>
#include <Geom2d_Line.hxx>
#include <Geom_ConicalSurface.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <BRepLib.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRepTools.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <gp_GTrsf.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <BRepTopAdaptor_FClass2d.hxx>
#include <BRep_Builder.hxx>
#include <ShapeFix_Solid.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRep_Tool.hxx>
#include <Geom_Surface.hxx>
#include <TopLoc_Location.hxx>
#include <Bnd_Box.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <GeomConvert.hxx>
#include <GeomConvert_ApproxCurve.hxx>
#include <GeomConvert_CompCurveToBSplineCurve.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <TColStd_Array1OfReal.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <GProp_GProps.hxx>
#include <OSD_Parallel.hxx>
#include <GeomAPI_ProjectPointOnSurf.hxx>
#include <GeomLProp_SLProps.hxx>
#include <Geom_RectangularTrimmedSurface.hxx>
#include <GeomAdaptor_Surface.hxx>
#include <BRepTools_ReShape.hxx>
#include <GeomConvert_SurfToAnaSurf.hxx>
#include <IMeshTools_Parameters.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <Precision.hxx>
#include <gp_Lin.hxx>
#include <NCollection_IndexedMap.hxx>
#include <NCollection_List.hxx>
#include <atomic>
#include <thread>
#include <OSD.hxx>
#include <OSD_ThreadPool.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <Poly_Triangulation.hxx>
#include <Standard_ErrorHandler.hxx>
#include <Standard_Failure.hxx>
#include <Standard_Version.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_MapOfShape.hxx>
#include <BRepTools_History.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Iterator.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <gp_Circ.hxx>
#include <gp_Elips.hxx>
#include <gp_Pln.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <complex>
#include <stdexcept>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <sstream>
#include <memory>
#include <mutex>
#include <tuple>
#include <cstdlib>
#include <optional>
#include <set>
#include <type_traits>

namespace construe::kernel {

namespace {

bool sharesSurfaceAcrossEdge(const TopoDS_Shape& s) {
    TopTools_IndexedDataMapOfShapeListOfShape ef;
    TopExp::MapShapesAndAncestors(s, TopAbs_EDGE, TopAbs_FACE, ef);
    for (int i = 1; i <= ef.Extent(); ++i) {
        const auto& fs = ef.FindFromIndex(i);
        if (fs.Extent() != 2) continue;
        const TopoDS_Face& a = TopoDS::Face(fs.First());
        const TopoDS_Face& b = TopoDS::Face(fs.Last());
        if (a.IsSame(b)) continue;
        TopLoc_Location la, lb;
        if (BRep_Tool::Surface(a, la) == BRep_Tool::Surface(b, lb) && la.IsEqual(lb)) return true;
    }
    return false;
}

using ShapeMap = occt::ShapeIndexMap;
using ShapeList = NCollection_List<TopoDS_Shape>;

using occt::CancelIndicator;
using occt::fromDir;
using occt::fromPnt;
using occt::toDir;
using occt::toPnt;
using occt::toVec;

struct ShapeMemo {
    std::mutex mu;
    std::vector<std::pair<double, Point3>> faceProps;
    std::optional<MassProperties> mass;
    std::optional<MassProperties> volume;
    std::optional<ValidityReport> validity;
    std::optional<BBox3> bbox;
    std::vector<Bnd_Box> faceBoxes;
    struct PlanarFace {
        gp_Pln plane;
        std::unique_ptr<BRepTopAdaptor_FClass2d> classifier;
        std::mutex mu;
        std::vector<std::pair<Bnd_Box, TopoDS_Edge>> edges;
    };
    std::vector<std::shared_ptr<PlanarFace>> planarFaces;
    std::shared_ptr<const CanonicalTopology> topology;
};

struct OcctShape final : ShapeData {
    TopoDS_Shape shape;
    std::vector<TopoDS_Shape> solids;
    std::vector<TopoDS_Shape> sheets;
    ShapeMap faces, edges, vertices;
    std::vector<std::vector<int>> edgeFaces;
    std::vector<std::vector<int>> vertexFaces, vertexEdges;
    std::vector<std::pair<int, int>> edgeVerts;
    std::unique_ptr<ShapeMemo> memo = std::make_unique<ShapeMemo>();
};

std::shared_ptr<OcctShape> makeShapeData(const std::vector<TopoDS_Shape>& solids, const std::vector<TopoDS_Shape>& sheets = {}) {
    auto d = std::make_shared<OcctShape>();
    TopoDS_Compound comp;
    BRep_Builder b;
    b.MakeCompound(comp);
    for (const auto& s : solids) b.Add(comp, s);
    for (const auto& s : sheets) b.Add(comp, s);
    d->shape = comp;
    d->solids = solids;
    d->sheets = sheets;
    for (TopExp_Explorer ex(comp, TopAbs_FACE); ex.More(); ex.Next()) d->faces.Add(ex.Current());
    for (TopExp_Explorer ex(comp, TopAbs_EDGE); ex.More(); ex.Next())
        if (!BRep_Tool::Degenerated(TopoDS::Edge(ex.Current()))) d->edges.Add(ex.Current());
    for (TopExp_Explorer ex(comp, TopAbs_VERTEX); ex.More(); ex.Next()) d->vertices.Add(ex.Current());
    d->edgeFaces.assign(d->edges.Extent(), {});
    d->vertexFaces.assign(d->vertices.Extent(), {});
    d->vertexEdges.assign(d->vertices.Extent(), {});
    d->edgeVerts.assign(d->edges.Extent(), {0, 0});
    for (int f = 1; f <= d->faces.Extent(); ++f) {
        for (TopExp_Explorer ex(d->faces(f), TopAbs_EDGE); ex.More(); ex.Next()) {
            const int e = d->edges.FindIndex(ex.Current());
            if (e > 0) d->edgeFaces[e - 1].push_back(f - 1);
        }
        std::set<int> vs;
        for (TopExp_Explorer ex(d->faces(f), TopAbs_VERTEX); ex.More(); ex.Next()) vs.insert(d->vertices.FindIndex(ex.Current()));
        for (int v : vs)
            if (v > 0) d->vertexFaces[v - 1].push_back(f - 1);
    }
    for (int e = 1; e <= d->edges.Extent(); ++e) {
        TopoDS_Vertex v1, v2;
        TopExp::Vertices(TopoDS::Edge(d->edges(e)), v1, v2);
        const int i1 = d->vertices.FindIndex(v1) - 1, i2 = d->vertices.FindIndex(v2) - 1;
        d->edgeVerts[e - 1] = {std::min(i1, i2), std::max(i1, i2)};
        for (int v : {i1, i2}) {
            auto& lst = d->vertexEdges[v];
            if (std::find(lst.begin(), lst.end(), e - 1) == lst.end()) lst.push_back(e - 1);
        }
    }
    for (auto& l : d->vertexFaces) std::sort(l.begin(), l.end());
    for (auto& l : d->vertexEdges) std::sort(l.begin(), l.end());
    return d;
}

constexpr double KERNEL_SHELL_VOLUME_RTOL = 1e-9;

std::vector<TopoDS_Shape> solidsOf(const TopoDS_Shape& s) {
    std::vector<TopoDS_Shape> out;
    for (TopExp_Explorer ex(s, TopAbs_SOLID); ex.More(); ex.Next()) out.push_back(ex.Current());
    return out;
}

std::vector<TopoDS_Shape> sheetsOf(const TopoDS_Shape& s) {
    std::vector<TopoDS_Shape> out;
    for (TopExp_Explorer ex(s, TopAbs_SHELL, TopAbs_SOLID); ex.More(); ex.Next()) out.push_back(ex.Current());
    BRep_Builder b;
    for (TopExp_Explorer ex(s, TopAbs_FACE, TopAbs_SHELL); ex.More(); ex.Next()) {
        TopoDS_Shell sh;
        b.MakeShell(sh);
        b.Add(sh, ex.Current());
        out.push_back(sh);
    }
    return out;
}

std::shared_ptr<OcctShape> makeBodyData(const TopoDS_Shape& s) { return makeShapeData(solidsOf(s), sheetsOf(s)); }

const OcctShape& D(const Shape& s) {
    const auto* d = dynamic_cast<const OcctShape*>(s.data());
    if (!d) throw std::invalid_argument(s.null() ? "kernel: null shape" : "kernel: shape of another kernel");
    return *d;
}

Shape wrap(std::shared_ptr<OcctShape> d) { return Shape(std::move(d)); }

void shareMeasures(const OcctShape& from, OcctShape& to) {
    std::lock_guard lk(from.memo->mu);
    const ShapeMemo& m = *from.memo;
    ShapeMemo& t = *to.memo;
    t.faceProps = m.faceProps;
    t.mass = m.mass;
    t.volume = m.volume;
    t.validity = m.validity;
    t.bbox = m.bbox;
    t.faceBoxes = m.faceBoxes;
    t.topology = m.topology;
}

Error kerr(const char* code) { return Error(code); }

Handle(Geom_BSplineCurve) splineCurve3(const Segment3& s) {
    const int n = static_cast<int>(s.poles.size());
    TColgp_Array1OfPnt P(1, n);
    TColStd_Array1OfReal W(1, n);
    for (int i = 0; i < n; ++i) {
        P.SetValue(i + 1, toPnt(s.poles[static_cast<size_t>(i)]));
        W.SetValue(i + 1, s.weights.empty() ? 1.0 : s.weights[static_cast<size_t>(i)]);
    }
    const int k = static_cast<int>(s.knots.size());
    TColStd_Array1OfReal K(1, k);
    TColStd_Array1OfInteger M(1, k);
    for (int i = 0; i < k; ++i) {
        K.SetValue(i + 1, s.knots[static_cast<size_t>(i)]);
        M.SetValue(i + 1, s.mults[static_cast<size_t>(i)]);
    }
    return new Geom_BSplineCurve(P, W, K, M, s.degree);
}

std::vector<Point3> splineSamples(const Segment3& s, const Plane& pl) {
    spline::Curve c;
    c.degree = s.degree;
    for (const auto& q : s.poles) c.poles.push_back(pl.toLocal(q));
    c.weights = s.weights;
    c.knots = s.knots;
    c.mults = s.mults;
    std::vector<Point3> out;
    if (!spline::validate(c).empty()) return out;
    const spline::Flat f = spline::expand(c);
    for (double t : spline::flattenParams(f, KERNEL_SPLINE_CHECK_TOL)) out.push_back(pl.toWorld(spline::eval(f, t)));
    return out;
}

struct BuiltFace {
    TopoDS_Face face;
    std::vector<std::pair<TopoDS_Shape, SegmentId>> edgeIds;
};

Result<BuiltFace> buildFace(const Profile& p) {
    BuiltFace bf;
    const gp_Ax3 ax(toPnt(p.plane.origin), toDir(p.plane.normal), toDir(p.plane.x));
    auto makeWire = [&](const Loop3& loop) -> Result<TopoDS_Wire> {
        BRepBuilderAPI_MakeWire mw;
        const size_t n = loop.segments.size();
        if (n == 1 && loop.segments[0].kind == Segment3::Kind::Ellipse) {
            const auto& s = loop.segments[0];
            BRepBuilderAPI_MakeEdge me(occt::segmentEllipse(s, p.plane));
            if (!me.IsDone()) return kerr("KERNEL_OPERATION_FAILED");
            TopoDS_Edge e = me.Edge();
            if (s.reversed) e.Reverse();
            bf.edgeIds.push_back({e, s.id});
            mw.Add(e);
            return mw.Wire();
        }
        if (n == 1 && loop.segments[0].kind == Segment3::Kind::Circle) {
            const auto& s = loop.segments[0];
            TopoDS_Edge e = BRepBuilderAPI_MakeEdge(occt::segmentCircle(s, p.plane)).Edge();
            if (s.reversed) e.Reverse();
            bf.edgeIds.push_back({e, s.id});
            mw.Add(e);
            return mw.Wire();
        }
        auto from = [&](const Segment3& s) {
            const Point3& a = s.kind == Segment3::Kind::Line ? s.p1 : s.kind == Segment3::Kind::Spline ? s.poles.front() : s.start;
            const Point3& b = s.kind == Segment3::Kind::Line ? s.p2 : s.kind == Segment3::Kind::Spline ? s.poles.back() : s.end;
            return s.reversed ? b : a;
        };
        auto to = [&](const Segment3& s) {
            const Point3& a = s.kind == Segment3::Kind::Line ? s.p1 : s.kind == Segment3::Kind::Spline ? s.poles.front() : s.start;
            const Point3& b = s.kind == Segment3::Kind::Line ? s.p2 : s.kind == Segment3::Kind::Spline ? s.poles.back() : s.end;
            return s.reversed ? a : b;
        };
        std::vector<TopoDS_Vertex> nodes(n);
        for (size_t i = 0; i < n; ++i) {
            const Segment3& a = loop.segments[i];
            const Segment3& b = loop.segments[(i + 1) % n];
            const bool aArc = a.kind == Segment3::Kind::Arc || a.kind == Segment3::Kind::EllipseArc || a.kind == Segment3::Kind::Spline;
            const bool bArc = b.kind == Segment3::Kind::Arc || b.kind == Segment3::Kind::EllipseArc || b.kind == Segment3::Kind::Spline;
            Point3 q;
            if (aArc && bArc) q = (to(a) + from(b)) / 2;
            else if (aArc) q = to(a);
            else if (bArc) q = from(b);
            else q = (to(a) + from(b)) / 2;
            nodes[i] = BRepBuilderAPI_MakeVertex(toPnt(q)).Vertex();
        }
        for (size_t i = 0; i < n; ++i) {
            const Segment3& s = loop.segments[i];
            const TopoDS_Vertex& vFrom = nodes[(i + n - 1) % n];
            const TopoDS_Vertex& vTo = nodes[i];
            TopoDS_Edge e;
            if (s.kind == Segment3::Kind::Line) {
                BRepBuilderAPI_MakeEdge me(vFrom, vTo);
                if (!me.IsDone()) return kerr("KERNEL_OPERATION_FAILED");
                e = me.Edge();
                bf.edgeIds.push_back({e, s.id});
            } else if (s.kind == Segment3::Kind::Spline) {
                const TopoDS_Vertex& vs = s.reversed ? vTo : vFrom;
                const TopoDS_Vertex& ve = s.reversed ? vFrom : vTo;
                BRepBuilderAPI_MakeEdge me(splineCurve3(s), vs, ve);
                if (!me.IsDone()) return kerr("KERNEL_OPERATION_FAILED");
                e = me.Edge();
                bf.edgeIds.push_back({e, s.id});
                if (s.reversed) e.Reverse();
            } else if (s.kind == Segment3::Kind::EllipseArc) {
                const gp_Elips el = occt::segmentEllipse(s, p.plane);
                const TopoDS_Vertex& vs = s.reversed ? vTo : vFrom;
                const TopoDS_Vertex& ve = s.reversed ? vFrom : vTo;
                BRepBuilderAPI_MakeEdge me(el, vs, ve);
                if (!me.IsDone()) return kerr("KERNEL_OPERATION_FAILED");
                e = me.Edge();
                bf.edgeIds.push_back({e, s.id});
                if (s.reversed) e.Reverse();
            } else {
                const gp_Circ c = occt::segmentCircle(s, p.plane);
                const TopoDS_Vertex& vs = s.reversed ? vTo : vFrom;
                const TopoDS_Vertex& ve = s.reversed ? vFrom : vTo;
                BRepBuilderAPI_MakeEdge me(c, vs, ve);
                if (!me.IsDone()) return kerr("KERNEL_OPERATION_FAILED");
                e = me.Edge();
                bf.edgeIds.push_back({e, s.id});
                if (s.reversed) e.Reverse();
            }
            mw.Add(e);
        }
        if (!mw.IsDone()) return kerr("KERNEL_OPERATION_FAILED");
        return mw.Wire();
    };
    auto outer = makeWire(p.outer);
    if (!outer) return outer.error();
    BRepBuilderAPI_MakeFace mf(gp_Pln(ax), *outer, true);
    for (const auto& h : p.holes) {
        auto w = makeWire(h);
        if (!w) return w.error();
        mf.Add(*w);
    }
    if (!mf.IsDone()) return kerr("KERNEL_OPERATION_FAILED");
    bf.face = mf.Face();
    if (!BRepCheck_Analyzer(bf.face).IsValid()) return kerr("KERNEL_OPERATION_FAILED");
    return bf;
}

constexpr double SWEEP_CAP_TOL = 1e-6;
bool capPlane(const Vec3& c, const Vec3& m, const Vec3& fn, const Vec3& dir) {
    return std::abs(c.dot(m)) <= SWEEP_CAP_TOL && std::abs(std::abs(fn.dot(dir)) - 1) <= SWEEP_CAP_TOL;
}

void tagProfileSides(BRepBuilderAPI_MakeShape& b, const OcctShape& sd, const std::vector<std::pair<TopoDS_Shape, SegmentId>>& edgeIds,
                     History& h) {
    for (const auto& [e, id] : edgeIds)
        for (const TopoDS_Shape& g : b.Generated(e)) {
            if (g.ShapeType() != TopAbs_FACE) continue;
            const int fi = sd.faces.FindIndex(g);
            if (fi <= 0) continue;
            Origin o;
            o.kind = Origin::Kind::Profile;
            o.role = ProfileRole::Side;
            o.segment = id;
            h.faceOrigins[fi - 1].push_back(o);
        }
}

void tagProfileCap(const OcctShape& sd, const TopoDS_Shape& sh, ProfileRole role, History& h) {
    const int fi = sh.IsNull() ? 0 : sd.faces.FindIndex(sh);
    if (fi <= 0) return;
    Origin o;
    o.kind = Origin::Kind::Profile;
    o.role = role;
    h.faceOrigins[fi - 1].push_back(o);
}

template <class Builder>
void tagProfileFaces(Builder& b, const OcctShape& sd, const std::vector<std::pair<TopoDS_Shape, SegmentId>>& edgeIds, History& h) {
    tagProfileSides(b, sd, edgeIds, h);
    tagProfileCap(sd, b.FirstShape(), ProfileRole::CapStart, h);
    tagProfileCap(sd, b.LastShape(), ProfileRole::CapEnd, h);
}

void tagSideByMidpoint(const TopoDS_Face& face, const std::vector<std::pair<TopoDS_Shape, SegmentId>>& edgeIds, std::vector<Origin>& out) {
    for (const auto& [e, id] : edgeIds) {
        BRepAdaptor_Curve c(TopoDS::Edge(e));
        const gp_Pnt mid = c.Value((c.FirstParameter() + c.LastParameter()) / 2);
        BRepExtrema_DistShapeShape dist(BRepBuilderAPI_MakeVertex(mid).Vertex(), face);
        if (dist.IsDone() && dist.Value() <= KERNEL_PROFILE_GAP_TOL) {
            Origin x;
            x.role = ProfileRole::Side;
            x.segment = id;
            out.push_back(x);
        }
    }
}

constexpr int KERNEL_PARALLEL_MIN_FACES = 8;
constexpr double SWEEP_SMOOTH_JOINT_ANGLE = 15 * 3.14159265358979323846 / 180;

gp_Pnt roughBaryCenter(const TopoDS_Shape& s) {
    gp_XYZ xyz(0, 0, 0);
    int n = 0;
    for (TopExp_Explorer ex(s, TopAbs_VERTEX); ex.More(); ex.Next(), ++n) xyz += BRep_Tool::Pnt(TopoDS::Vertex(ex.Current())).XYZ();
    if (n > 0) xyz /= n;
    return gp_Pnt(xyz);
}

struct FaceItem {
    TopoDS_Face face;
    gp_Pnt loc;
};

bool needsNurbsIntegration(const TopoDS_Face& f) {
    TopLoc_Location l;
    const Handle(Geom_Surface) s = BRep_Tool::Surface(f, l);
    if (s.IsNull()) return false;
    Handle(Geom_Curve) basis;
    if (auto e = Handle(Geom_SurfaceOfLinearExtrusion)::DownCast(s)) basis = e->BasisCurve();
    else if (auto r = Handle(Geom_SurfaceOfRevolution)::DownCast(s)) basis = r->BasisCurve();
    while (auto t = Handle(Geom_TrimmedCurve)::DownCast(basis)) basis = t->BasisCurve();
    const auto b = Handle(Geom_BSplineCurve)::DownCast(basis);
    if (b.IsNull()) return false;
    if (b->IsRational()) return true;
    for (int i = 2; i < b->NbKnots(); ++i)
        if (b->Multiplicity(i) >= b->Degree()) return true;
    return false;
}

TopoDS_Face integrationFace(const TopoDS_Face& f) {
    if (!needsNurbsIntegration(f)) return f;
    try {
        BRepBuilderAPI_NurbsConvert nc(f, true);
        if (nc.IsDone() && nc.Shape().ShapeType() == TopAbs_FACE) return TopoDS::Face(nc.Shape());
    } catch (const Standard_Failure&) {
    }
    return f;
}
template <class Fn>
void forFaces(int n, const Fn& fn) {
    const int k = std::min(n, occtThreads());
    if (n < KERNEL_PARALLEL_MIN_FACES || k <= 1) {
        for (int i = 0; i < n; ++i) fn(i);
        return;
    }
    OSD_ThreadPool::Launcher launcher(*OSD_ThreadPool::DefaultPool(), k);
    launcher.Perform(0, n, [&fn](int, int i) { fn(i); });
}

template <class Inert>
std::optional<GProp_GProps> integrateFaces(const std::vector<FaceItem>& items, const gp_Pnt& origin, double eps = 1e-10) {
    for (const auto& it : items) {
        TopLoc_Location l;
        if (it.face.NbChildren() == 0 || BRep_Tool::Surface(it.face, l).IsNull()) return std::nullopt;
    }
    std::vector<GProp_GProps> parts(items.size());
    forFaces(int(items.size()), [&](int i) {
        BRepGProp_Face bf;
        BRepGProp_Domain bd;
        const TopoDS_Face face = integrationFace(items[size_t(i)].face);
        bf.Load(face);
        bd.Init(face);
        Inert g;
        g.SetLocation(items[size_t(i)].loc);
        if (eps < 1) g.Perform(bf, bd, eps);
        else g.Perform(bf, bd);
        parts[size_t(i)] = g;
    });
    GProp_GProps out(origin);
    for (const auto& p : parts) out.Add(p);
    return out;
}

gp_Pnt propsOrigin(const TopoDS_Shape& s) {
    gp_Pnt p(0, 0, 0);
    p.Transform(s.Location());
    return p;
}

GProp_GProps volumeProps(const TopoDS_Shape& s, double eps = 1e-10) {
    std::vector<FaceItem> items;
    for (TopExp_Explorer sh(s, TopAbs_SHELL); sh.More(); sh.Next()) {
        if (!BRep_Tool::IsClosed(sh.Current())) continue;
        const gp_Pnt loc = roughBaryCenter(sh.Current());
        for (TopExp_Explorer f(sh.Current(), TopAbs_FACE); f.More(); f.Next()) {
            const auto o = f.Current().Orientation();
            if (o == TopAbs_FORWARD || o == TopAbs_REVERSED) items.push_back({TopoDS::Face(f.Current()), loc});
        }
    }
    if (auto g = integrateFaces<BRepGProp_Vinert>(items, propsOrigin(s), eps)) return *g;
    GProp_GProps g;
    if (eps < 1) BRepGProp::VolumeProperties(s, g, eps, true);
    else BRepGProp::VolumeProperties(s, g, true);
    return g;
}

GProp_GProps surfaceProps(const TopoDS_Shape& s) {
    std::vector<FaceItem> items;
    const gp_Pnt loc = roughBaryCenter(s);
    for (TopExp_Explorer f(s, TopAbs_FACE); f.More(); f.Next()) items.push_back({TopoDS::Face(f.Current()), loc});
    if (auto g = integrateFaces<BRepGProp_Sinert>(items, propsOrigin(s))) return *g;
    GProp_GProps g;
    BRepGProp::SurfaceProperties(s, g, 1e-10);
    return g;
}

const std::vector<std::pair<double, Point3>>& faceProps(const OcctShape& d) {
    std::lock_guard lk(d.memo->mu);
    auto& fp = d.memo->faceProps;
    const int n = d.faces.Extent();
    if (n == 0 || !fp.empty()) return fp;
    std::vector<std::pair<double, Point3>> out(static_cast<size_t>(n));
    forFaces(n, [&](int i) {
        GProp_GProps g;
        BRepGProp::SurfaceProperties(integrationFace(TopoDS::Face(d.faces(i + 1))), g, 1e-10);
        out[size_t(i)] = {g.Mass(), fromPnt(g.CentreOfMass())};
    });
    fp = std::move(out);
    return fp;
}

double maxTolerance(const TopoDS_Shape& s) {
    double t = 0;
    for (TopExp_Explorer ex(s, TopAbs_VERTEX); ex.More(); ex.Next()) t = std::max(t, BRep_Tool::Tolerance(TopoDS::Vertex(ex.Current())));
    for (TopExp_Explorer ex(s, TopAbs_EDGE); ex.More(); ex.Next()) t = std::max(t, BRep_Tool::Tolerance(TopoDS::Edge(ex.Current())));
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) t = std::max(t, BRep_Tool::Tolerance(TopoDS::Face(ex.Current())));
    return t;
}

bool cavityShellsValid(const TopoDS_Shape& solid) {
    std::vector<TopoDS_Shape> shells;
    for (TopExp_Explorer sh(solid, TopAbs_SHELL); sh.More(); sh.Next()) shells.push_back(sh.Current());
    if (shells.size() < 2) return true;
    int outer = 0;
    for (const auto& sh : shells) {
        const double v = volumeProps(sh, 1.0).Mass();
        if (v > 0) ++outer;
        else if (!(v < 0)) return false;
    }
    if (outer != 1) return false;
    try {
        for (size_t i = 0; i < shells.size(); ++i)
            for (size_t j = i + 1; j < shells.size(); ++j) {
                BRepExtrema_DistShapeShape dd(shells[i], shells[j]);
                if (!dd.IsDone()) return false;
                if (dd.Value() <= std::max(maxTolerance(shells[i]), maxTolerance(shells[j])) + KERNEL_DISTANCE_TOL) return false;
            }
    } catch (const Standard_Failure&) {
        return false;
    }
    return true;
}

class OcctSurfaceEvaluator final : public GeometryEvaluator {
public:
    explicit OcctSurfaceEvaluator(const TopoDS_Face& f) : surf_(f, false) {
        dim = 2;
        double u0 = 0, u1 = 0, v0 = 0, v1 = 0;
        BRepTools::UVBounds(f, u0, u1, v0, v1);
        lo = {u0, v0}, hi = {u1, v1};
        orient = f.Orientation() == TopAbs_REVERSED ? -1.0 : 1.0;
    }
    bool eval(const double* prm, Point3& p, std::array<Vec3, 2>& d1, std::array<Vec3, 3>& d2) const override {
        std::lock_guard<std::mutex> lock(m_);
        try {
            gp_Pnt P;
            gp_Vec du, dv, duu, dvv, duv;
            surf_.D2(prm[0], prm[1], P, du, dv, duu, dvv, duv);
            p = fromPnt(P), d1 = {toV(du), toV(dv)}, d2 = {toV(duu), toV(duv), toV(dvv)};
        } catch (const Standard_Failure&) {
            return false;
        }
        return p.allFinite() && d1[0].allFinite() && d1[1].allFinite();
    }
    bool nearest(const Point3& q, double* prm) const override { return nearestParameters(*this, q, prm); }

private:
    static Vec3 toV(const gp_Vec& v) { return {v.X(), v.Y(), v.Z()}; }
    BRepAdaptor_Surface surf_;
    mutable std::mutex m_;
};

class OcctCurveEvaluator final : public GeometryEvaluator {
public:
    explicit OcctCurveEvaluator(std::unique_ptr<Adaptor3d_Curve> c) : c_(std::move(c)) {
        dim = 1;
        lo = {c_->FirstParameter(), 0}, hi = {c_->LastParameter(), 0};
        orient = 1;
    }
    bool eval(const double* prm, Point3& p, std::array<Vec3, 2>& d1, std::array<Vec3, 3>& d2) const override {
        std::lock_guard<std::mutex> lock(m_);
        try {
            gp_Pnt P;
            gp_Vec v1, v2;
            c_->D2(prm[0], P, v1, v2);
            p = fromPnt(P), d1 = {Vec3(v1.X(), v1.Y(), v1.Z()), Vec3::Zero()};
            d2 = {Vec3(v2.X(), v2.Y(), v2.Z()), Vec3::Zero(), Vec3::Zero()};
        } catch (const Standard_Failure&) {
            return false;
        }
        return p.allFinite() && d1[0].allFinite();
    }
    bool nearest(const Point3& q, double* prm) const override { return nearestParameters(*this, q, prm); }

private:
    std::unique_ptr<Adaptor3d_Curve> c_;
    mutable std::mutex m_;
};

std::shared_ptr<OcctShape> topologyCopy(const Shape& body) {
    std::shared_ptr<OcctShape> c;
    try {
        BRepBuilderAPI_Copy copier(D(body).shape, false, false);
        if (copier.IsDone()) c = makeBodyData(copier.Shape());
    } catch (const Standard_Failure&) {
        c.reset();
    }
    if (c && c->faces.Extent() != D(body).faces.Extent()) c.reset();
    return c;
}

struct EdgeMoments {
    double length = 0;
    gp_XYZ moment{0, 0, 0};
};

EdgeMoments edgeMoments(const TopoDS_Edge& edge) {
    static constexpr double X[8] = {0.991455371120812639, 0.949107912342758525, 0.864864423359769073, 0.741531185599394440,
                                    0.586087235467691130, 0.405845151377397167, 0.207784955007898468, 0.0};
    static constexpr double WK[8] = {0.022935322010529225, 0.063092092629978553, 0.104790010322250184, 0.140653259715525919,
                                     0.169004726639267903, 0.190350578064785410, 0.204432940075298892, 0.209482141084727828};
    static constexpr double WG[4] = {0.129484966168869693, 0.279705391489276668, 0.381830050505118945, 0.417959183673469388};
    EdgeMoments out;
    if (BRep_Tool::Degenerated(edge)) return out;
    const BRepAdaptor_Curve c(edge);
    if (c.GetType() == GeomAbs_Line || c.GetType() == GeomAbs_Circle) {
        GProp_GProps g;
        BRepGProp::LinearProperties(edge, g);
        out.length = g.Mass();
        out.moment = g.CentreOfMass().XYZ() * g.Mass();
        return out;
    }
    struct Piece {
        double len = 0, gauss = 0;
        gp_XYZ moment{0, 0, 0}, gaussMoment{0, 0, 0};
    };
    auto piece = [&](double a, double b) {
        Piece r;
        const double h = (b - a) / 2, m = (a + b) / 2;
        for (int k = 0; k < 8; ++k)
            for (const double sgn : {-1.0, 1.0}) {
                if (k == 7 && sgn > 0) continue;
                gp_Pnt p;
                gp_Vec d;
                c.D1(m + sgn * X[k] * h, p, d);
                const double speed = d.Magnitude() * h;
                r.len += WK[k] * speed;
                r.moment += p.XYZ() * (WK[k] * speed);
                if (k % 2 == 1) {
                    r.gauss += WG[k / 2] * speed;
                    r.gaussMoment += p.XYZ() * (WG[k / 2] * speed);
                }
            }
        return r;
    };
    const int n = c.NbIntervals(GeomAbs_C1);
    TColStd_Array1OfReal T(1, n + 1);
    c.Intervals(T, GeomAbs_C1);
    double estimate = 0, size = 0;
    for (int i = 1; i <= n; ++i) estimate += piece(T(i), T(i + 1)).len;
    for (int i = 1; i <= n + 1; ++i) size = std::max(size, c.Value(T(i)).XYZ().Modulus());
    const double tol = KERNEL_MASSPROP_REL * std::max(estimate, 1e-300);
    std::function<void(double, double, const Piece&, int)> add = [&](double a, double b, const Piece& r, int depth) {
        const bool fine = std::abs(r.len - r.gauss) <= tol * (b - a) / (T(n + 1) - T(1)) &&
                          (r.moment - r.gaussMoment).Modulus() <= tol * std::max(size, 1.0) * (b - a) / (T(n + 1) - T(1));
        if (fine || depth >= 40) {
            out.length += r.len;
            out.moment += r.moment;
            return;
        }
        const double m = (a + b) / 2;
        add(a, m, piece(a, m), depth + 1);
        add(m, b, piece(m, b), depth + 1);
    };
    for (int i = 1; i <= n; ++i) add(T(i), T(i + 1), piece(T(i), T(i + 1)), 0);
    return out;
}

class OcctKernel final : public Kernel, public KernelHlrSelect, public KernelFaceCopy, public KernelHelix, public KernelMeshShell, public KernelSheet,
                         public KernelRay, public KernelForming {
public:
    explicit OcctKernel(const kernel_occt::StepExchange& exchange) : exchange_(exchange) {
        occt::ensureSharedStatics();
        BOPAlgo_Options::SetParallelMode(occtParallel());
    }

    Result<HlrProjection> hiddenLineProjection(const std::vector<PlacedShape>& items, const ViewDirection& view, const HlrParams& params,
                                               const Cancel* cancel) const override {
        auto occ = hlrInputs(items, view, params);
        if (!occ) return occ.error();
        return occt::hlrProject(*occ, view, params, cancel);
    }

    Result<HlrProjection> hiddenLineProjectionOf(const std::vector<PlacedShape>& items, const std::vector<int>& selected,
                                                 const ViewDirection& view, const HlrParams& params, const Cancel* cancel) const override {
        std::vector<PlacedShape> chosen, rest;
        size_t next = 0;
        for (size_t i = 0; i < items.size(); ++i) {
            const bool sel = next < selected.size() && size_t(selected[next]) == i;
            if (sel) ++next;
            (sel ? chosen : rest).push_back(items[i]);
        }
        auto first = hlrInputs(chosen, view, params);
        if (!first) return first.error();
        auto others = hlrInputs(rest, view, params);
        if (!others) return others.error();
        if (first->empty()) return HlrProjection{};
        const size_t n = first->size();
        first->insert(first->end(), others->begin(), others->end());
        return occt::hlrProject(*first, view, params, cancel, n);
    }

    static Result<std::vector<std::pair<TopoDS_Shape, gp_Trsf>>> hlrInputs(const std::vector<PlacedShape>& items, const ViewDirection& view,
                                                                         const HlrParams& params) {
        auto finite = [](const Vec3& v) { return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z()); };
        const Vec3 &n = view.toViewer, &u = view.up;
        if (!finite(n) || !finite(u) || !occt::isUnit(n) || !occt::isUnit(u) || std::abs(n.dot(u)) > 1e-9)
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("view"));
        if (!std::isfinite(params.chordTol) || params.chordTol < KERNEL_MIN_CHORD || params.chordTol > KERNEL_MAX_CHORD)
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("chordTol"));
        std::vector<std::pair<TopoDS_Shape, gp_Trsf>> occ;
        for (const auto& it : items) {
            const auto& r = it.motion.r;
            Eigen::Matrix3d R;
            R << r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8];
            if (!R.allFinite() || !finite(it.motion.t) || ((R.transpose() * R) - Eigen::Matrix3d::Identity()).cwiseAbs().maxCoeff() > 1e-9 ||
                R.determinant() < 0)
                return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("motion"));
            if (it.shape.null() || D(it.shape).solids.empty()) continue;
            gp_Trsf t;
            t.SetValues(r[0], r[1], r[2], it.motion.t.x(), r[3], r[4], r[5], it.motion.t.y(), r[6], r[7], r[8], it.motion.t.z());
            occ.push_back({D(it.shape).shape, t});
        }
        return occ;
    }

    Result<SectionCut> sectionCut(const std::vector<PlacedShape>& items, const ViewDirection& view, const Point3& origin,
                                  const HlrParams& params, const Cancel* cancel) const override {
        if (!std::isfinite(origin.x()) || !std::isfinite(origin.y()) || !std::isfinite(origin.z()))
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("origin"));
        auto occ = hlrInputs(items, view, params);
        if (!occ) return occ.error();
        std::vector<int> index;
        for (size_t i = 0; i < items.size(); ++i)
            if (!items[i].shape.null() && !D(items[i].shape).solids.empty()) index.push_back(int(i));
        auto r = occt::sectionCutOcct(*occ, view, origin, params.chordTol, cancel);
        if (!r) return r.error();
        SectionCut out;
        for (auto& [i, shape] : r->bodies) {
            out.bodies.push_back({wrap(makeShapeData(solidsOf(shape))), {}});
            out.bodyItems.push_back(index[size_t(i)]);
        }
        for (auto& reg : r->regions) {
            reg.item = index[size_t(reg.item)];
            out.regions.push_back(std::move(reg));
        }
        return out;
    }

    static bool lightValid(const OcctShape& d) {
        for (const auto& ef : d.edgeFaces)
            if (ef.size() != 2 && !(ef.size() == 1 && !d.sheets.empty())) return false;
        for (const auto& sol : d.solids)
            if (!(volumeProps(sol, 1.0).Mass() > 0) || !cavityShellsValid(sol)) return false;
        return maxTolerance(d.shape) <= KERNEL_MAX_ENTITY_TOL;
    }

    ValidityReport checkValidity(const Shape& s) const override {
        const OcctShape& d = D(s);
        std::lock_guard lk(d.memo->mu);
        if (d.memo->validity) return *d.memo->validity;
        ValidityReport r;
        try {
            if ((!d.solids.empty() || !d.sheets.empty()) && !BRepCheck_Analyzer(d.shape, true, occtParallel()).IsValid())
                r.issues.push_back("brepcheck");
        } catch (const Standard_Failure&) {
            r.issues.push_back("exception");
        }
        for (size_t e = 0; e < d.edgeFaces.size(); ++e)
            if (d.edgeFaces[e].size() != 2 && !(d.edgeFaces[e].size() == 1 && !d.sheets.empty())) r.issues.push_back("edge-not-manifold");
        for (const auto& sol : d.solids) {
            if (!(volumeProps(sol, 1.0).Mass() > 0)) r.issues.push_back("solid-volume");
            if (!cavityShellsValid(sol)) r.issues.push_back("cavity-shells");
        }
        if (maxTolerance(d.shape) > KERNEL_MAX_ENTITY_TOL) r.issues.push_back("tolerance");
        r.valid = r.issues.empty();
        d.memo->validity = r;
        return r;
    }

    static Point3 defectPlace(const std::vector<TopoDS_Shape>& subs) {
        if (subs.empty()) return Point3::Zero();
        if (subs.size() >= 2) {
            try {
                BRepExtrema_DistShapeShape dd(subs[0], subs[1]);
                if (dd.IsDone() && dd.NbSolution() > 0) return fromPnt(dd.PointOnShape1(1));
            } catch (const Standard_Failure&) {
            }
        }
        const TopoDS_Shape& a = subs[0];
        if (a.ShapeType() == TopAbs_VERTEX) return fromPnt(BRep_Tool::Pnt(TopoDS::Vertex(a)));
        if (a.ShapeType() == TopAbs_EDGE && !BRep_Tool::Degenerated(TopoDS::Edge(a))) {
            const BRepAdaptor_Curve c(TopoDS::Edge(a));
            return fromPnt(c.Value((c.FirstParameter() + c.LastParameter()) / 2));
        }
        Bnd_Box b;
        BRepBndLib::Add(a, b);
        if (b.IsVoid()) return Point3::Zero();
        double x0, y0, z0, x1, y1, z1;
        b.Get(x0, y0, z0, x1, y1, z1);
        return Point3((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2);
    }

    static void defectFaces(const OcctShape& d, const TopoDS_Shape& sub, std::set<int>& fs) {
        if (sub.ShapeType() == TopAbs_FACE) {
            if (const int i = d.faces.FindIndex(sub); i > 0) fs.insert(i - 1);
        } else if (sub.ShapeType() == TopAbs_EDGE) {
            if (const int i = d.edges.FindIndex(sub); i > 0) fs.insert(d.edgeFaces[size_t(i - 1)].begin(), d.edgeFaces[size_t(i - 1)].end());
        } else if (sub.ShapeType() == TopAbs_VERTEX) {
            if (const int i = d.vertices.FindIndex(sub); i > 0) fs.insert(d.vertexFaces[size_t(i - 1)].begin(), d.vertexFaces[size_t(i - 1)].end());
        } else {
            for (TopExp_Explorer ex(sub, TopAbs_FACE); ex.More(); ex.Next())
                if (const int i = d.faces.FindIndex(ex.Current()); i > 0) fs.insert(i - 1);
        }
    }

    Result<std::optional<ShapeDefect>> selfIntersection(const Shape& s, const Cancel* cancel) const override {
        if (s.null()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("shape"));
        const OcctShape& d = D(s);
        std::vector<ShapeDefect> out;
        try {
            BOPAlgo_ArgumentAnalyzer an;
            an.SetShape1(d.shape);
            an.ArgumentTypeMode() = false;
            an.SelfInterMode() = true;
            an.SmallEdgeMode() = false;
            an.RebuildFaceMode() = false;
            an.TangentMode() = false;
            an.ContinuityMode() = false;
            an.CurveOnSurfaceMode() = false;
            an.MergeVertexMode() = false;
            an.MergeEdgeMode() = false;
            if (!occt::runCancellable(cancel, [&](const Message_ProgressRange& r) { an.Perform(r); })) return Error("KERNEL_CANCELLED");
            for (const BOPAlgo_CheckResult& cr : an.GetCheckResult()) {
                if (cr.GetCheckStatus() != BOPAlgo_SelfIntersect) continue;
                std::vector<TopoDS_Shape> subs;
                for (TopTools_ListIteratorOfListOfShape it(cr.GetFaultyShapes1()); it.More(); it.Next()) subs.push_back(it.Value());
                if (subs.empty() && !cr.GetShape1().IsNull()) subs.push_back(cr.GetShape1());
                ShapeDefect def;
                def.kind = "selfIntersection";
                std::set<int> fs;
                for (const auto& x : subs) defectFaces(d, x, fs);
                def.faces.assign(fs.begin(), fs.end());
                def.at = defectPlace(subs);
                out.push_back(std::move(def));
            }
        } catch (const Standard_Failure& e) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            return Error("KERNEL_OPERATION_FAILED").with("name", std::string("selfIntersection")).with("detail", std::string(e.GetMessageString()));
        }
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        if (out.empty()) return std::optional<ShapeDefect>{};
        std::sort(out.begin(), out.end(), [](const ShapeDefect& a, const ShapeDefect& b) {
            if (a.faces != b.faces) return a.faces < b.faces;
            return std::tie(a.at.x(), a.at.y(), a.at.z()) < std::tie(b.at.x(), b.at.y(), b.at.z());
        });
        return std::optional<ShapeDefect>{out.front()};
    }

    Result<std::vector<ShapeDefect>> analyzeShape(const Shape& s) const override {
        if (s.null()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("shape"));
        const OcctShape& d = D(s);
        static const std::pair<BOPAlgo_CheckStatus, const char*> KINDS[] = {
            {BOPAlgo_SelfIntersect, "selfIntersection"},     {BOPAlgo_BadType, "type"},
            {BOPAlgo_NonRecoverableFace, "face"},            {BOPAlgo_TooSmallEdge, "smallEdge"},
            {BOPAlgo_IncompatibilityOfVertex, "tolerance"}, {BOPAlgo_IncompatibilityOfEdge, "tolerance"},
            {BOPAlgo_IncompatibilityOfFace, "tolerance"},   {BOPAlgo_InvalidCurveOnSurface, "tolerance"},
            {BOPAlgo_GeomAbs_C0, "continuity"}};
        static const std::vector<std::string> ORDER = {"selfIntersection", "type", "face", "smallEdge", "tolerance", "continuity", "analysis"};
        auto facesOf = [&](const TopoDS_Shape& sub, std::set<int>& fs) { defectFaces(d, sub, fs); };
        std::vector<ShapeDefect> out;
        try {
            BOPAlgo_ArgumentAnalyzer an;
            an.SetShape1(d.shape);
            an.ArgumentTypeMode() = true;
            an.SelfInterMode() = true;
            an.SmallEdgeMode() = true;
            an.RebuildFaceMode() = true;
            an.ContinuityMode() = true;
            an.CurveOnSurfaceMode() = true;
            an.MergeVertexMode() = true;
            an.MergeEdgeMode() = true;
            an.Perform();
            for (const BOPAlgo_CheckResult& cr : an.GetCheckResult()) {
                const char* kind = nullptr;
                for (const auto& [status, k] : KINDS)
                    if (cr.GetCheckStatus() == status) kind = k;
                if (!kind) continue;
                std::vector<TopoDS_Shape> subs;
                for (TopTools_ListIteratorOfListOfShape it(cr.GetFaultyShapes1()); it.More(); it.Next()) subs.push_back(it.Value());
                if (subs.empty() && !cr.GetShape1().IsNull()) subs.push_back(cr.GetShape1());
                ShapeDefect def;
                def.kind = kind;
                std::set<int> fs;
                for (const auto& x : subs) facesOf(x, fs);
                def.faces.assign(fs.begin(), fs.end());
                def.at = defectPlace(subs);
                out.push_back(std::move(def));
            }
        } catch (const Standard_Failure&) {
            out.push_back(ShapeDefect{"analysis", Point3::Zero(), {}});
        }
        if (std::none_of(out.begin(), out.end(), [](const ShapeDefect& x) { return x.kind == "tolerance"; }) &&
            maxTolerance(d.shape) > KERNEL_MAX_ENTITY_TOL) {
            TopoDS_Shape worst;
            double tol = -1;
            for (TopExp_Explorer ex(d.shape, TopAbs_VERTEX); ex.More(); ex.Next())
                if (const double t = BRep_Tool::Tolerance(TopoDS::Vertex(ex.Current())); t > tol) tol = t, worst = ex.Current();
            for (TopExp_Explorer ex(d.shape, TopAbs_EDGE); ex.More(); ex.Next())
                if (const double t = BRep_Tool::Tolerance(TopoDS::Edge(ex.Current())); t > tol) tol = t, worst = ex.Current();
            for (TopExp_Explorer ex(d.shape, TopAbs_FACE); ex.More(); ex.Next())
                if (const double t = BRep_Tool::Tolerance(TopoDS::Face(ex.Current())); t > tol) tol = t, worst = ex.Current();
            ShapeDefect def;
            def.kind = "tolerance";
            std::set<int> fs;
            if (!worst.IsNull()) facesOf(worst, fs);
            def.faces.assign(fs.begin(), fs.end());
            def.at = worst.IsNull() ? Point3::Zero() : defectPlace({worst});
            out.push_back(std::move(def));
        }
        auto rank = [&](const std::string& k) { return std::find(ORDER.begin(), ORDER.end(), k) - ORDER.begin(); };
        std::sort(out.begin(), out.end(), [&](const ShapeDefect& a, const ShapeDefect& b) {
            if (rank(a.kind) != rank(b.kind)) return rank(a.kind) < rank(b.kind);
            if (a.faces != b.faces) return a.faces < b.faces;
            return std::tie(a.at.x(), a.at.y(), a.at.z()) < std::tie(b.at.x(), b.at.y(), b.at.z());
        });
        out.erase(std::unique(out.begin(), out.end(), [](const ShapeDefect& a, const ShapeDefect& b) { return a.kind == b.kind && a.faces == b.faces; }),
                  out.end());
        return out;
    }

    Result<HealResult> healShape(const Shape& s, double maxTol, const Cancel* cancel = nullptr) const override {
        if (s.null()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("shape"));
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        const OcctShape& d = D(s);
        HealResult r;
        r.shape = s;
        r.toleranceBefore = r.toleranceAfter = maxTolerance(d.shape);
        if (r.toleranceBefore <= KERNEL_MAX_ENTITY_TOL || !(maxTol > 0) || r.toleranceBefore > maxTol) return r;
        auto healed = occt::healShape(d.shape, maxTol, cancel);
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        if (!healed) return r;
        auto nd = makeBodyData(*healed);
        if (nd->solids.size() != d.solids.size() || nd->sheets.size() != d.sheets.size()) return r;
        Shape out = wrap(nd);
        if (!checkValidity(out).valid) return r;
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        const auto m0 = massProperties(s), m1 = massProperties(out);
        if (std::abs(m1.volume - m0.volume) > m0.area * r.toleranceBefore + KERNEL_MASSPROP_REL * m0.volume) return r;
        r.shape = out;
        r.healed = true;
        r.toleranceAfter = maxTolerance(nd->shape);
        return r;
    }

    Result<OpResult> extrude(const Profile& pIn, const Extent& ext, bool reverse, const Cancel* cancel = nullptr) const override {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        Profile p;
        auto info = validateProfile(pIn, &p);
        if (!info) return info.error();
        double depth = ext.depth;
        Extent::Kind kind = ext.kind;
        double back = 0;
        if (kind == Extent::Kind::ThroughAllBoth) {
            if (ext.bounds.null() || counts(ext.bounds).solids == 0)
                return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("bounds"));
            const double fwd = throughAllDepth(*this, ext.bounds, p.plane.origin, p.plane.normal);
            back = throughAllDepth(*this, ext.bounds, p.plane.origin, p.plane.normal * -1.0);
            depth = fwd + back;
        }
        if (kind == Extent::Kind::ThroughAll) {
            if (ext.bounds.null() || counts(ext.bounds).solids == 0)
                return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("bounds"));
            depth = throughAllDepth(*this, ext.bounds, p.plane.origin, p.plane.normal * (reverse ? -1.0 : 1.0));
            kind = Extent::Kind::Blind;
        }
        if (!std::isfinite(depth) || depth < KERNEL_MIN_DIMENSION || depth > KERNEL_MAX_COORD) {
            Error e("KERNEL_INVALID_DIMENSION");
            e.with("name", std::string("depth")).with("actual", depth);
            e.with("expected", depth < KERNEL_MIN_DIMENSION ? KERNEL_MIN_DIMENSION : KERNEL_MAX_COORD);
            return e;
        }
        try {
            auto bf = buildFace(p);
            if (!bf) return bf.error().code == "KERNEL_OPERATION_FAILED" ? Result<OpResult>(Error("KERNEL_OPERATION_FAILED").with("name", std::string("extrude"))) : Result<OpResult>(bf.error());
            Vec3 d = p.plane.normal * (reverse && kind == Extent::Kind::Blind ? -1.0 : 1.0);
            TopoDS_Shape base = bf->face;
            std::vector<std::pair<TopoDS_Shape, SegmentId>> edgeIds = bf->edgeIds;
            if (kind == Extent::Kind::Symmetric || kind == Extent::Kind::ThroughAllBoth) {
                gp_Trsf t;
                t.SetTranslation(toVec(-p.plane.normal * (kind == Extent::Kind::Symmetric ? depth / 2 : back)));
                BRepBuilderAPI_Transform tr(bf->face, t, false);
                base = tr.Shape();
                for (auto& [e, id] : edgeIds) e = tr.ModifiedShape(e);
                d = p.plane.normal;
            }
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            BRepPrimAPI_MakePrism prism(base, toVec(d * depth), false, true);
            if (!prism.IsDone()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("extrude"));
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            auto sd = makeShapeData(solidsOf(prism.Shape()));
            OpResult r;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            tagProfileFaces(prism, *sd, edgeIds, r.history);
            for (auto& o : r.history.faceOrigins) {
                if (o.empty()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("extrude"));
                sortOrigins(o);
            }
            r.shape = wrap(sd);
            if (!checkValidity(r.shape).valid) return Error("KERNEL_RESULT_INVALID").with("name", std::string("extrude"));
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            return r;
        } catch (...) {
            throw;
        }
    }

    Result<OpResult> revolve(const Profile& pIn, const Axis& axis, const RevolveExtent& ext, const Cancel* cancel = nullptr) const override {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        Profile p;
        auto info = validateProfile(pIn, &p);
        if (!info) return info.error();
        auto finite = [](const Vec3& v) { return v.allFinite() && v.cwiseAbs().maxCoeff() <= KERNEL_MAX_COORD; };
        if (!finite(axis.origin) || !finite(axis.direction) || !occt::isUnit(axis.direction))
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("axis"));
        double angle = 2 * PI;
        bool full = ext.kind == RevolveExtent::Kind::Full;
        if (!full) {
            if (!(ext.value >= KERNEL_MIN_ANGLE && ext.value <= 2 * PI + KERNEL_FULL_TURN_TOL)) {
                Error e("KERNEL_INVALID_DIMENSION");
                e.with("name", std::string("angle")).with("actual", ext.value);
                e.with("expected", ext.value < KERNEL_MIN_ANGLE ? KERNEL_MIN_ANGLE : 2 * PI);
                return e;
            }
            angle = ext.value;
            if (angle >= 2 * PI - KERNEL_FULL_TURN_TOL) full = true;
        }
        const Vec3& n = p.plane.normal;
        const double dz = std::abs(axis.direction.dot(n));
        const double dist = std::abs((axis.origin - p.plane.origin).dot(n));
        if (dz > KERNEL_AXIS_ANGLE_TOL || dist > KERNEL_PROFILE_GAP_TOL) {
            Error e("KERNEL_AXIS_NOT_IN_PLANE");
            e.with("angle", std::asin(std::min(1.0, dz))).with("distance", dist);
            return e;
        }
        const Vec3 nAxis = n.cross(axis.direction).normalized();
        auto sdist = [&](const Point3& q) { return (q - axis.origin).dot(nAxis); };
        int side = 0;
        auto checkPoint = [&](const Point3& q, const SegmentId& id) -> std::optional<Error> {
            const double s = sdist(q);
            if (std::abs(s) <= KERNEL_PROFILE_GAP_TOL) return std::nullopt;
            const int sg = s > 0 ? 1 : -1;
            if (side == 0) side = sg;
            else if (sg != side) return Error("KERNEL_PROFILE_CROSSES_AXIS").withObject(id);
            return std::nullopt;
        };
        std::vector<const Loop3*> loops{&p.outer};
        for (const auto& h : p.holes) loops.push_back(&h);
        std::optional<Error> touches;
        for (const Loop3* l : loops)
            for (const auto& s : l->segments) {
                std::vector<Point3> pts;
                if (s.kind == Segment3::Kind::Line) pts = {s.p1, s.p2};
                else if (s.kind == Segment3::Kind::Spline) {
                    const auto smp = splineSamples(s, p.plane);
                    for (size_t i = 0; i < smp.size(); ++i) {
                        const bool end = i == 0 || i + 1 == smp.size();
                        if (!end && std::abs(sdist(smp[i])) <= KERNEL_PROFILE_GAP_TOL) {
                            if (!touches) touches = Error("KERNEL_PROFILE_TOUCHES_AXIS").withObject(s.id);
                        } else {
                            pts.push_back(smp[i]);
                        }
                    }
                } else if (s.kind == Segment3::Kind::Ellipse || s.kind == Segment3::Kind::EllipseArc) {
                    const Vec3 u = s.xDir, v = n.cross(s.xDir);
                    const double nu = nAxis.dot(u), nv = nAxis.dot(v);
                    const double h = std::hypot(s.radius * nu, s.minorRadius * nv);
                    const bool arcOf = s.kind == Segment3::Kind::EllipseArc;
                    auto param = [&](const Point3& q) {
                        const Vec3 w = q - s.center;
                        return std::atan2(w.dot(v) / s.minorRadius, w.dot(u) / s.radius);
                    };
                    if (arcOf) pts = {s.start, s.end};
                    for (double sg : {1.0, -1.0}) {
                        const Point3 x = h > 0 ? Point3(s.center + sg * (s.radius * s.radius * nu * u + s.minorRadius * s.minorRadius * nv * v) / h)
                                               : s.center;
                        if (arcOf) {
                            const double t0 = param(s.start);
                            const double tx = geom2::ccwSweep(t0, param(x)), te = geom2::ccwSweepPositive(t0, param(s.end));
                            if (!(tx > 1e-12 && tx < te - 1e-12)) continue;
                        }
                        if (std::abs(sdist(x)) <= KERNEL_PROFILE_GAP_TOL) {
                            if (!touches) touches = Error("KERNEL_PROFILE_TOUCHES_AXIS").withObject(s.id);
                        } else {
                            pts.push_back(x);
                        }
                    }
                } else {
                    if (s.kind == Segment3::Kind::Arc) pts = {s.start, s.end};
                    for (double sg : {1.0, -1.0}) {
                        const Point3 x = s.center + sg * s.radius * nAxis;
                        bool onArc = s.kind == Segment3::Kind::Circle;
                        if (!onArc) {
                            const Vec3 a = s.start - s.center, xb = x - s.center;
                            double phi = std::atan2(a.cross(xb).dot(n), a.dot(xb));
                            if (phi < 0) phi += 2 * PI;
                            const Vec3 e2 = s.end - s.center;
                            double alpha = std::atan2(a.cross(e2).dot(n), a.dot(e2));
                            if (alpha <= 0) alpha += 2 * PI;
                            onArc = phi > 1e-12 && phi < alpha - 1e-12;
                        }
                        if (onArc) {
                            if (std::abs(sdist(x)) <= KERNEL_PROFILE_GAP_TOL) {
                                if (!touches) touches = Error("KERNEL_PROFILE_TOUCHES_AXIS").withObject(s.id);
                            } else {
                                pts.push_back(x);
                            }
                        }
                    }
                }
                for (const Point3& q : pts)
                    if (auto e = checkPoint(q, s.id)) return *e;
            }
        if (touches) return *touches;
        try {
            auto bf = buildFace(p);
            if (!bf) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("revolve"));
            TopoDS_Shape base = bf->face;
            auto edgeIds = bf->edgeIds;
            const gp_Ax1 ax(toPnt(axis.origin), toDir(axis.direction));
            if (!full && ext.kind == RevolveExtent::Kind::Symmetric) {
                gp_Trsf t;
                t.SetRotation(ax, -angle / 2);
                BRepBuilderAPI_Transform tr(bf->face, t, false);
                base = tr.Shape();
                for (auto& [e, id] : edgeIds) e = tr.ModifiedShape(e);
            }
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            auto rev = std::make_unique<BRepPrimAPI_MakeRevol>(base, ax, full ? 2 * PI : angle, false);
            if (!rev->IsDone()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("revolve"));
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            auto sd = makeShapeData(solidsOf(rev->Shape()));
            OpResult r;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            if (full) tagProfileSides(*rev, *sd, edgeIds, r.history);
            else tagProfileFaces(*rev, *sd, edgeIds, r.history);
            for (int fi = 1; fi <= sd->faces.Extent(); ++fi)
                if (r.history.faceOrigins[fi - 1].empty())
                    tagSideByMidpoint(TopoDS::Face(sd->faces(fi)), edgeIds, r.history.faceOrigins[fi - 1]);
            for (auto& o : r.history.faceOrigins) {
                if (o.empty()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("revolve"));
                sortOrigins(o);
            }
            r.shape = wrap(sd);
            if (!checkValidity(r.shape).valid) return Error("KERNEL_RESULT_INVALID").with("name", std::string("revolve"));
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            return r;
        } catch (...) {
            throw;
        }
    }

    Result<OpResult> boolean(BoolKind kind, const Shape& target, const Shape& tool, const Cancel* cancel) const override {
        auto r = booleanWithFallback(kind, target, tool, cancel);
        if (!booleanChecksEnabled()) return r;
        if (r && !(kind == BoolKind::Intersect && D(r->shape).solids.empty())) return r;
        if (!r && r.error().code != "KERNEL_BOOLEAN_FAILED" && r.error().code != "KERNEL_RESULT_INVALID") return r;
        const char* name = kind == BoolKind::Union ? "union" : kind == BoolKind::Subtract ? "subtract" : "intersect";
        const auto problem = analyzeBooleanArguments(kind, target, tool);
        if (!problem) {
            if (!r && touchOnly(target, tool)) {
                Error e = r.error();
                return e.with("detail", std::string("edgeContact"));
            }
            return r;
        }
        if (r) return Error("KERNEL_BOOLEAN_ARGUMENT").with("name", std::string(name)).with("detail", problem->detail)
            .with("operand", std::string(problem->operand ? "tool" : "target"));
        if (problem->detail == "tolerance") {
            Shape ops[2] = {target, tool};
            const Shape& bad = ops[problem->operand];
            const double before = maxTolerance(D(bad).shape);
            auto h = healShape(bad, std::max(before, KERNEL_MAX_ENTITY_TOL) * 2);
            if (h && h->healed && D(h->shape).faces.Extent() == D(bad).faces.Extent()) {
                ops[problem->operand] = h->shape;
                if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
                auto healed = booleanWithFallback(kind, ops[0], ops[1], cancel);
                if (healed) {
                    healed->warnings.push_back(Error("KERNEL_BOOLEAN_HEALED").with("name", std::string(name))
                                                   .with("detail", problem->detail).with("operand", std::string(problem->operand ? "tool" : "target")));
                    return healed;
                }
            }
        }
        return Error("KERNEL_BOOLEAN_ARGUMENT").with("name", std::string(name)).with("detail", problem->detail)
            .with("operand", std::string(problem->operand ? "tool" : "target"));
    }

    bool touchOnly(const Shape& target, const Shape& tool) const {
        try {
            BRepExtrema_DistShapeShape d(D(target).shape, D(tool).shape);
            if (!d.IsDone() || d.Value() > KERNEL_BOOLEAN_FUZZY_MAX) return false;
            auto common = booleanAttempts(BoolKind::Intersect, target, tool, nullptr);
            return common && D(common->shape).solids.empty();
        } catch (const Standard_Failure&) {
            return false;
        }
    }

    static bool booleanChecksEnabled() {
        const char* v = std::getenv("CONSTRUE_KERNEL_BOOLEAN_CHECK");
        return !(v && std::string(v) == "0");
    }

    struct ArgumentProblem {
        std::string detail;
        int operand = 0;
    };

    std::optional<ArgumentProblem> analyzeBooleanArguments(BoolKind kind, const Shape& target, const Shape& tool) const {
        try {
            BOPAlgo_ArgumentAnalyzer an;
            an.SetShape1(D(target).shape);
            an.SetShape2(D(tool).shape);
            an.OperationType() = kind == BoolKind::Union ? BOPAlgo_FUSE : kind == BoolKind::Subtract ? BOPAlgo_CUT : BOPAlgo_COMMON;
            an.ArgumentTypeMode() = true;
            an.SelfInterMode() = true;
            an.SmallEdgeMode() = true;
            an.RebuildFaceMode() = true;
            an.ContinuityMode() = true;
            an.CurveOnSurfaceMode() = true;
            an.MergeVertexMode() = true;
            an.MergeEdgeMode() = true;
            an.Perform();
            static const std::pair<BOPAlgo_CheckStatus, const char*> ORDER[] = {
                {BOPAlgo_SelfIntersect, "selfIntersection"}, {BOPAlgo_BadType, "type"},
                {BOPAlgo_NonRecoverableFace, "face"},        {BOPAlgo_TooSmallEdge, "smallEdge"},
                {BOPAlgo_IncompatibilityOfVertex, "tolerance"}, {BOPAlgo_IncompatibilityOfEdge, "tolerance"},
                {BOPAlgo_IncompatibilityOfFace, "tolerance"},   {BOPAlgo_InvalidCurveOnSurface, "tolerance"},
                {BOPAlgo_GeomAbs_C0, "continuity"}};
            for (const auto& [status, detail] : ORDER)
                for (int operand = 0; operand < 2; ++operand)
                    for (const BOPAlgo_CheckResult& cr : an.GetCheckResult()) {
                        if (cr.GetCheckStatus() != status) continue;
                        const TopoDS_Shape& s1 = cr.GetShape1();
                        const bool first = !s1.IsNull() && s1.IsSame(D(target).shape);
                        const bool second = (!s1.IsNull() && s1.IsSame(D(tool).shape)) || (!cr.GetShape2().IsNull() && cr.GetShape2().IsSame(D(tool).shape)) ||
                                            !cr.GetFaultyShapes2().IsEmpty();
                        if ((operand == 0 && first) || (operand == 1 && second && !first)) return ArgumentProblem{detail, operand};
                    }
            for (const BOPAlgo_CheckResult& cr : an.GetCheckResult())
                for (const auto& [status, detail] : ORDER)
                    if (cr.GetCheckStatus() == status) return ArgumentProblem{detail, cr.GetFaultyShapes1().IsEmpty() && !cr.GetFaultyShapes2().IsEmpty() ? 1 : 0};
        } catch (const Standard_Failure&) {
        }
        if (maxTolerance(D(target).shape) > KERNEL_MAX_ENTITY_TOL) return ArgumentProblem{"tolerance", 0};
        if (maxTolerance(D(tool).shape) > KERNEL_MAX_ENTITY_TOL) return ArgumentProblem{"tolerance", 1};
        return std::nullopt;
    }

    Result<OpResult> booleanWithFallback(BoolKind kind, const Shape& target, const Shape& tool, const Cancel* cancel) const {
        auto r = booleanAttempts(kind, target, tool, cancel);
        if (r || kind != BoolKind::Union || r.error().code != "KERNEL_RESULT_INVALID") return r;
        auto cut = booleanAttempts(BoolKind::Subtract, tool, target, cancel);
        if (!cut) return r;
        if (D(cut->shape).solids.empty()) {
            OpResult out;
            out.shape = target;
            out.history.faceOrigins.assign(D(target).faces.Extent(), {});
            for (int f = 0; f < D(target).faces.Extent(); ++f) {
                Origin o;
                o.kind = Origin::Kind::FromFace;
                o.input = {0, f};
                out.history.faceOrigins[size_t(f)].push_back(o);
            }
            for (int f = 0; f < D(tool).faces.Extent(); ++f) out.history.deletedFaces.push_back({1, f});
            out.warnings = cut->warnings;
            return out;
        }
        auto u = booleanAttempts(BoolKind::Union, target, cut->shape, cancel);
        if (!u) return r;
        OpResult out;
        out.shape = u->shape;
        out.warnings = cut->warnings;
        out.warnings.insert(out.warnings.end(), u->warnings.begin(), u->warnings.end());
        out.history = composeUnionFallbackHistory(cut->history, u->history, D(target).faces.Extent(), D(tool).faces.Extent());
        return out;
    }

    Result<OpResult> booleanAttempts(BoolKind kind, const Shape& target, const Shape& tool, const Cancel* cancel) const {
        const char* name = kind == BoolKind::Union ? "union" : kind == BoolKind::Subtract ? "subtract" : "intersect";
        if (target.null() || tool.null() || D(target).solids.empty() || D(tool).solids.empty())
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("operand"));
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        struct Attempt {
            double fuzzy;
            bool swap;
        };
        const bool symmetric = kind != BoolKind::Subtract;
        std::vector<Attempt> attempts = {{0.0, false}, {KERNEL_BOOLEAN_FUZZY, false}};
        if (symmetric) attempts.insert(attempts.end(), {{0.0, true}, {KERNEL_BOOLEAN_FUZZY, true}});
        attempts.push_back({KERNEL_BOOLEAN_FUZZY_MAX, false});
        bool invalid = false;
        const BooleanOperand ops[2] = {booleanOperand(D(target)), booleanOperand(D(tool))};
        for (size_t attempt = 0; attempt < attempts.size(); ++attempt) {
            if (attempt > 0 && cancelled(cancel)) return Error("KERNEL_CANCELLED");
            try {
                ShapeList args = ops[0].solids, tools = ops[1].solids;
                if (attempts[attempt].swap) std::swap(args, tools);
                const auto op = occt::makeBoolean(kind, args, tools, attempts[attempt].fuzzy);
                if (!occt::buildCancellable(*op, cancel)) return Error("KERNEL_CANCELLED");
                if (op->HasWarnings()) {
                    std::ostringstream w;
                    op->DumpWarnings(w);
                    log::warn(std::string("kernel.") + name + ": OCCT warnings: " + w.str());
                }
                if (op->HasErrors() || !op->IsDone()) continue;
                const TopoDS_Shape res = op->Shape();
                if (TopExp_Explorer(res, TopAbs_FACE, TopAbs_SOLID).More()) {
                    invalid = true;
                    continue;
                }
                auto sd = makeShapeData(solidsOf(res));
                if (kind == BoolKind::Union && sd->solids.empty()) {
                    invalid = true;
                    continue;
                }
                OpResult r;
                r.history.faceOrigins.assign(sd->faces.Extent(), {});
                const OcctShape* inputs[2] = {&D(target), &D(tool)};
                for (int operand = 0; operand < 2; ++operand) occt::recordFaceHistory(*op, ops[operand].faces, operand, sd->faces, r);
                mergeSeamSplitFaces(sd, r);
                recoverHistory(*sd, inputs, 2, r);
                r.shape = wrap(sd);
                if (!checkValidity(r.shape).valid) {
                    invalid = true;
                    continue;
                }
                if (attempts[attempt].fuzzy > 0) r.warnings.push_back(Error("KERNEL_BOOLEAN_FUZZY_RETRY").with("name", std::string(name)));
                const double tol = maxTolerance(sd->shape);
                const double inTol = std::max(maxTolerance(D(target).shape), maxTolerance(D(tool).shape));
                if (toleranceGrew(tol, inTol)) r.warnings.push_back(Error("KERNEL_TOLERANCE_GROWTH").with("actual", tol));
                return r;
            } catch (const Standard_Failure&) {
                continue;
            } catch (...) {
                continue;
            }
        }
        if (invalid) return Error("KERNEL_RESULT_INVALID").with("name", std::string(name));
        return Error("KERNEL_BOOLEAN_FAILED").with("name", std::string(name));
    }

    void mergeSeamSplitFaces(std::shared_ptr<OcctShape>& sd, OpResult& r) const {
        if (const char* v = std::getenv("CONSTRUE_KERNEL_SEAM_MERGE"); v && std::string(v) == "0") return;
        TopTools_IndexedDataMapOfShapeListOfShape edgeFaces;
        TopExp::MapShapesAndAncestors(sd->shape, TopAbs_EDGE, TopAbs_FACE, edgeFaces);
        auto sameSurface = [](const TopoDS_Face& a, const TopoDS_Face& b) {
            TopLoc_Location la, lb;
            const Handle(Geom_Surface) sa = BRep_Tool::Surface(a, la), sb = BRep_Tool::Surface(b, lb);
            if (sa.IsNull() || sa != sb || !la.IsEqual(lb)) return false;
            const BRepAdaptor_Surface ad(a, false);
            return ad.IsUPeriodic() || ad.IsVPeriodic();
        };
        TopTools_MapOfShape seams, seamVertices;
        for (int i = 1; i <= edgeFaces.Extent(); ++i) {
            std::vector<TopoDS_Face> faces;
            for (const TopoDS_Shape& f : edgeFaces(i)) {
                bool seen = false;
                for (const auto& x : faces) seen = seen || x.IsSame(f);
                if (!seen) faces.push_back(TopoDS::Face(f));
            }
            if (faces.size() != 2 || !sameSurface(faces[0], faces[1])) continue;
            seams.Add(edgeFaces.FindKey(i));
            for (TopExp_Explorer v(edgeFaces.FindKey(i), TopAbs_VERTEX); v.More(); v.Next()) seamVertices.Add(v.Current());
        }
        if (seams.IsEmpty()) return;
        TopTools_MapOfShape keep;
        for (int i = 1; i <= edgeFaces.Extent(); ++i) {
            const TopoDS_Shape& e = edgeFaces.FindKey(i);
            if (seams.Contains(e)) continue;
            bool atSeam = false;
            for (TopExp_Explorer v(e, TopAbs_VERTEX); v.More() && !atSeam; v.Next()) atSeam = seamVertices.Contains(v.Current());
            if (!atSeam) keep.Add(e);
        }
        try {
            ShapeUpgrade_UnifySameDomain unify(sd->shape, true, true, false);
            unify.KeepShapes(keep);
            unify.Build();
            auto merged = makeShapeData(solidsOf(unify.Shape()));
            if (merged->solids.size() != sd->solids.size() || merged->faces.Extent() >= sd->faces.Extent()) return;
            const Handle(BRepTools_History) h = unify.History();
            History out;
            out.faceOrigins.assign(size_t(merged->faces.Extent()), {});
            out.deletedFaces = r.history.deletedFaces;
            for (int f = 1; f <= sd->faces.Extent(); ++f) {
                TopoDS_Shape to = sd->faces(f);
                if (!h.IsNull()) {
                    if (h->IsRemoved(to)) return;
                    const TopTools_ListOfShape& m = h->Modified(to);
                    if (!m.IsEmpty()) to = m.First();
                }
                const int j = merged->faces.FindIndex(to);
                if (j == 0) return;
                auto& dst = out.faceOrigins[size_t(j - 1)];
                dst.insert(dst.end(), r.history.faceOrigins[size_t(f - 1)].begin(), r.history.faceOrigins[size_t(f - 1)].end());
            }
            if (!checkValidity(wrap(merged)).valid) return;
            for (auto& o : out.faceOrigins) sortOrigins(o);
            sd = std::move(merged);
            r.history = std::move(out);
        } catch (const Standard_Failure&) {
        }
    }

    struct BooleanOperand {
        ShapeList solids;
        ShapeMap faces;
    };
    static BooleanOperand booleanOperand(const OcctShape& d) {
        BooleanOperand out;
        const char* env = std::getenv("CONSTRUE_KERNEL_BOOLEAN_PCURVES");
        const bool off = env && std::string(env) == "0";
        bool large = false;
        for (int f = 1; f <= d.faces.Extent() && !large && !off; ++f) {
            const TopoDS_Face F = TopoDS::Face(d.faces(f));
            if (BRepAdaptor_Surface(F, false).GetType() != GeomAbs_Plane) continue;
            int n = 0;
            for (TopExp_Explorer ex(F, TopAbs_EDGE); ex.More() && n <= occt::KERNEL_BOOLEAN_PCURVE_EDGES; ex.Next()) ++n;
            large = n > occt::KERNEL_BOOLEAN_PCURVE_EDGES;
        }
        if (large) {
            try {
                BRepBuilderAPI_Copy cp(d.shape, false, false);
                if (cp.IsDone()) {
                    for (TopExp_Explorer ex(cp.Shape(), TopAbs_FACE); ex.More(); ex.Next()) {
                        const TopoDS_Face F = TopoDS::Face(ex.Current());
                        if (BRepAdaptor_Surface(F, false).GetType() != GeomAbs_Plane) continue;
                        ShapeList le;
                        for (TopExp_Explorer ee(F, TopAbs_EDGE); ee.More(); ee.Next()) le.Append(ee.Current());
                        BRepLib::BuildPCurveForEdgesOnPlane(le, F);
                    }
                    for (const auto& s : d.solids) out.solids.Append(cp.ModifiedShape(s));
                    for (int f = 1; f <= d.faces.Extent(); ++f) out.faces.Add(cp.ModifiedShape(d.faces(f)));
                    if (out.faces.Extent() == d.faces.Extent()) return out;
                }
            } catch (const Standard_Failure&) {
            }
            out = BooleanOperand{};
        }
        for (const auto& s : d.solids) out.solids.Append(s);
        out.faces = d.faces;
        return out;
    }

    static void recoverHistory(const OcctShape& sd, const OcctShape* const* inputs, int nInputs, OpResult& r, bool sortAll = true) {
        int missing = 0;
        for (int fi = 1; fi <= sd.faces.Extent(); ++fi) {
            auto& o = r.history.faceOrigins[fi - 1];
            if (!o.empty() && !sortAll) continue;
            if (o.empty()) {
                const auto surf = BRep_Tool::Surface(TopoDS::Face(sd.faces(fi)));
                for (int k = 0; k < nInputs; ++k)
                    for (int f = 1; f <= inputs[k]->faces.Extent(); ++f)
                        if (BRep_Tool::Surface(TopoDS::Face(inputs[k]->faces(f))).get() == surf.get()) {
                            Origin x;
                            x.kind = Origin::Kind::FromFace;
                            x.input = {k, f - 1};
                            x.modified = true;
                            o.push_back(x);
                        }
                if (o.empty()) ++missing;
            }
            sortOrigins(o);
        }
        if (missing) r.warnings.push_back(Error("KERNEL_HISTORY_INCOMPLETE").with("actual", static_cast<double>(missing)));
    }

    template <class Maker>
    static void addEdges(Maker& mk, const OcctShape& d, const CanonicalTopology& ct, const std::vector<const EdgeRef*>& subset,
                         double size) {
        std::set<int> done;
        for (const EdgeRef* ep : subset) {
            const EdgeRef& e = *ep;
            if (!done.insert(e.edge).second) continue;
            const double sz = e.size > 0 ? e.size : size;
            const LogicalEdge& L = ct.logicalEdges[e.edge];
            if constexpr (std::is_same_v<Maker, BRepFilletAPI_MakeFillet>) {
                if (!e.radii.empty()) {
                    const TopoDS_Edge E = TopoDS::Edge(d.edges(L.edges.front() + 1));
                    for (int ke : L.edges) mk.Add(sz, TopoDS::Edge(d.edges(ke + 1)));
                    const int ic = mk.Contour(E);
                    if (ic <= 0) continue;
                    std::vector<std::pair<double, double>> pts = e.radii;
                    if (!L.ends.empty()) {
                        const gp_Pnt p0 = BRep_Tool::Pnt(TopoDS::Vertex(d.vertices(L.ends.front() + 1)));
                        const gp_Pnt fv = BRep_Tool::Pnt(mk.FirstVertex(ic)), lv = BRep_Tool::Pnt(mk.LastVertex(ic));
                        if (p0.Distance(lv) < p0.Distance(fv)) {
                            for (auto& p : pts) p.first = 1 - p.first;
                            std::reverse(pts.begin(), pts.end());
                        }
                    }
                    std::vector<std::pair<double, double>> law;
                    if (e.linear) {
                        constexpr int K = 8;
                        for (size_t i = 0; i + 1 < pts.size(); ++i)
                            for (int k = 0; k < K; ++k) {
                                const double s = double(k) / K;
                                law.push_back({pts[i].first + s * (pts[i + 1].first - pts[i].first),
                                               pts[i].second + s * (pts[i + 1].second - pts[i].second)});
                            }
                        law.push_back(pts.back());
                    } else {
                        law = pts;
                    }
                    NCollection_Array1<gp_Pnt2d> arr(1, int(law.size()));
                    for (size_t i = 0; i < law.size(); ++i) arr.SetValue(int(i) + 1, gp_Pnt2d(law[i].first, law[i].second));
                    mk.SetRadius(arr, ic, 1);
                    continue;
                }
            }
            for (int ke : L.edges) {
                if constexpr (std::is_same_v<Maker, BRepFilletAPI_MakeChamfer>) {
                    const TopoDS_Face ref = TopoDS::Face(d.faces((e.flip ? L.faces.second : L.faces.first) + 1));
                    if (e.angle > 0) {
                        mk.AddDA(sz, e.angle, TopoDS::Edge(d.edges(ke + 1)), ref);
                        continue;
                    }
                    if (e.size2 > 0) {
                        mk.Add(sz, e.size2, TopoDS::Edge(d.edges(ke + 1)), ref);
                        continue;
                    }
                }
                mk.Add(sz, TopoDS::Edge(d.edges(ke + 1)));
            }
        }
    }

    template <class Maker>
    Result<OpResult> edgeOp(const Shape& body, const std::vector<EdgeRef>& edges, double size, bool isFillet,
                            const Cancel* cancel) const {
        const char* sizeName = isFillet ? "radius" : "distance";
        if (edges.empty()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("edges"));
        const CanonicalTopology& ct = topology(body);
        for (const auto& e : edges)
            if (e.edge < 0 || e.edge >= static_cast<int>(ct.logicalEdges.size()))
                return Error("KERNEL_INVALID_INDEX").with("name", std::string("logicalEdge")).with("actual", static_cast<double>(e.edge));
        std::vector<double> sizes{size};
        for (const auto& e : edges) {
            if (e.size > 0) sizes.push_back(e.size);
            if (!isFillet && e.size2 > 0) sizes.push_back(e.size2);
            for (const auto& p : e.radii) sizes.push_back(p.second);
            if (!isFillet && e.angle != 0 && !(e.angle >= KERNEL_MIN_ANGLE && e.angle <= PI / 2 - KERNEL_MIN_ANGLE))
                return Error("KERNEL_INVALID_DIMENSION").with("name", std::string("angle")).with("actual", e.angle)
                    .with("expected", e.angle < KERNEL_MIN_ANGLE ? KERNEL_MIN_ANGLE : PI / 2 - KERNEL_MIN_ANGLE);
        }
        for (double v : sizes)
            if (!(v >= KERNEL_MIN_DIMENSION && v <= KERNEL_MAX_COORD)) {
                Error e("KERNEL_INVALID_DIMENSION");
                e.with("name", std::string(sizeName)).with("actual", v).with("expected", v > KERNEL_MAX_COORD ? KERNEL_MAX_COORD : KERNEL_MIN_DIMENSION);
                return e;
            }
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        std::shared_ptr<OcctShape> copy;
        try {
            BRepBuilderAPI_Copy copier(D(body).shape, false, false);
            if (copier.IsDone()) copy = makeShapeData(solidsOf(copier.Shape()));
        } catch (const Standard_Failure&) {
            copy.reset();
        }
        if (copy && copy->faces.Extent() != D(body).faces.Extent()) copy.reset();
        const OcctShape& d = copy ? *copy : D(body);
        std::vector<std::string> labels;
        for (const auto& e : edges) labels.push_back(e.label);
        std::vector<std::string> tangent;
        for (const auto& e : edges) {
            const LogicalEdge& L = ct.logicalEdges[e.edge];
            BRepAdaptor_Curve mc(TopoDS::Edge(d.edges(L.edges[L.edges.size() / 2] + 1)));
            const Point3 m = fromPnt(mc.Value((mc.FirstParameter() + mc.LastParameter()) / 2));
            const Vec3 n1 = faceNormalAt(body, L.faces.first, m), n2 = faceNormalAt(body, L.faces.second, m);
            const double ang = std::acos(std::clamp(n1.normalized().dot(n2.normalized()), -1.0, 1.0));
            if (ang <= KERNEL_TANGENT_EDGE_ANGLE) tangent.push_back(e.label);
        }
        if (!tangent.empty()) return Error("KERNEL_EDGE_NOT_FILLETABLE").with("ids", tangent);
        std::vector<const EdgeRef*> all;
        for (const auto& e : edges) all.push_back(&e);
        try {
            Maker mk(d.shape);
            addEdges(mk, d, ct, all, size);
            CancelIndicator progress(cancel);
            mk.Build(progress.Start());
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            if (!mk.IsDone()) return edgeOpFailed<Maker>(&mk, d, ct, all, size, isFillet, cancel);
            auto sd = makeShapeData(solidsOf(mk.Shape()));
            OpResult r;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            occt::recordFaceHistory(mk, d.faces, 0, sd->faces, r);
            occt::recordEdgeFaces(mk, ct, d.edges, sd->faces, 0, r);
            for (int v : ct.essentialVertices)
                for (const TopoDS_Shape& g : mk.Generated(d.vertices(v + 1))) {
                    const int fi = sd->faces.FindIndex(g);
                    if (fi <= 0) continue;
                    Origin o;
                    o.kind = Origin::Kind::FromVertex;
                    o.vertex = v;
                    r.history.faceOrigins[fi - 1].push_back(o);
                }
            const OcctShape* inputs[1] = {&d};
            recoverHistory(*sd, inputs, 1, r);
            r.shape = wrap(sd);
            if (!checkValidity(r.shape).valid)
                return Error("KERNEL_RESULT_INVALID").with("name", std::string(isFillet ? "fillet" : "chamfer"));
            return r;
        } catch (...) {
            return edgeOpFailed<Maker>(nullptr, d, ct, all, size, isFillet, cancel);
        }
    }

    template <class Maker>
    Result<OpResult> edgeOpFailed(const Maker* mk, const OcctShape& d, const CanonicalTopology& ct,
                                  const std::vector<const EdgeRef*>& all, double size, bool isFillet, const Cancel* cancel) const {
        const char* code = isFillet ? "KERNEL_FILLET_FAILED" : "KERNEL_CHAMFER_FAILED";
        std::set<int> faulty;
        auto byKernelEdge = [&](const TopoDS_Shape& edge) {
            const int ke = d.edges.FindIndex(edge) - 1;
            if (ke < 0) return;
            for (const EdgeRef* e : all)
                for (int k : ct.logicalEdges[size_t(e->edge)].edges)
                    if (k == ke) faulty.insert(e->edge);
        };
        if constexpr (std::is_same_v<Maker, BRepFilletAPI_MakeFillet>) {
            if (mk) {
                try {
                    for (int i = 1; i <= mk->NbFaultyContours(); ++i) {
                        const int ic = mk->FaultyContour(i);
                        if (ic < 1 || ic > mk->NbContours()) continue;
                        for (int j = 1; j <= mk->NbEdges(ic); ++j) byKernelEdge(mk->Edge(ic, j));
                    }
                    for (int i = 1; i <= mk->NbFaultyVertices(); ++i) {
                        const TopoDS_Vertex v = mk->FaultyVertex(i);
                        for (const EdgeRef* e : all)
                            for (int k : ct.logicalEdges[size_t(e->edge)].edges)
                                for (TopExp_Explorer x(d.edges(k + 1), TopAbs_VERTEX); x.More(); x.Next())
                                    if (x.Current().IsSame(v)) faulty.insert(e->edge);
                    }
                } catch (const Standard_Failure&) {
                    faulty.clear();
                }
            }
        }
        std::set<int> requested;
        for (const EdgeRef* e : all) requested.insert(e->edge);
        if (faulty.empty() && requested.size() == 1) faulty = requested;
        if (faulty.empty()) {
            for (int le : requested) {
                if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
                std::vector<const EdgeRef*> one;
                for (const EdgeRef* e : all)
                    if (e->edge == le) one.push_back(e);
                bool built = false;
                try {
                    Maker alone(d.shape);
                    addEdges(alone, d, ct, one, size);
                    alone.Build();
                    built = alone.IsDone();
                } catch (const Standard_Failure&) {
                    built = false;
                }
                if (!built) faulty.insert(le);
            }
        }
        std::vector<std::string> ids;
        std::set<int> named;
        for (const EdgeRef* e : all)
            if (faulty.count(e->edge) && named.insert(e->edge).second) ids.push_back(e->label);
        return Error(code).with("ids", ids);
    }

    Result<OpResult> fillet(const Shape& body, const std::vector<EdgeRef>& edges, double radius, const Cancel* c) const override {
        return edgeOp<BRepFilletAPI_MakeFillet>(body, edges, radius, true, c);
    }
    Result<OpResult> chamfer(const Shape& body, const std::vector<EdgeRef>& edges, double dist, const Cancel* c) const override {
        return edgeOp<BRepFilletAPI_MakeChamfer>(body, edges, dist, false, c);
    }

    Result<Tessellation> tessellate(const Shape& body, const TessParams& prm, const Cancel* cancel) const override {
        if (!(prm.chordTol >= KERNEL_MIN_CHORD && prm.chordTol <= KERNEL_MAX_CHORD))
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("chordTol"));
        if (!(prm.angleTol >= KERNEL_MIN_ANGLE_TOL && prm.angleTol <= PI / 2))
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("angleTol"));
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        const OcctShape& orig = D(body);
        Tessellation out;
        try {
            BRepBuilderAPI_Copy copier(orig.shape, false, false);
            TopoDS_Shape copy = copier.Shape();
            BRepTools::Clean(copy);
            auto cd = makeBodyData(copy);
            IMeshTools_Parameters mp;
            mp.Deflection = prm.chordTol;
            mp.Angle = prm.angleTol;
            mp.Relative = false;
            mp.InParallel = occtThreads() > 1;
            mp.MinSize = 0.1 * prm.chordTol;
            mp.ControlSurfaceDeflection = true;
            mp.InternalVerticesMode = true;
            CancelIndicator progress(cancel);
            BRepMesh_IncrementalMesh mesh(cd->shape, mp, progress.Start());
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            const int F = cd->faces.Extent();
            std::vector<occ::handle<Poly_Triangulation>> tris(F);
            std::vector<TopLoc_Location> locs(F);
            out.faces.resize(F);
            for (int f = 0; f < F; ++f) {
                const TopoDS_Face& face = TopoDS::Face(cd->faces(f + 1));
                FaceMesh& fm = out.faces[f];
                fm.face = f;
                tris[f] = BRep_Tool::Triangulation(face, locs[f]);
                if (tris[f].IsNull() || tris[f]->NbTriangles() == 0) {
                    out.failedFaces.push_back(f);
                    continue;
                }
                const auto& tri = tris[f];
                const gp_Trsf tr = locs[f].Transformation();
                const bool rev = face.Orientation() == TopAbs_REVERSED;
                BRepAdaptor_Surface surf(face, false);
                for (int i = 1; i <= tri->NbNodes(); ++i) {
                    const gp_Pnt p = tri->Node(i).Transformed(tr);
                    fm.positions.insert(fm.positions.end(), {float(p.X()), float(p.Y()), float(p.Z())});
                    gp_Vec nrm(0, 0, 1);
                    if (tri->HasUVNodes()) {
                        gp_Pnt q;
                        gp_Vec du, dv;
                        const gp_Pnt2d uv = tri->UVNode(i);
                        surf.D1(uv.X(), uv.Y(), q, du, dv);
                        nrm = du.Crossed(dv);
                        if (nrm.Magnitude() > 1e-300) nrm.Normalize();
                        nrm.Transform(tr);
                        if (rev) nrm.Reverse();
                    }
                    fm.normals.insert(fm.normals.end(), {float(nrm.X()), float(nrm.Y()), float(nrm.Z())});
                }
                for (int t = 1; t <= tri->NbTriangles(); ++t) {
                    int a, b, c;
                    tri->Triangle(t).Get(a, b, c);
                    if (rev) std::swap(b, c);
                    fm.triangles.insert(fm.triangles.end(), {uint32_t(a - 1), uint32_t(b - 1), uint32_t(c - 1)});
                }
            }
            const int E = cd->edges.Extent();
            std::vector<std::vector<float>> polylines(E);
            for (int e = 0; e < E; ++e) {
                const TopoDS_Edge edge = TopoDS::Edge(cd->edges(e + 1));
                std::vector<int> fs = cd->edgeFaces[e];
                std::sort(fs.begin(), fs.end());
                fs.erase(std::unique(fs.begin(), fs.end()), fs.end());
                if (fs.empty()) continue;
                const int f0 = fs.front();
                if (tris[f0].IsNull()) continue;
                const auto poly = BRep_Tool::PolygonOnTriangulation(edge, tris[f0], locs[f0]);
                if (poly.IsNull()) continue;
                std::vector<float>& pl = polylines[e];
                const FaceMesh& fm0 = out.faces[f0];
                for (int k = 1; k <= poly->NbNodes(); ++k) {
                    const int ni = poly->Node(k) - 1;
                    pl.insert(pl.end(), {fm0.positions[3 * ni], fm0.positions[3 * ni + 1], fm0.positions[3 * ni + 2]});
                }
                for (int f : fs) {
                    if (tris[f].IsNull()) continue;
                    for (TopAbs_Orientation ori : {TopAbs_FORWARD, TopAbs_REVERSED}) {
                        const auto pg = BRep_Tool::PolygonOnTriangulation(TopoDS::Edge(edge.Oriented(ori)), tris[f], locs[f]);
                        if (pg.IsNull() || pg->NbNodes() * 3 != static_cast<int>(pl.size())) continue;
                        FaceMesh& fm = out.faces[f];
                        for (int k = 1; k <= pg->NbNodes(); ++k) {
                            const int ni = pg->Node(k) - 1;
                            for (int c = 0; c < 3; ++c) fm.positions[3 * ni + c] = pl[3 * (k - 1) + c];
                        }
                    }
                }
            }
            const CanonicalTopology& ct = topology(body);
            for (size_t le = 0; le < ct.logicalEdges.size(); ++le) {
                LogicalEdgeMesh lm;
                lm.edge = static_cast<int>(le);
                for (int ke : ct.logicalEdges[le].edges)
                    if (polylines[ke].size() >= 6) lm.polylines.push_back(polylines[ke]);
                out.edges.push_back(lm);
            }
            for (const auto* list : {&ct.essentialVertices, &ct.specialVertices})
                for (int v : *list) {
                    const gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(orig.vertices(v + 1)));
                    out.vertices.push_back({v, {float(p.X()), float(p.Y()), float(p.Z())}});
                }
            return out;
        } catch (...) {
            throw;
        }
    }

    Counts counts(const Shape& s) const override {
        const OcctShape& d = D(s);
        return {static_cast<int>(d.solids.size()), d.faces.Extent(), d.edges.Extent(), d.vertices.Extent()};
    }
    std::vector<int> solidFaces(const Shape& s, int k) const override {
        const OcctShape& d = D(s);
        std::set<int> out;
        for (TopExp_Explorer ex(d.solids.at(k), TopAbs_FACE); ex.More(); ex.Next()) out.insert(d.faces.FindIndex(ex.Current()) - 1);
        return {out.begin(), out.end()};
    }
    std::vector<int> faceEdges(const Shape& s, int f) const override {
        const OcctShape& d = D(s);
        std::set<int> out;
        for (TopExp_Explorer ex(d.faces(f + 1), TopAbs_EDGE); ex.More(); ex.Next()) {
            const int e = d.edges.FindIndex(ex.Current());
            if (e > 0) out.insert(e - 1);
        }
        return {out.begin(), out.end()};
    }
    std::pair<int, int> edgeFaces(const Shape& s, int e) const override {
        const auto& l = D(s).edgeFaces.at(e);
        if (l.empty()) return {-1, -1};
        if (l.size() == 1) return {l[0], l[0]};
        return {std::min(l[0], l[1]), std::max(l[0], l[1])};
    }
    std::pair<int, int> edgeVertices(const Shape& s, int e) const override { return D(s).edgeVerts.at(e); }
    std::vector<int> vertexFaces(const Shape& s, int v) const override { return D(s).vertexFaces.at(v); }
    std::vector<int> vertexEdges(const Shape& s, int v) const override { return D(s).vertexEdges.at(v); }

    MassProperties massProperties(const Shape& s) const override {
        MassProperties m;
        const OcctShape& d = D(s);
        if (d.solids.empty()) {
            if (!d.sheets.empty()) m.area = surfaceProps(d.shape).Mass();
            return m;
        }
        std::lock_guard lk(d.memo->mu);
        if (d.memo->mass) return *d.memo->mass;
        m = volumeMemo(d);
        m.area = surfaceProps(d.shape).Mass();
        d.memo->mass = m;
        return m;
    }
    double volume(const Shape& s) const override {
        const OcctShape& d = D(s);
        if (d.solids.empty()) return 0;
        std::lock_guard lk(d.memo->mu);
        if (d.memo->mass) return d.memo->mass->volume;
        return volumeMemo(d).volume;
    }
    static const MassProperties& volumeMemo(const OcctShape& d) {
        if (d.memo->volume) return *d.memo->volume;
        MassProperties m;
        const GProp_GProps v = volumeProps(d.shape);
        m.volume = v.Mass();
        m.centroid = fromPnt(v.CentreOfMass());
        const gp_Mat I = v.MatrixOfInertia();
        for (int r = 0; r < 3; ++r)
            for (int q = 0; q < 3; ++q) m.inertia(r, q) = I.Value(r + 1, q + 1);
        d.memo->volume = m;
        return *d.memo->volume;
    }
    BBox3 bbox(const Shape& s) const override {
        BBox3 b;
        const OcctShape& d = D(s);
        if (d.solids.empty() && d.sheets.empty() && d.faces.Extent() == 0) return b;
        std::lock_guard lk(d.memo->mu);
        if (d.memo->bbox) return *d.memo->bbox;
        Bnd_Box box;
        BRepBndLib::AddOptimal(d.shape, box, false, false);
        double x0, y0, z0, x1, y1, z1;
        box.Get(x0, y0, z0, x1, y1, z1);
        b.extend(Point3(x0, y0, z0));
        b.extend(Point3(x1, y1, z1));
        d.memo->bbox = b;
        return b;
    }
    double faceArea(const Shape& s, int f) const override {
        return faceProps(D(s)).at(size_t(f)).first;
    }
    Point3 faceCentroid(const Shape& s, int f) const override {
        return faceProps(D(s)).at(size_t(f)).second;
    }
    double edgeLength(const Shape& s, int e) const override { return edgeMoments(TopoDS::Edge(D(s).edges(e + 1))).length; }
    Point3 edgeCentroid(const Shape& s, int e) const override {
        const EdgeMoments m = edgeMoments(TopoDS::Edge(D(s).edges(e + 1)));
        if (!(m.length > 0)) return Point3::Zero();
        return fromPnt(gp_Pnt(m.moment / m.length));
    }
    Point3 edgeMidpoint(const Shape& s, int e) const override {
        BRepAdaptor_Curve c(TopoDS::Edge(D(s).edges(e + 1)));
        return fromPnt(c.Value((c.FirstParameter() + c.LastParameter()) / 2));
    }
    Point3 vertexPoint(const Shape& s, int v) const override { return fromPnt(BRep_Tool::Pnt(TopoDS::Vertex(D(s).vertices(v + 1)))); }

    static Vec3 outwardNormal(const TopoDS_Face& face, double u, double v) {
        BRepAdaptor_Surface surf(face, false);
        gp_Pnt q;
        gp_Vec du, dv;
        surf.D1(u, v, q, du, dv);
        gp_Vec n = du.Crossed(dv);
        if (n.Magnitude() > 1e-300) n.Normalize();
        if (face.Orientation() == TopAbs_REVERSED) n.Reverse();
        return {n.X(), n.Y(), n.Z()};
    }

    Vec3 faceNormalAt(const Shape& s, int f, const Point3& p) const override {
        const TopoDS_Face& face = TopoDS::Face(D(s).faces(f + 1));
        GeomAPI_ProjectPointOnSurf proj(toPnt(p), BRep_Tool::Surface(face));
        double u = 0, v = 0;
        if (proj.NbPoints() > 0) proj.LowerDistanceParameters(u, v);
        return outwardNormal(face, u, v);
    }
    double distanceToFace(const Shape& s, int f, const Point3& p) const override {
        BRepExtrema_DistShapeShape ds(BRepBuilderAPI_MakeVertex(toPnt(p)).Vertex(), D(s).faces(f + 1));
        return ds.IsDone() ? ds.Value() : 1e300;
    }
    Point3 closestPointOnFace(const Shape& s, int f, const Point3& p) const override {
        BRepExtrema_DistShapeShape ds(BRepBuilderAPI_MakeVertex(toPnt(p)).Vertex(), D(s).faces(f + 1));
        if (!ds.IsDone() || ds.NbSolution() < 1) return p;
        return fromPnt(ds.PointOnShape2(1));
    }
    double distanceToEdge(const Shape& s, int e, const Point3& p) const override {
        BRepExtrema_DistShapeShape ds(BRepBuilderAPI_MakeVertex(toPnt(p)).Vertex(), D(s).edges(e + 1));
        return ds.IsDone() ? ds.Value() : 1e300;
    }
    const CanonicalTopology& topology(const Shape& s) const {
        const OcctShape& d = D(s);
        {
            std::lock_guard<std::mutex> lock(d.memo->mu);
            if (d.memo->topology) return *d.memo->topology;
        }
        auto ct = std::make_shared<const CanonicalTopology>(canonicalTopology(*this, s));
        std::lock_guard<std::mutex> lock(d.memo->mu);
        if (!d.memo->topology) d.memo->topology = std::move(ct);
        return *d.memo->topology;
    }

    double distanceToShape(const Shape& s, const Point3& p) const override {
        if (s.null() || D(s).shape.IsNull() || D(s).faces.Extent() == 0) return std::numeric_limits<double>::infinity();
        const OcctShape& d = D(s);
        const int nf = d.faces.Extent();
        std::vector<std::tuple<double, double, int>> order;
        order.reserve(size_t(nf));
        const gp_Pnt P = toPnt(p);
        Bnd_Box pb;
        pb.Add(P);
        {
            std::lock_guard<std::mutex> lock(d.memo->mu);
            if (d.memo->faceBoxes.empty()) {
                d.memo->faceBoxes.resize(size_t(nf));
                d.memo->planarFaces.resize(size_t(nf));
                for (int f = 0; f < nf; ++f) {
                    const TopoDS_Face& F = TopoDS::Face(d.faces(f + 1));
                    BRepBndLib::Add(F, d.memo->faceBoxes[size_t(f)], false);
                    BRepAdaptor_Surface surf(F, false);
                    if (surf.GetType() != GeomAbs_Plane) continue;
                    auto pf = std::make_shared<ShapeMemo::PlanarFace>();
                    pf->plane = surf.Plane();
                    pf->classifier = std::make_unique<BRepTopAdaptor_FClass2d>(F, Precision::Confusion());
                    for (TopExp_Explorer ex(F, TopAbs_EDGE); ex.More(); ex.Next()) {
                        const TopoDS_Edge& E = TopoDS::Edge(ex.Current());
                        if (BRep_Tool::Degenerated(E)) continue;
                        Bnd_Box b;
                        BRepBndLib::Add(E, b, false);
                        pf->edges.push_back({b, E});
                    }
                    d.memo->planarFaces[size_t(f)] = std::move(pf);
                }
            }
            for (int f = 0; f < nf; ++f) {
                const Bnd_Box& b = d.memo->faceBoxes[size_t(f)];
                order.push_back({b.IsVoid() ? 0.0 : b.Distance(pb), b.IsVoid() ? 0.0 : b.SquareExtent(), f});
            }
        }
        std::sort(order.begin(), order.end());
        const TopoDS_Vertex V = BRepBuilderAPI_MakeVertex(P).Vertex();
        double best = std::numeric_limits<double>::infinity();
        for (const auto& [boxDist, size, f] : order) {
            if (boxDist > best) break;
            if (const auto& pf = d.memo->planarFaces[size_t(f)]) {
                best = std::min(best, planarFaceDistance(*pf, P, pb, best));
            } else {
                BRepExtrema_DistShapeShape ds(V, d.faces(f + 1));
                if (ds.IsDone() && ds.NbSolution() > 0) best = std::min(best, ds.Value());
            }
            if (best <= LINEAR_TOL) break;
        }
        return best;
    }
    static double planarFaceDistance(ShapeMemo::PlanarFace& pf, const gp_Pnt& P, const Bnd_Box& pb, double bound) {
        double u = 0, v = 0;
        ElSLib::Parameters(pf.plane, P, u, v);
        TopAbs_State st;
        {
            std::lock_guard<std::mutex> lock(pf.mu);
            st = pf.classifier->Perform(gp_Pnt2d(u, v));
        }
        if (st == TopAbs_IN || st == TopAbs_ON) return pf.plane.Distance(P);
        std::vector<std::pair<double, size_t>> order;
        order.reserve(pf.edges.size());
        for (size_t i = 0; i < pf.edges.size(); ++i) order.push_back({pf.edges[i].first.IsVoid() ? 0.0 : pf.edges[i].first.Distance(pb), i});
        std::sort(order.begin(), order.end());
        double best = std::numeric_limits<double>::infinity();
        const TopoDS_Vertex V = BRepBuilderAPI_MakeVertex(P).Vertex();
        for (const auto& [boxDist, i] : order) {
            if (boxDist > std::min(best, bound)) break;
            const TopoDS_Edge& E = pf.edges[i].second;
            TopoDS_Vertex a, b;
            TopExp::Vertices(E, a, b);
            if (!a.IsNull()) best = std::min(best, P.Distance(BRep_Tool::Pnt(a)));
            if (!b.IsNull()) best = std::min(best, P.Distance(BRep_Tool::Pnt(b)));
            BRepExtrema_ExtPC ext(V, E);
            if (ext.IsDone())
                for (int k = 1; k <= ext.NbExt(); ++k) best = std::min(best, std::sqrt(ext.SquareDistance(k)));
        }
        return best;
    }
    ShapeDistance shapeDistance(const Shape& a, const SubShapeRef& ra, const Shape& b, const SubShapeRef& rb) const override {
        ShapeDistance out;
        auto part = [&](const Shape& s, const SubShapeRef& r) -> TopoDS_Shape {
            if (s.null() || D(s).shape.IsNull()) return {};
            const OcctShape& d = D(s);
            switch (r.kind) {
                case SubShapeRef::Kind::Whole: return d.faces.Extent() > 0 ? d.shape : TopoDS_Shape();
                case SubShapeRef::Kind::Face: return r.index >= 0 && r.index < d.faces.Extent() ? d.faces(r.index + 1) : TopoDS_Shape();
                case SubShapeRef::Kind::Vertex: return r.index >= 0 && r.index < d.vertices.Extent() ? d.vertices(r.index + 1) : TopoDS_Shape();
                case SubShapeRef::Kind::Edge: {
                    const CanonicalTopology ct = canonicalTopology(*this, s);
                    if (r.index < 0 || r.index >= static_cast<int>(ct.logicalEdges.size())) return {};
                    TopoDS_Compound c;
                    BRep_Builder bb;
                    bb.MakeCompound(c);
                    for (int ke : ct.logicalEdges[size_t(r.index)].edges) bb.Add(c, d.edges(ke + 1));
                    return c;
                }
            }
            return {};
        };
        const TopoDS_Shape sa = part(a, ra), sb = part(b, rb);
        if (sa.IsNull() || sb.IsNull()) return out;
        BRepExtrema_DistShapeShape ds(sa, sb);
        if (!ds.IsDone() || ds.NbSolution() < 1) return out;
        out.distance = ds.Value();
        out.pa = fromPnt(ds.PointOnShape1(1));
        out.pb = fromPnt(ds.PointOnShape2(1));
        if (ra.kind != SubShapeRef::Kind::Whole || rb.kind != SubShapeRef::Kind::Whole) return out;
        if (out.distance <= KERNEL_DISTANCE_TOL) {
            BRepAlgoAPI_Common common(sa, sb);
            if (common.IsDone() && !common.Shape().IsNull()) {
                GProp_GProps g;
                BRepGProp::VolumeProperties(common.Shape(), g);
                out.overlap = std::abs(g.Mass()) > KERNEL_OVERLAP_VOLUME_TOL;
            }
        } else {
            auto inside = [](const TopoDS_Shape& body, const TopoDS_Shape& other) {
                TopExp_Explorer v(body, TopAbs_VERTEX);
                if (!v.More()) return false;
                BRepClass3d_SolidClassifier cls(other, BRep_Tool::Pnt(TopoDS::Vertex(v.Current())), Precision::Confusion());
                return cls.State() == TopAbs_IN;
            };
            out.overlap = inside(sa, sb) || inside(sb, sa);
        }
        if (out.overlap) out.distance = 0;
        return out;
    }
    bool rayHitsShape(const Shape& s, const Point3& p, const Vec3& d, double tMin) const override {
        if (s.null() || D(s).shape.IsNull()) return false;
        IntCurvesFace_ShapeIntersector inter;
        inter.Load(D(s).shape, Precision::Confusion());
        inter.Perform(gp_Lin(toPnt(p), toDir(d)), tMin, Precision::Infinite());
        return inter.IsDone() && inter.NbPnt() > 0;
    }
    std::optional<RayHit> rayFirstHit(const Shape& s, const Point3& p, const Vec3& d, double tMin) const override {
        if (s.null() || D(s).shape.IsNull()) return std::nullopt;
        const double len = d.norm();
        if (!(len > 0) || !std::isfinite(len)) return std::nullopt;
        IntCurvesFace_ShapeIntersector inter;
        inter.Load(D(s).shape, Precision::Confusion());
        inter.Perform(gp_Lin(toPnt(p), toDir(d)), tMin * len, Precision::Infinite());
        if (!inter.IsDone() || inter.NbPnt() == 0) return std::nullopt;
        int best = 1;
        for (int i = 2; i <= inter.NbPnt(); ++i)
            if (inter.WParameter(i) < inter.WParameter(best)) best = i;
        RayHit h;
        h.t = inter.WParameter(best) / len;
        h.face = D(s).faces.FindIndex(inter.Face(best)) - 1;
        return h;
    }

    static Vec3 canonicalDir(Vec3 d) {
        for (int i = 0; i < 3; ++i) {
            if (std::abs(d[i]) > KERNEL_DIR_SIGN_TOL) {
                if (d[i] < 0) d = -d;
                break;
            }
        }
        return d;
    }

    SurfaceInfo faceSurface(const Shape& s, int f) const override {
        SurfaceInfo si;
        const TopoDS_Face& face = TopoDS::Face(D(s).faces(f + 1));
        BRepAdaptor_Surface surf(face, true);
        double u0, u1, v0, v1;
        BRepTools::UVBounds(face, u0, u1, v0, v1);
        const double um = (u0 + u1) / 2, vm = (v0 + v1) / 2;
        const Vec3 nOut = outwardNormal(face, um, vm);
        gp_Pnt pm;
        gp_Vec du, dv;
        surf.D1(um, vm, pm, du, dv);
        const Point3 P = fromPnt(pm);
        auto projOnAxis = [](const Point3& o, const Vec3& a, const Point3& q) { return Point3(o + a * (q - o).dot(a)); };
        switch (surf.GetType()) {
            case GeomAbs_Plane: {
                si.kind = SurfaceInfo::Kind::Plane;
                si.dir = nOut;
                const Point3 o = fromPnt(surf.Plane().Location());
                si.point = Point3::Zero() - nOut * (Point3::Zero() - o).dot(nOut);
                break;
            }
            case GeomAbs_Cylinder: {
                const gp_Cylinder c = surf.Cylinder();
                si.kind = SurfaceInfo::Kind::Cylinder;
                si.dir = canonicalDir(fromDir(c.Axis().Direction()));
                si.point = projOnAxis(fromPnt(c.Location()), si.dir, Point3::Zero());
                si.radius = c.Radius();
                si.convex = nOut.dot(P - projOnAxis(si.point, si.dir, P)) > 0;
                break;
            }
            case GeomAbs_Cone: {
                const gp_Cone c = surf.Cone();
                si.kind = SurfaceInfo::Kind::Cone;
                si.point = fromPnt(c.Apex());
                Vec3 a = fromDir(c.Axis().Direction());
                if ((P - si.point).dot(a) < 0) a = -a;
                si.dir = a;
                si.halfAngle = std::abs(c.SemiAngle());
                si.convex = nOut.dot(P - projOnAxis(si.point, si.dir, P)) > 0;
                break;
            }
            case GeomAbs_Sphere: {
                const gp_Sphere sp = surf.Sphere();
                si.kind = SurfaceInfo::Kind::Sphere;
                si.point = fromPnt(sp.Location());
                si.radius = sp.Radius();
                si.convex = nOut.dot(P - si.point) > 0;
                break;
            }
            case GeomAbs_Torus: {
                const gp_Torus t = surf.Torus();
                si.kind = SurfaceInfo::Kind::Torus;
                si.point = fromPnt(t.Location());
                si.dir = canonicalDir(fromDir(t.Axis().Direction()));
                si.radius = t.MajorRadius();
                si.minorRadius = t.MinorRadius();
                Vec3 radial = P - projOnAxis(si.point, si.dir, P);
                if (radial.norm() > 0) radial.normalize();
                const Point3 tubeCenter = si.point + radial * si.radius;
                si.convex = nOut.dot(P - tubeCenter) > 0;
                break;
            }
            case GeomAbs_SurfaceOfRevolution: {
                const gp_Ax1 ax = surf.AxeOfRevolution();
                si.kind = SurfaceInfo::Kind::Other;
                si.otherKind = "revolution";
                si.dir = canonicalDir(fromDir(ax.Direction()));
                si.point = projOnAxis(fromPnt(ax.Location()), si.dir, Point3::Zero());
                break;
            }
            default:
                si.kind = SurfaceInfo::Kind::Other;
                si.otherKind = "bspline";
                break;
        }
        return si;
    }

    struct SetCurve {
        std::function<gp_Pnt(double)> value;
        std::vector<double> breaks;
        std::function<bool(double)> inside;
    };

    Result<std::vector<SetCurve>> setCurves(const Shape& s, const CurveSet& q) const {
        const OcctShape& d = D(s);
        std::vector<SetCurve> out;
        if ((q.edge >= 0) == (q.face >= 0)) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("curveSet"));
        if (q.edge >= 0) {
            const CanonicalTopology& ct = topology(s);
            if (q.edge >= static_cast<int>(ct.logicalEdges.size()))
                return Error("KERNEL_INVALID_INDEX").with("name", std::string("logicalEdge")).with("actual", static_cast<double>(q.edge));
            for (int ke : ct.logicalEdges.at(size_t(q.edge)).edges) {
                auto c = std::make_shared<BRepAdaptor_Curve>(TopoDS::Edge(d.edges(ke + 1)));
                SetCurve sc;
                sc.value = [c](double t) { return c->Value(t); };
                const int n = c->NbIntervals(GeomAbs_C2);
                TColStd_Array1OfReal iv(1, n + 1);
                c->Intervals(iv, GeomAbs_C2);
                for (int i = 1; i <= n + 1; ++i) sc.breaks.push_back(iv(i));
                sc.inside = [](double) { return true; };
                out.push_back(std::move(sc));
            }
            return out;
        }
        if (q.face >= d.faces.Extent())
            return Error("KERNEL_INVALID_INDEX").with("name", std::string("face")).with("actual", static_cast<double>(q.face));
        const Vec3 h = q.half;
        if (!h.allFinite() || !occt::isUnit(h)) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("half"));
        const TopoDS_Face face = TopoDS::Face(d.faces(q.face + 1));
        auto surf = std::make_shared<BRepAdaptor_Surface>(face, true);
        gp_Ax1 ax;
        switch (surf->GetType()) {
            case GeomAbs_Cylinder: ax = surf->Cylinder().Axis(); break;
            case GeomAbs_Cone: ax = surf->Cone().Axis(); break;
            case GeomAbs_Torus: ax = surf->Torus().Axis(); break;
            case GeomAbs_SurfaceOfRevolution: ax = surf->AxeOfRevolution(); break;
            default: return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("surfaceType"));
        }
        const Vec3 a = fromDir(ax.Direction());
        const Point3 A = fromPnt(ax.Location());
        if (std::abs(h.dot(a)) > KERNEL_AXIS_ANGLE_TOL) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("half"));
        double u0, u1, v0, v1;
        BRepTools::UVBounds(face, u0, u1, v0, v1);
        Vec3 e0 = Vec3::Zero();
        for (double f : {0.5, 0.25, 0.75, 0.1, 0.9}) {
            const Point3 P = fromPnt(surf->Value(0, v0 + f * (v1 - v0)));
            e0 = (P - A) - a * (P - A).dot(a);
            if (e0.norm() > LINEAR_TOL) break;
        }
        if (e0.norm() <= LINEAR_TOL) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("meridian"));
        e0.normalize();
        double uh = std::atan2(e0.cross(h).dot(a), e0.dot(h));
        {
            gp_Pnt P;
            gp_Vec du, dv;
            surf->D1(0, v0 + 0.5 * (v1 - v0), P, du, dv);
            if (Vec3(du.X(), du.Y(), du.Z()).dot(a.cross(e0)) < 0) uh = -uh;
        }
        while (uh < u0 - 1e-9) uh += 2 * PI;
        while (uh >= u0 + 2 * PI - 1e-9) uh -= 2 * PI;
        if (uh > u1 + 1e-9) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("meridian"));
        uh = std::min(uh, u1);
        auto cls = std::make_shared<BRepTopAdaptor_FClass2d>(face, Precision::PConfusion());
        SetCurve sc;
        sc.value = [surf, uh](double v) { return surf->Value(uh, v); };
        const int n = surf->NbVIntervals(GeomAbs_C2);
        TColStd_Array1OfReal iv(1, n + 1);
        surf->VIntervals(iv, GeomAbs_C2);
        for (int i = 1; i <= n + 1; ++i) sc.breaks.push_back(std::clamp(iv(i), v0, v1));
        sc.breaks.front() = v0;
        sc.breaks.back() = v1;
        sc.inside = [cls, uh](double v) { return cls->Perform(gp_Pnt2d(uh, v)) != TopAbs_OUT; };
        out.push_back(std::move(sc));
        return out;
    }

    Result<Point3> extremePoint(const Shape& s, const CurveSet& q, const Vec3& dir) const override {
        if (!dir.allFinite() || dir.norm() <= 0) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("dir"));
        auto curves = setCurves(s, q);
        if (!curves) return curves.error();
        const gp_Vec D(dir.x(), dir.y(), dir.z());
        bool found = false;
        double best = -std::numeric_limits<double>::infinity();
        gp_Pnt bestP;
        for (const SetCurve& sc : *curves) {
            auto f = [&](double t) { return gp_Vec(sc.value(t).XYZ()).Dot(D); };
            std::vector<double> ts;
            for (size_t i = 0; i + 1 < sc.breaks.size(); ++i) {
                const double a = sc.breaks[i], b = sc.breaks[i + 1];
                if (b <= a) continue;
                for (int j = 0; j < KERNEL_EXTREME_SAMPLES; ++j) ts.push_back(a + (b - a) * j / KERNEL_EXTREME_SAMPLES);
            }
            ts.push_back(sc.breaks.back());
            int bi = -1;
            double bv = -std::numeric_limits<double>::infinity();
            for (size_t i = 0; i < ts.size(); ++i) {
                if (!sc.inside(ts[i])) continue;
                const double v = f(ts[i]);
                if (bi < 0 || v > bv) bi = int(i), bv = v;
            }
            if (bi < 0) continue;
            double t = ts[size_t(bi)];
            double lo = ts[size_t(std::max(0, bi - 1))], hi = ts[std::min(ts.size() - 1, size_t(bi) + 1)];
            const double eps = 1e-12 * std::max(1.0, sc.breaks.back() - sc.breaks.front());
            const double g = (std::sqrt(5.0) - 1) / 2;
            double x1 = hi - g * (hi - lo), x2 = lo + g * (hi - lo), f1 = f(x1), f2 = f(x2);
            for (int it = 0; it < 200 && hi - lo > eps; ++it) {
                if (f1 < f2) {
                    lo = x1, x1 = x2, f1 = f2, x2 = lo + g * (hi - lo), f2 = f(x2);
                } else {
                    hi = x2, x2 = x1, f2 = f1, x1 = hi - g * (hi - lo), f1 = f(x1);
                }
            }
            const double tr = (lo + hi) / 2;
            if (f(tr) > bv && sc.inside(tr)) t = tr;
            const gp_Pnt P = sc.value(t);
            const double v = gp_Vec(P.XYZ()).Dot(D);
            if (!found || v > best) found = true, best = v, bestP = P;
        }
        if (!found) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("meridian"));
        return fromPnt(bestP);
    }

    Result<std::vector<std::vector<Point3>>> curvePoints(const Shape& s, const CurveSet& q, double deflection) const override {
        if (!std::isfinite(deflection) || deflection <= 0) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("deflection"));
        auto curves = setCurves(s, q);
        if (!curves) return curves.error();
        std::vector<std::vector<Point3>> out;
        for (const SetCurve& sc : *curves) {
            std::vector<double> ts;
            std::function<void(double, double, const gp_Pnt&, const gp_Pnt&, int)> split = [&](double a, double b, const gp_Pnt& pa, const gp_Pnt& pb,
                                                                                                 int depth) {
                const double m = (a + b) / 2;
                const gp_Pnt pm = sc.value(m);
                const gp_Vec ab(pa, pb), am(pa, pm);
                const double len = ab.Magnitude();
                const double dev = len > 0 ? am.Crossed(ab).Magnitude() / len : am.Magnitude();
                if (depth < 14 && dev > deflection) {
                    split(a, m, pa, pm, depth + 1);
                    split(m, b, pm, pb, depth + 1);
                } else {
                    ts.push_back(b);
                }
            };
            for (size_t i = 0; i + 1 < sc.breaks.size(); ++i) {
                const double a = sc.breaks[i], b = sc.breaks[i + 1];
                if (b <= a) continue;
                constexpr int START = 8;
                if (ts.empty()) ts.push_back(a);
                for (int j = 0; j < START; ++j) {
                    const double x0 = a + (b - a) * j / START, x1 = a + (b - a) * (j + 1) / START;
                    split(x0, x1, sc.value(x0), sc.value(x1), 0);
                }
            }
            std::vector<Point3> run;
            for (double t : ts) {
                if (sc.inside(t)) {
                    run.push_back(fromPnt(sc.value(t)));
                } else if (!run.empty()) {
                    if (run.size() > 1) out.push_back(std::move(run));
                    run.clear();
                }
            }
            if (run.size() > 1) out.push_back(std::move(run));
        }
        if (out.empty()) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("meridian"));
        return out;
    }

    CurveInfo edgeCurve(const Shape& s, int le) const override {
        CurveInfo ci;
        const CanonicalTopology& ct = topology(s);
        const LogicalEdge& L = ct.logicalEdges.at(le);
        const OcctShape& d = D(s);
        bool allLine = true, allCircle = true;
        gp_Circ firstCirc;
        bool haveCirc = false;
        for (int ke : L.edges) {
            BRepAdaptor_Curve c(TopoDS::Edge(d.edges(ke + 1)));
            if (c.GetType() != GeomAbs_Line) allLine = false;
            if (c.GetType() != GeomAbs_Circle) {
                allCircle = false;
            } else {
                const gp_Circ cc = c.Circle();
                if (!haveCirc) {
                    firstCirc = cc;
                    haveCirc = true;
                } else if (cc.Location().Distance(firstCirc.Location()) > LINEAR_TOL ||
                           std::abs(cc.Radius() - firstCirc.Radius()) > LINEAR_TOL) {
                    allCircle = false;
                }
            }
        }
        if (allLine && L.ends.size() == 2 && L.edges.size() > 1) {
            const Point3 a = vertexPoint(s, L.ends[0]), b = vertexPoint(s, L.ends[1]);
            const Vec3 ab = b - a;
            const double len = ab.norm();
            for (int ke : L.edges) {
                BRepAdaptor_Curve c(TopoDS::Edge(d.edges(ke + 1)));
                for (const double prm : {c.FirstParameter(), c.LastParameter()}) {
                    const Point3 q = fromPnt(c.Value(prm));
                    if (!(len > 0) || (q - a).cross(ab).norm() / len > LINEAR_TOL) allLine = false;
                }
            }
        }
        if (allLine && L.ends.size() == 2) {
            ci.kind = CurveInfo::Kind::Line;
            Point3 a = vertexPoint(s, L.ends[0]), b = vertexPoint(s, L.ends[1]);
            auto less = [](const Point3& x, const Point3& y) {
                for (int i = 0; i < 3; ++i)
                    if (std::abs(x[i] - y[i]) > KERNEL_POINT_ORDER_TOL) return x[i] < y[i];
                return false;
            };
            if (less(b, a)) std::swap(a, b);
            ci.p1 = a;
            ci.p2 = b;
        } else if (allCircle && haveCirc) {
            ci.kind = CurveInfo::Kind::Circle;
            ci.center = fromPnt(firstCirc.Location());
            ci.axis = canonicalDir(fromDir(firstCirc.Axis().Direction()));
            ci.radius = firstCirc.Radius();
            ci.closed = L.ends.empty();
        } else {
            ci.kind = CurveInfo::Kind::Other;
            ci.otherKind = L.edges.size() > 1 ? "composite" : "other";
        }
        return ci;
    }

    Result<std::shared_ptr<const GeometryEvaluator>> faceEvaluator(const Shape& s, int f) const override {
        if (f < 0 || f >= D(s).faces.Extent()) return Error("KERNEL_INVALID_INDEX").with("name", std::string("face")).with("actual", static_cast<double>(f));
        return std::shared_ptr<const GeometryEvaluator>(std::make_shared<OcctSurfaceEvaluator>(TopoDS::Face(D(s).faces(f + 1))));
    }
    Result<std::shared_ptr<const GeometryEvaluator>> edgeEvaluator(const Shape& s, int le) const override {
        const CanonicalTopology& ct = topology(s);
        if (le < 0 || le >= static_cast<int>(ct.logicalEdges.size()))
            return Error("KERNEL_INVALID_INDEX").with("name", std::string("logicalEdge")).with("actual", static_cast<double>(le));
        const LogicalEdge& L = ct.logicalEdges.at(size_t(le));
        const OcctShape& d = D(s);
        if (L.edges.size() == 1)
            return std::shared_ptr<const GeometryEvaluator>(
                std::make_shared<OcctCurveEvaluator>(std::make_unique<BRepAdaptor_Curve>(TopoDS::Edge(d.edges(L.edges[0] + 1)))));
        const std::vector<int> order = chainOrder(*this, s, L);
        if (order.empty()) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("curveChain"));
        BRepBuilderAPI_MakeWire mw;
        for (int ke : order) {
            mw.Add(TopoDS::Edge(d.edges(ke + 1)));
            if (!mw.IsDone()) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("curveChain"));
        }
        return std::shared_ptr<const GeometryEvaluator>(std::make_shared<OcctCurveEvaluator>(std::make_unique<BRepAdaptor_CompCurve>(mw.Wire())));
    }

    template <class UV>
    Result<Curve2> projectSpline(const Shape& s, const LogicalEdge& L, const UV& uv, bool anyKind = false) const {
        auto unsupported = [] { return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("curveType")); };
        auto splineKind = [anyKind](const TopoDS_Edge& E) {
            if (anyKind) return true;
            const GeomAbs_CurveType t = BRepAdaptor_Curve(E).GetType();
            return t == GeomAbs_BSplineCurve || t == GeomAbs_BezierCurve || t == GeomAbs_Hyperbola || t == GeomAbs_Parabola;
        };
        auto toBSpline = [anyKind](const TopoDS_Edge& E) -> Handle(Geom_BSplineCurve) {
            double f = 0, l = 0;
            const Handle(Geom_Curve) gc = BRep_Tool::Curve(E, f, l);
            if (gc.IsNull() || !(l > f)) return nullptr;
            const Handle(Geom_TrimmedCurve) tc = new Geom_TrimmedCurve(gc, f, l);
            Handle(Geom_BSplineCurve) b;
            try {
                b = GeomConvert::CurveToBSplineCurve(tc);
            } catch (const Standard_Failure&) {
                if (!anyKind) throw;
            }
            if (b.IsNull() && anyKind) {
                GeomConvert_ApproxCurve ap(tc, LINEAR_TOL, GeomAbs_C2, 64, 9);
                if (ap.HasResult()) b = ap.Curve();
            }
            if (b.IsNull()) return nullptr;
            if (!b.IsNull() && b->IsPeriodic()) b->SetNotPeriodic();
            if (!b.IsNull() && E.Orientation() == TopAbs_REVERSED) b->Reverse();
            return b;
        };
        Handle(Geom_BSplineCurve) b;
        try {
            if (L.edges.size() == 1) {
                const TopoDS_Edge E = TopoDS::Edge(D(s).edges(L.edges[0] + 1));
                if (!splineKind(E)) return unsupported();
                b = toBSpline(TopoDS::Edge(E.Oriented(TopAbs_FORWARD)));
            } else {
                TopTools_ListOfShape list;
                for (int ke : L.edges) {
                    const TopoDS_Edge E = TopoDS::Edge(D(s).edges(ke + 1));
                    if (!splineKind(E)) return unsupported();
                    list.Append(E);
                }
                BRepBuilderAPI_MakeWire mw;
                mw.Add(list);
                if (!mw.IsDone()) return unsupported();
                std::optional<GeomConvert_CompCurveToBSplineCurve> join;
                gp_Vec lastTan;
                for (BRepTools_WireExplorer we(mw.Wire()); we.More(); we.Next()) {
                    const Handle(Geom_BSplineCurve) piece = toBSpline(we.Current());
                    if (piece.IsNull()) return unsupported();
                    gp_Pnt p;
                    gp_Vec t0, t1;
                    piece->D1(piece->FirstParameter(), p, t0);
                    piece->D1(piece->LastParameter(), p, t1);
                    if (join) {
                        if (t0.Magnitude() <= 0 || lastTan.Magnitude() <= 0) return unsupported();
                        if (!join->Add(piece, std::max(BRep_Tool::Tolerance(we.CurrentVertex()), LINEAR_TOL) * 10, true)) return unsupported();
                    } else {
                        join.emplace(piece);
                    }
                    lastTan = t1;
                }
                if (!join) return unsupported();
                b = join->BSplineCurve();
            }
        } catch (const Standard_Failure&) {
            return unsupported();
        }
        if (b.IsNull()) return unsupported();
        spline::Curve c;
        c.degree = b->Degree();
        for (int i = 1; i <= b->NbPoles(); ++i) c.poles.push_back(uv(fromPnt(b->Pole(i))));
        if (b->IsRational())
            for (int i = 1; i <= b->NbPoles(); ++i) c.weights.push_back(b->Weight(i));
        for (int i = 1; i <= b->NbKnots(); ++i) {
            c.knots.push_back(b->Knot(i));
            c.mults.push_back(b->Multiplicity(i));
        }
        if (!spline::validate(c).empty()) return unsupported();
        Curve2 out;
        double extent = 0;
        for (const Point2& q : c.poles) extent = std::max(extent, (q - c.poles.front()).norm());
        if (extent <= LINEAR_TOL) {
            out.kind = Curve2::Kind::Point;
            out.p = c.poles.front();
            return out;
        }
        out.kind = Curve2::Kind::Spline;
        out.p1 = c.poles.front();
        out.p2 = c.poles.back();
        out.spline = std::move(c);
        return out;
    }

    template <class UV, class UV0>
    Curve2 projectEllipseEdgeOn(const Shape& s, const LogicalEdge& L, const UV& uv, const UV0& uv0, const Point3& C,
                                const Vec3& U, const Vec3& V, double a, double b) const {
        const Point2 p = a * uv0(U), q = b * uv0(V);
        const Point2 w = (p.norm() >= q.norm() ? p : q).normalized();
        const double pw = p.dot(w), qw = q.dot(w), R = std::hypot(pw, qw), ths = std::atan2(qw, pw);
        auto theta = [&](const Point3& P) {
            const Vec3 d = P - C;
            return std::atan2(d.dot(V) / b, d.dot(U) / a);
        };
        double tmin = -R, tmax = R;
        if (!L.ends.empty()) {
            tmin = 1e300, tmax = -1e300;
            for (int ke : L.edges) {
                BRepAdaptor_Curve ec(TopoDS::Edge(D(s).edges(ke + 1)));
                const double t0 = theta(fromPnt(ec.Value(ec.FirstParameter()))), t1 = theta(fromPnt(ec.Value(ec.LastParameter())));
                const double tm = theta(fromPnt(ec.Value((ec.FirstParameter() + ec.LastParameter()) / 2)));
                double from = t0, len = geom2::ccwSweep(t0, t1);
                if (geom2::ccwSweep(t0, tm) > len) from = t1, len = geom2::ccwSweep(t1, t0);
                for (const double t : {t0, t1}) tmin = std::min(tmin, R * std::cos(t - ths)), tmax = std::max(tmax, R * std::cos(t - ths));
                if (geom2::ccwSweep(from, ths) <= len) tmax = R;
                if (geom2::ccwSweep(from, ths + PI) <= len) tmin = -R;
            }
        }
        const Point2 c0 = uv(C), pa = c0 + tmin * w, pb = c0 + tmax * w;
        Curve2 c;
        if ((pb - pa).norm() <= LINEAR_TOL) {
            c.kind = Curve2::Kind::Point;
            c.p = pa;
        } else {
            c.kind = Curve2::Kind::Line;
            c.p1 = pa;
            c.p2 = pb;
        }
        return c;
    }

    template <class UV, class UV0>
    std::optional<Curve2> projectEllipse(const Shape& s, const LogicalEdge& L, const UV& uv, const UV0& uv0, const Point3& C,
                                         const Vec3& U, const Vec3& V, double a, double b) const {
        const Point2 p = a * uv0(U), q = b * uv0(V);
        const double th = 0.5 * std::atan2(2 * p.dot(q), p.squaredNorm() - q.squaredNorm());
        Point2 A = std::cos(th) * p + std::sin(th) * q, B = -std::sin(th) * p + std::cos(th) * q;
        if (A.norm() < B.norm()) std::swap(A, B);
        if (!(B.norm() > LINEAR_TOL)) return std::nullopt;
        Curve2 c;
        c.center = uv(C);
        c.radius = A.norm();
        c.minor = B.norm();
        c.angle = std::atan2(A.y(), A.x());
        if (L.ends.empty()) {
            c.kind = Curve2::Kind::Ellipse;
            return c;
        }
        const Point2 u(std::cos(c.angle), std::sin(c.angle)), v(-u.y(), u.x());
        auto param = [&](const Point2& x) {
            const Point2 d = x - c.center;
            return std::atan2(d.dot(v) / c.minor, d.dot(u) / c.radius);
        };
        Point2 sa = uv(vertexPoint(s, L.ends[0])), sb = uv(vertexPoint(s, L.ends[1]));
        BRepAdaptor_Curve mc(TopoDS::Edge(D(s).edges(L.edges[L.edges.size() / 2] + 1)));
        const Point2 m = uv(fromPnt(mc.Value((mc.FirstParameter() + mc.LastParameter()) / 2)));
        if (geom2::ccwSweep(param(sa), param(m)) > geom2::ccwSweep(param(sa), param(sb))) std::swap(sa, sb);
        c.kind = Curve2::Kind::EllipseArc;
        c.start = sa;
        c.end = sb;
        return c;
    }

    std::optional<gp_Elips> edgeEllipse(const Shape& s, const LogicalEdge& L) const {
        std::optional<gp_Elips> first;
        for (int ke : L.edges) {
            BRepAdaptor_Curve c(TopoDS::Edge(D(s).edges(ke + 1)));
            if (c.GetType() != GeomAbs_Ellipse) return std::nullopt;
            const gp_Elips el = c.Ellipse();
            if (!first) {
                first = el;
            } else if (el.Location().Distance(first->Location()) > LINEAR_TOL || std::abs(el.MajorRadius() - first->MajorRadius()) > LINEAR_TOL ||
                       std::abs(el.MinorRadius() - first->MinorRadius()) > LINEAR_TOL) {
                return std::nullopt;
            }
        }
        return first;
    }

    Result<Curve2> projectEdge(const Shape& s, int le, const Plane& pl, bool ellipses) const override {
        const CanonicalTopology& ct = topology(s);
        if (le < 0 || le >= static_cast<int>(ct.logicalEdges.size()))
            return Error("KERNEL_INVALID_INDEX").with("name", std::string("logicalEdge")).with("actual", static_cast<double>(le));
        auto uv = [&](const Point3& p) { return Point2((p - pl.origin).dot(pl.x), (p - pl.origin).dot(pl.y)); };
        const CurveInfo ci = edgeCurve(s, le);
        Curve2 c;
        if (ci.kind == CurveInfo::Kind::Line) {
            const Point2 a = uv(ci.p1), b = uv(ci.p2);
            if ((b - a).norm() <= LINEAR_TOL) {
                c.kind = Curve2::Kind::Point;
                c.p = a;
            } else {
                c.kind = Curve2::Kind::Line;
                c.p1 = a;
                c.p2 = b;
            }
            return c;
        }
        auto uv0 = [&](const Vec3& d) { return Point2(d.dot(pl.x), d.dot(pl.y)); };
        if (ci.kind == CurveInfo::Kind::Other && ellipses)
            if (const auto el = edgeEllipse(s, ct.logicalEdges.at(le))) {
                const Point3 C = fromPnt(el->Location());
                const Vec3 U = fromDir(el->XAxis().Direction()), V = fromDir(el->YAxis().Direction());
                if (auto c = projectEllipse(s, ct.logicalEdges.at(le), uv, uv0, C, U, V, el->MajorRadius(), el->MinorRadius())) return *c;
                return projectEllipseEdgeOn(s, ct.logicalEdges.at(le), uv, uv0, C, U, V, el->MajorRadius(), el->MinorRadius());
            }
        if (ci.kind == CurveInfo::Kind::Other) return projectSpline(s, ct.logicalEdges.at(le), uv, ellipses);
        if (ci.kind != CurveInfo::Kind::Circle) {
            if (ellipses) return projectSpline(s, ct.logicalEdges.at(le), uv, true);
            return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("curveType"));
        }
        const double cosang = std::min(1.0, std::abs(ci.axis.normalized().dot(pl.normal.normalized())));
        if (cosang <= std::sin(ANGULAR_TOL * 1e6)) {
            const Vec3 ax = ci.axis.normalized(), n = pl.normal.normalized();
            const Vec3 d = n.cross(ax).normalized(), e2 = ax.cross(d);
            auto theta = [&](const Point3& p) { const Vec3 v = p - ci.center; return std::atan2(v.dot(e2), v.dot(d)); };
            double tmin = -1, tmax = 1;
            if (!ci.closed) {
                const LogicalEdge& L = ct.logicalEdges.at(le);
                const OcctShape& sd = D(s);
                BRepAdaptor_Curve mc(TopoDS::Edge(sd.edges(L.edges[L.edges.size() / 2] + 1)));
                const double ta = theta(vertexPoint(s, L.ends[0])), tb = theta(vertexPoint(s, L.ends[1]));
                const double tm = theta(fromPnt(mc.Value((mc.FirstParameter() + mc.LastParameter()) / 2)));
                auto sweep = [](double from, double to) { return geom2::ccwSweep(from, to); };
                double from = ta, len = sweep(ta, tb);
                if (sweep(ta, tm) > len) from = tb, len = sweep(tb, ta);
                tmin = std::min(std::cos(ta), std::cos(tb));
                tmax = std::max(std::cos(ta), std::cos(tb));
                if (sweep(from, 0.0) <= len) tmax = 1;
                if (sweep(from, PI) <= len) tmin = -1;
            }
            const Point2 c0 = uv(ci.center), dir((d).dot(pl.x), (d).dot(pl.y));
            const Point2 a = c0 + ci.radius * tmin * dir, b = c0 + ci.radius * tmax * dir;
            if ((b - a).norm() <= LINEAR_TOL) {
                c.kind = Curve2::Kind::Point;
                c.p = a;
            } else {
                c.kind = Curve2::Kind::Line;
                c.p1 = a;
                c.p2 = b;
            }
            return c;
        }
        if (std::acos(cosang) > ANGULAR_TOL * 1e6) {
            if (ellipses) {
                const Vec3 ax = ci.axis.normalized(), U = pl.normal.normalized().cross(ax).normalized(), V = ax.cross(U);
                if (auto e = projectEllipse(s, ct.logicalEdges.at(le), uv, uv0, ci.center, U, V, ci.radius, ci.radius)) return *e;
            }
            return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("ellipseProjection"));
        }
        c.center = uv(ci.center);
        c.radius = ci.radius;
        if (ci.closed) {
            c.kind = Curve2::Kind::Circle;
            return c;
        }
        const LogicalEdge& L = ct.logicalEdges.at(le);
        Point2 a = uv(vertexPoint(s, L.ends[0])), b = uv(vertexPoint(s, L.ends[1]));
        const OcctShape& d = D(s);
        BRepAdaptor_Curve mc(TopoDS::Edge(d.edges(L.edges[L.edges.size() / 2] + 1)));
        const Point2 m = uv(fromPnt(mc.Value((mc.FirstParameter() + mc.LastParameter()) / 2)));
        auto ang = [&](const Point2& q) { return std::atan2(q.y() - c.center.y(), q.x() - c.center.x()); };
        auto sweep = [](double from, double to) { return geom2::ccwSweep(from, to); };
        if (sweep(ang(a), ang(m)) > sweep(ang(a), ang(b))) std::swap(a, b);
        c.kind = Curve2::Kind::Arc;
        c.start = a;
        c.end = b;
        return c;
    }

    Result<OpResult> transform(const Shape& s, const Motion& m, const Cancel* cancel = nullptr) const override {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        if (s.null() || (D(s).solids.empty() && D(s).sheets.empty())) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("operand"));
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                double dot = 0;
                for (int k = 0; k < 3; ++k) dot += m.r[k * 3 + i] * m.r[k * 3 + j];
                if (!std::isfinite(dot) || std::abs(dot - (i == j ? 1.0 : 0.0)) > 1e-9)
                    return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("motion"));
            }
        if (!m.t.allFinite()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("motion"));
        try {
            gp_Trsf t;
            t.SetValues(m.r[0], m.r[1], m.r[2], m.t.x(), m.r[3], m.r[4], m.r[5], m.t.y(), m.r[6], m.r[7], m.r[8], m.t.z());
            BRepBuilderAPI_Transform op(D(s).shape, t, true);
            if (!op.IsDone()) return Error("KERNEL_INTERNAL").with("name", std::string("transform")).with("detail", std::string("transform not done"));
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            auto sd = makeBodyData(op.Shape());
            OpResult r;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            const OcctShape& in = D(s);
            for (int f = 1; f <= in.faces.Extent(); ++f) {
                const int fi = sd->faces.FindIndex(op.ModifiedShape(in.faces(f)));
                if (fi <= 0) continue;
                Origin o;
                o.kind = Origin::Kind::FromFace;
                o.input = {0, f - 1};
                r.history.faceOrigins[fi - 1].push_back(o);
            }
            r.shape = wrap(sd);
            if (!checkValidity(r.shape).valid) return Error("KERNEL_RESULT_INVALID").with("name", std::string("transform"));
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            return r;
        } catch (...) {
            throw;
        }
    }

    Result<OpResult> shell(const Shape& body, const std::vector<int>& removeFaces, double thickness, bool outward,
                           const Cancel* cancel) const override {
        auto r = shellByJoin(body, removeFaces, thickness, outward, cancel);
        if (outward) return r;
        if (!r && r.error().code != "KERNEL_SHELL_FAILED") return r;
        if (r && !shellIncomplete(body, *r, removeFaces, thickness)) return r;
        Error main = r ? shellFailure("join", "incomplete") : r.error();
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        auto e = shellByErosion(body, removeFaces, thickness, cancel);
        if (e) return e;
        if (e.error().code != "KERNEL_SHELL_FAILED") return e;
        if (const auto* dt = e.error().stringParam("detail")) main.with("fallback", *dt);
        return main;
    }

    static Error shellFailure(const char* method, const std::string& detail) {
        Error e("KERNEL_SHELL_FAILED");
        e.with("method", std::string(method)).with("detail", detail);
        return e;
    }

    std::optional<std::string> shellDefect(const Shape& body, const Shape& res, const std::vector<int>& removeFaces, double t,
                                           bool outward) const {
        return shellResultDefect(*this, body, res, removeFaces, t, outward);
    }

    bool shellIncomplete(const Shape& body, const OpResult& res, const std::vector<int>& removeFaces, double t) const {
        const OcctShape& d = D(body);
        const OcctShape& rd = D(res.shape);
        if (rd.solids.size() != 1) return true;
        auto inside = [](const TopoDS_Shape& solid, const Point3& q) {
            BRepClass3d_SolidClassifier cls(solid, toPnt(q), 1e-7);
            return cls.State() == TopAbs_IN;
        };
        std::vector<int> kept;
        for (int f = 0; f < d.faces.Extent(); ++f)
            if (std::find(removeFaces.begin(), removeFaces.end(), f) == removeFaces.end()) kept.push_back(f);
        for (int f : kept) {
            const auto ip = faceInteriorPoint(TopoDS::Face(d.faces(f + 1)));
            if (!ip || ip->second < 1.5 * t) continue;
            const Point3 p = ip->first;
            const Vec3 n = faceNormalAt(body, f, p);
            const Point3 wall = p - 0.5 * t * n, deep = p - 1.5 * t * n;
            if (inside(d.solids.front(), wall) && !inside(rd.solids.front(), wall)) return true;
            if (!inside(d.solids.front(), deep)) continue;
            bool remote = true;
            for (int g : kept)
                if (distanceToFace(body, g, deep) < 1.2 * t) {
                    remote = false;
                    break;
                }
            if (remote && inside(rd.solids.front(), deep)) return true;
        }
        return false;
    }

    static std::vector<std::pair<Point3, double>> faceGridPoints(const TopoDS_Face& F) {
        double u0 = 0, u1 = 0, v0 = 0, v1 = 0;
        BRepTools::UVBounds(F, u0, u1, v0, v1);
        BRepTopAdaptor_FClass2d cls(F, 1e-9);
        BRepAdaptor_Surface surf(F, false);
        std::vector<std::pair<Point3, double>> out;
        constexpr int N = 5;
        for (int i = 1; i < N; ++i)
            for (int j = 1; j < N; ++j) {
                const double u = u0 + (u1 - u0) * i / N, v = v0 + (v1 - v0) * j / N;
                if (cls.Perform(gp_Pnt2d(u, v)) != TopAbs_IN) continue;
                const gp_Pnt P = surf.Value(u, v);
                double clear = 1e300;
                const TopoDS_Vertex V = BRepBuilderAPI_MakeVertex(P).Vertex();
                for (TopExp_Explorer ex(F, TopAbs_EDGE); ex.More(); ex.Next()) {
                    BRepExtrema_DistShapeShape ds(V, ex.Current());
                    if (ds.IsDone()) clear = std::min(clear, ds.Value());
                }
                out.emplace_back(fromPnt(P), clear);
            }
        return out;
    }

    static std::optional<std::pair<Point3, double>> faceInteriorPoint(const TopoDS_Face& F) {
        std::optional<std::pair<Point3, double>> best;
        for (const auto& p : faceGridPoints(F))
            if (!best || p.second > best->second) best = p;
        return best;
    }

    Result<OpResult> shellByErosion(const Shape& body, const std::vector<int>& removeFaces, double t, const Cancel* cancel) const {
        const std::shared_ptr<OcctShape> own = topologyCopy(body);
        const OcctShape& d = own ? *own : D(body);
        auto removed = [&](int f) { return std::find(removeFaces.begin(), removeFaces.end(), f) != removeFaces.end(); };
        const CanonicalTopology& ct = topology(body);
        std::map<int, int> logicalOf;
        for (size_t le = 0; le < ct.logicalEdges.size(); ++le)
            for (int ke : ct.logicalEdges[le].edges) logicalOf[ke] = static_cast<int>(le);
        try {
            std::vector<TopoDS_Shape> tools;
            std::vector<std::pair<TopoDS_Face, Origin>> toolFaces;
            for (int f = 0; f < d.faces.Extent(); ++f) {
                if (removed(f)) continue;
                if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
                const TopoDS_Face& F = TopoDS::Face(d.faces(f + 1));
                TopoDS_Shape slab;
                if (BRepAdaptor_Surface(F, false).GetType() == GeomAbs_Plane) {
                    const Vec3 n = faceNormalAt(body, f, faceCentroid(body, f));
                    TopoDS_Face base = F;
                    base.Orientation(TopAbs_FORWARD);
                    BRepPrimAPI_MakePrism prism(base, toVec(-t * n), true);
                    if (!prism.IsDone()) return shellFailure("erosion", "kernelFailure");
                    slab = prism.Shape();
                } else {
                    BRepOffsetAPI_MakeThickSolid mk;
                    mk.MakeThickSolidBySimple(F, -t);
                    mk.Build();
                    if (!mk.IsDone()) return shellFailure("erosion", "kernelFailure");
                    const auto ss = solidsOf(mk.Shape());
                    if (ss.size() != 1) return shellFailure("erosion", "kernelFailure");
                    slab = ss.front();
                }
                GProp_GProps g;
                BRepGProp::VolumeProperties(slab, g);
                if (!(std::abs(g.Mass()) > 0)) return shellFailure("erosion", "kernelFailure");
                if (g.Mass() < 0) slab.Reverse();
                tools.push_back(slab);
                for (TopExp_Explorer ex(slab, TopAbs_FACE); ex.More(); ex.Next()) {
                    const TopoDS_Face& sf = TopoDS::Face(ex.Current());
                    GProp_GProps sg;
                    BRepGProp::SurfaceProperties(sf, sg);
                    const double dist = distanceToFace(body, f, fromPnt(sg.CentreOfMass()));
                    if (dist <= 0.75 * t) continue;
                    Origin o;
                    o.kind = Origin::Kind::Offset;
                    o.input = {0, f};
                    toolFaces.push_back({sf, o});
                }
            }
            std::set<int> corners;
            for (int ke = 0; ke < d.edges.Extent(); ++ke) {
                const auto& ef = d.edgeFaces[size_t(ke)];
                if (ef.size() != 2 || ef[0] == ef[1] || removed(ef[0]) || removed(ef[1]) || !logicalOf.count(ke)) continue;
                const TopoDS_Edge& E = TopoDS::Edge(d.edges(ke + 1));
                BRepAdaptor_Curve c(E);
                const double um = 0.5 * (c.FirstParameter() + c.LastParameter());
                gp_Pnt P;
                gp_Vec T;
                c.D1(um, P, T);
                if (T.Magnitude() < 1e-12) continue;
                T.Normalize();
                const Vec3 nA = faceNormalAt(body, ef[0], fromPnt(P)), nB = faceNormalAt(body, ef[1], fromPnt(P));
                Vec3 dA = nA.cross(Vec3(T.X(), T.Y(), T.Z()));
                if (dA.norm() < 1e-12) continue;
                dA.normalize();
                const double eps = 1e-3 * std::max(1.0, t);
                if (distanceToFace(body, ef[0], fromPnt(P) + eps * dA) > distanceToFace(body, ef[0], fromPnt(P) - eps * dA)) dA = -dA;
                if (nB.dot(dA) <= KERNEL_SHELL_CONCAVE_TOL) continue;
                TopoDS_Shape tube;
                if (c.GetType() == GeomAbs_Line) {
                    const gp_Pnt a = c.Value(c.FirstParameter()), b = c.Value(c.LastParameter());
                    const double len = a.Distance(b);
                    if (len < KERNEL_MIN_DIMENSION) continue;
                    tube = BRepPrimAPI_MakeCylinder(gp_Ax2(a, gp_Dir(gp_Vec(a, b))), t, len).Shape();
                } else if (c.GetType() == GeomAbs_Circle) {
                    const gp_Circ circ = c.Circle();
                    const double u0 = c.FirstParameter(), u1 = c.LastParameter();
                    gp_Ax2 ax = circ.Position();
                    ax.Rotate(ax.Axis(), u0);
                    const double ang = u1 - u0;
                    tube = ang >= 2 * PI - 1e-9 ? BRepPrimAPI_MakeTorus(ax, circ.Radius(), t).Shape()
                                                : BRepPrimAPI_MakeTorus(ax, circ.Radius(), t, ang).Shape();
                } else {
                    const gp_Circ prof(gp_Ax2(c.Value(c.FirstParameter()), gp_Dir(c.DN(c.FirstParameter(), 1))), t);
                    const TopoDS_Face pf = BRepBuilderAPI_MakeFace(BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(prof).Edge()).Wire()).Face();
                    BRepOffsetAPI_MakePipe pipe(BRepBuilderAPI_MakeWire(E).Wire(), pf);
                    if (!occt::buildCancellable(pipe, cancel)) return Error("KERNEL_CANCELLED");
                    if (!pipe.IsDone()) return shellFailure("erosion", "kernelFailure");
                    tube = pipe.Shape();
                }
                tools.push_back(tube);
                Origin o;
                o.kind = Origin::Kind::FromEdge;
                o.edges = {logicalOf[ke]};
                for (TopExp_Explorer ex(tube, TopAbs_FACE); ex.More(); ex.Next()) toolFaces.push_back({TopoDS::Face(ex.Current()), o});
                corners.insert(d.edgeVerts[size_t(ke)].first);
                corners.insert(d.edgeVerts[size_t(ke)].second);
            }
            for (int v : corners) {
                if (v < 0) continue;
                const TopoDS_Shape ball = BRepPrimAPI_MakeSphere(BRep_Tool::Pnt(TopoDS::Vertex(d.vertices(v + 1))), t).Shape();
                tools.push_back(ball);
                Origin o;
                o.kind = Origin::Kind::FromVertex;
                o.vertex = v;
                for (TopExp_Explorer ex(ball, TopAbs_FACE); ex.More(); ex.Next()) toolFaces.push_back({TopoDS::Face(ex.Current()), o});
            }
            TopoDS_Shape cavity = d.solids.front();
            auto cutCancellable = [&](const TopoDS_Shape& a, const TopoDS_Shape& b, TopoDS_Shape& out) -> std::optional<Error> {
                std::optional<BRepAlgoAPI_Cut> cut;
                if (!occt::runCancellable(cancel, [&](const Message_ProgressRange& range) { cut.emplace(a, b, range); }))
                    return Error("KERNEL_CANCELLED");
                if (!cut->IsDone()) return shellFailure("erosion", "kernelFailure");
                out = cut->Shape();
                return std::nullopt;
            };
            for (const TopoDS_Shape& tool : tools)
                if (auto e = cutCancellable(cavity, tool, cavity)) return *e;
            TopoDS_Shape wall;
            if (auto e = cutCancellable(d.solids.front(), cavity, wall)) return *e;
            const auto solids = solidsOf(wall);
            if (solids.size() != 1) return shellFailure("erosion", "notSingleSolid");
            auto sd = makeShapeData(solids);
            OpResult r;
            r.shape = wrap(sd);
            if (const auto defect = shellDefect(body, r.shape, removeFaces, t, false)) return shellFailure("erosion", *defect);
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            std::vector<bool> bodyFaceUsed(size_t(d.faces.Extent()), false);
            auto onFace = [](const TopoDS_Shape& face, const gp_Pnt& q) {
                BRepExtrema_DistShapeShape ds(BRepBuilderAPI_MakeVertex(q).Vertex(), face);
                return ds.IsDone() && ds.Value() <= KERNEL_SHELL_MATCH_TOL;
            };
            for (int fi = 0; fi < sd->faces.Extent(); ++fi) {
                const auto ip = faceInteriorPoint(TopoDS::Face(sd->faces(fi + 1)));
                const gp_Pnt q = toPnt(ip ? ip->first : faceCentroid(r.shape, fi));
                const Vec3 nr = faceNormalAt(r.shape, fi, fromPnt(q));
                auto& origins = r.history.faceOrigins[size_t(fi)];
                for (int f = 0; f < d.faces.Extent() && origins.empty(); ++f) {
                    if (removed(f) || !onFace(d.faces(f + 1), q) || faceNormalAt(body, f, fromPnt(q)).dot(nr) < 1 - 1e-6) continue;
                    Origin o;
                    o.kind = Origin::Kind::FromFace;
                    o.input = {0, f};
                    o.modified = !sd->faces(fi + 1).IsSame(d.faces(f + 1));
                    origins.push_back(o);
                    bodyFaceUsed[size_t(f)] = true;
                }
                for (const auto& [tf, o] : toolFaces) {
                    if (!origins.empty()) break;
                    if (onFace(tf, q)) origins.push_back(o);
                }
            }
            for (int f = 0; f < d.faces.Extent(); ++f)
                if (!bodyFaceUsed[size_t(f)]) r.history.deletedFaces.push_back({0, f});
            assignRimFaces(body, removeFaces, r);
            const OcctShape* inputs[1] = {&d};
            recoverHistory(*sd, inputs, 1, r, false);
            return r;
        } catch (const Standard_Failure&) {
            return shellFailure("erosion", "kernelFailure");
        }
    }

    void assignRimFaces(const Shape& body, const std::vector<int>& removeFaces, OpResult& r) const {
        const OcctShape& d = D(body);
        for (size_t fi = 0; fi < r.history.faceOrigins.size(); ++fi) {
            if (!r.history.faceOrigins[fi].empty()) continue;
            const Point3 c = faceCentroid(r.shape, static_cast<int>(fi));
            for (int f : removeFaces) {
                GeomAPI_ProjectPointOnSurf proj(toPnt(c), BRep_Tool::Surface(TopoDS::Face(d.faces(f + 1))));
                if (proj.NbPoints() == 0 || proj.LowerDistance() > KERNEL_SHELL_RIM_TOL) continue;
                if (faceNormalAt(r.shape, static_cast<int>(fi), c).dot(faceNormalAt(body, f, c)) < 1 - 1e-9) continue;
                Origin o;
                o.kind = Origin::Kind::FromFace;
                o.input = {0, f};
                o.modified = true;
                r.history.faceOrigins[fi].push_back(o);
                auto& del = r.history.deletedFaces;
                del.erase(std::remove(del.begin(), del.end(), InputFace{0, f}), del.end());
                break;
            }
        }
    }

    Result<OpResult> shellByJoin(const Shape& body, const std::vector<int>& removeFaces, double thickness, bool outward,
                                 const Cancel* cancel) const {
        if (body.null() || D(body).solids.size() != 1) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("operand"));
        const std::shared_ptr<OcctShape> own = topologyCopy(body);
        const OcctShape& d = own ? *own : D(body);
        for (int f : removeFaces)
            if (f < 0 || f >= d.faces.Extent())
                return Error("KERNEL_INVALID_INDEX").with("name", std::string("face")).with("actual", static_cast<double>(f));
        if (!(thickness >= KERNEL_MIN_DIMENSION && thickness <= KERNEL_MAX_COORD))
            return Error("KERNEL_INVALID_DIMENSION").with("name", std::string("thickness")).with("actual", thickness)
                .with("expected", thickness > KERNEL_MAX_COORD ? KERNEL_MAX_COORD : KERNEL_MIN_DIMENSION);
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        try {
            NCollection_List<TopoDS_Shape> closing;
            for (int f : removeFaces) closing.Append(d.faces(f + 1));
            BRepOffsetAPI_MakeThickSolid mk;
            if (!occt::runCancellable(cancel, [&](const Message_ProgressRange& range) {
                    mk.MakeThickSolidByJoin(d.solids.front(), closing, outward ? thickness : -thickness, 1e-6, BRepOffset_Skin, false,
                                            false, GeomAbs_Intersection,  false, range);
                }))
                return Error("KERNEL_CANCELLED");
            mk.Build();
            if (!mk.IsDone()) return shellFailure("join", "kernelFailure");
            const auto solids = solidsOf(mk.Shape());
            if (solids.size() != 1) return shellFailure("join", "notSingleSolid");
            auto sd = makeShapeData(solids);
            if (const auto defect = shellDefect(body, wrap(sd), removeFaces, thickness, outward)) return shellFailure("join", *defect);
            OpResult r;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            occt::recordFaceHistory(mk, d.faces, 0, sd->faces, r, occt::FaceHistoryMode::Standard, [&](int f) {
                return std::find(removeFaces.begin(), removeFaces.end(), f) != removeFaces.end();
            });
            for (int f = 1; f <= d.faces.Extent(); ++f) {
                const TopoDS_Shape& F = d.faces(f);
                for (const TopoDS_Shape& g : mk.Generated(F)) {
                    const int fi = sd->faces.FindIndex(g);
                    if (fi <= 0) continue;
                    Origin o;
                    o.kind = Origin::Kind::Offset;
                    o.input = {0, f - 1};
                    r.history.faceOrigins[fi - 1].push_back(o);
                }
            }
            occt::recordEdgeFaces(mk, topology(body), d.edges, sd->faces, 0, r);
            r.shape = wrap(sd);
            assignRimFaces(body, removeFaces, r);
            const OcctShape* inputs[1] = {&d};
            recoverHistory(*sd, inputs, 1, r, false);
            return r;
        } catch (const Standard_Failure&) {
            return shellFailure("join", "kernelFailure");
        }
    }

    Result<OpResult> draft(const Shape& body, const std::vector<int>& faces, const Point3& neutralPoint, const Vec3& pull, double angle,
                           const Cancel* cancel) const override {
        if (body.null() || D(body).solids.size() != 1) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("operand"));
        if (faces.empty()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("faces"));
        const OcctShape& d = D(body);
        for (int f : faces)
            if (f < 0 || f >= d.faces.Extent())
                return Error("KERNEL_INVALID_INDEX").with("name", std::string("face")).with("actual", static_cast<double>(f));
        if (!pull.allFinite() || !occt::isUnit(pull)) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("axis"));
        if (!(angle >= KERNEL_MIN_ANGLE && angle <= PI / 2 - KERNEL_MIN_ANGLE))
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("angle"));
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        try {
            BRepOffsetAPI_DraftAngle mk(d.solids.front());
            const gp_Dir dir(pull.x(), pull.y(), pull.z());
            const gp_Pln neutral(toPnt(neutralPoint), dir);
            for (int f : faces) {
                mk.Add(TopoDS::Face(d.faces(f + 1)), dir, angle, neutral);
                if (!mk.AddDone()) return draftFailure("faceNotDraftable");
            }
            if (!occt::buildCancellable(mk, cancel)) return Error("KERNEL_CANCELLED");
            if (!mk.IsDone()) return draftFailure("kernelFailure");
            const auto solids = solidsOf(mk.Shape());
            if (solids.size() != 1) return draftFailure("selfIntersection");
            auto sd = makeShapeData(solids);
            if (!(volume(wrap(sd)) > 0) || !checkValidity(wrap(sd)).valid) return draftFailure("selfIntersection");
            OpResult r;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            occt::recordFaceHistory(mk, d.faces, 0, sd->faces, r, occt::FaceHistoryMode::ModifiedShape);
            const OcctShape* inputs[1] = {&d};
            recoverHistory(*sd, inputs, 1, r);
            r.shape = wrap(sd);
            return r;
        } catch (const Standard_Failure&) {
            return draftFailure("kernelFailure");
        }
    }

    static Error draftFailure(const std::string& detail) {
        Error e("KERNEL_DRAFT_FAILED");
        e.with("detail", detail);
        return e;
    }

    Result<Shape> unifyFaces(const Shape& s) const override {
        const auto solids = D(s).solids;
        if (solids.size() != 1) return s;
        try {
            ShapeUpgrade_UnifySameDomain unify(solids.front(), true, true, false);
            unify.Build();
            TopoDS_Shape merged = unify.Shape();
            if (sharesSurfaceAcrossEdge(merged)) {
                ShapeFix_Shape fix(merged);
                fix.Perform();
                ShapeUpgrade_UnifySameDomain again(fix.Shape(), true, true, false);
                again.Build();
                TopTools_IndexedMapOfShape f0, f1;
                TopExp::MapShapes(merged, TopAbs_FACE, f0);
                TopExp::MapShapes(again.Shape(), TopAbs_FACE, f1);
                if (f1.Extent() < f0.Extent() && solidsOf(again.Shape()).size() == 1) merged = again.Shape();
            }
            const auto out = solidsOf(merged);
            if (out.size() != 1) return s;
            Shape r = wrap(makeShapeData(out));
            return checkValidity(r).valid ? r : s;
        } catch (const Standard_Failure&) {
            return s;
        }
    }

    Result<CanonicalFaces> canonicalFaces(const Shape& s, double tolerance) const override {
        CanonicalFaces out{s, 0, 0};
        const auto solids = D(s).solids;
        if (solids.size() != 1 || !(tolerance > 0)) return out;
        try {
            BRepTools_ReShape reshape;
            BRep_Builder B;
            int replaced = 0;
            double maxGap = 0;
            for (TopExp_Explorer ex(solids.front(), TopAbs_FACE); ex.More(); ex.Next()) {
                const TopoDS_Face F = TopoDS::Face(ex.Current());
                TopLoc_Location loc;
                const occ::handle<Geom_Surface> S = BRep_Tool::Surface(F, loc);
                if (S.IsNull()) continue;
                occ::handle<Geom_Surface> base = S;
                if (auto tr = occ::handle<Geom_RectangularTrimmedSurface>::DownCast(S); !tr.IsNull()) base = tr->BasisSurface();
                const GeomAbs_SurfaceType st = GeomAdaptor_Surface(base).GetType();
                if (st == GeomAbs_Plane || st == GeomAbs_Cylinder || st == GeomAbs_Cone || st == GeomAbs_Sphere || st == GeomAbs_Torus) continue;
                GeomConvert_SurfToAnaSurf conv(base);
                const occ::handle<Geom_Surface> a = conv.ConvertToAnalytical(tolerance);
                if (a.IsNull() || !(conv.Gap() <= tolerance)) continue;
                double u0 = 0, u1 = 0, v0 = 0, v1 = 0;
                BRepTools::UVBounds(F, u0, u1, v0, v1);
                GeomLProp_SLProps po(S, (u0 + u1) / 2, (v0 + v1) / 2, 1, Precision::Confusion());
                if (!po.IsNormalDefined()) continue;
                GeomAPI_ProjectPointOnSurf proj(po.Value(), a);
                if (proj.NbPoints() < 1) continue;
                double ua = 0, va = 0;
                proj.LowerDistanceParameters(ua, va);
                GeomLProp_SLProps pn(a, ua, va, 1, Precision::Confusion());
                if (!pn.IsNormalDefined()) continue;
                const bool flip = po.Normal().Dot(pn.Normal()) < 0;
                TopoDS_Face nf;
                B.MakeFace(nf, a, loc, std::max(BRep_Tool::Tolerance(F), conv.Gap()));
                for (TopoDS_Iterator w(F.Oriented(TopAbs_FORWARD)); w.More(); w.Next()) B.Add(nf, flip ? w.Value().Reversed() : w.Value());
                nf.Orientation(flip ? TopAbs::Reverse(F.Orientation()) : F.Orientation());
                reshape.Replace(F, nf);
                ++replaced;
                maxGap = std::max(maxGap, conv.Gap());
            }
            if (replaced == 0) return out;
            ShapeFix_Shape fix(reshape.Apply(solids.front()));
            fix.Perform();
            const auto res = solidsOf(fix.Shape());
            if (res.size() != 1) return out;
            Shape r = wrap(makeShapeData(res));
            if (!checkValidity(r).valid) return out;
            return CanonicalFaces{r, replaced, maxGap};
        } catch (const Standard_Failure&) {
            return out;
        }
    }

    Result<OpResult> removeFaces(const Shape& body, const std::vector<int>& faces, const Cancel* cancel) const override {
        if (body.null() || D(body).solids.size() != 1) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("operand"));
        if (faces.empty()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("faces"));
        const OcctShape& d = D(body);
        for (int f : faces)
            if (f < 0 || f >= d.faces.Extent())
                return Error("KERNEL_INVALID_INDEX").with("name", std::string("face")).with("actual", static_cast<double>(f));
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        try {
            BRepAlgoAPI_Defeaturing mk;
            mk.SetShape(d.solids.front());
            for (int f : faces) mk.AddFaceToRemove(d.faces(f + 1));
            mk.SetRunParallel(occtParallel());
            mk.SetToFillHistory(true);
            CancelIndicator progress(cancel);
            mk.Build(progress.Start());
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            if (!mk.IsDone() || mk.HasErrors()) return Error("KERNEL_REMOVE_FACES_FAILED");
            const auto solids = solidsOf(mk.Shape());
            if (solids.size() != 1) return Error("KERNEL_REMOVE_FACES_FAILED");
            auto sd = makeShapeData(solids);
            if (!(volume(wrap(sd)) > 0) || !checkValidity(wrap(sd)).valid) return Error("KERNEL_REMOVE_FACES_FAILED");
            OpResult r;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            const std::set<int> removed(faces.begin(), faces.end());
            occt::recordFaceHistory(mk, d.faces, 0, sd->faces, r, occt::FaceHistoryMode::UnchangedIfNoModified,
                                    [&](int f) { return removed.count(f) > 0; });
            const OcctShape* inputs[1] = {&d};
            recoverHistory(*sd, inputs, 1, r);
            r.shape = wrap(sd);
            return r;
        } catch (const Standard_Failure&) {
            return Error("KERNEL_REMOVE_FACES_FAILED");
        }
    }

    template <class UV>
    static std::optional<Curve2> fitSectionCurve(const BRepAdaptor_Curve& c, UV uv) {
        const double t0 = c.FirstParameter(), t1 = c.LastParameter();
        std::vector<Point2> q;
        for (int i = 0; i <= KERNEL_SECTION_FIT_SAMPLES; ++i) q.push_back(uv(c.Value(t0 + (t1 - t0) * i / KERNEL_SECTION_FIT_SAMPLES)));
        const Point2 a = q.front(), b = q.back(), m = q[q.size() / 2];
        const bool closed = (a - b).norm() <= KERNEL_SECTION_FIT_TOL;
        Curve2 k;
        if (!closed && (b - a).norm() > KERNEL_SECTION_FIT_TOL) {
            const Vec2 u = (b - a).normalized();
            double dev = 0;
            for (const auto& p : q) dev = std::max(dev, std::abs(u.x() * (p - a).y() - u.y() * (p - a).x()));
            if (dev <= KERNEL_SECTION_FIT_TOL) {
                k.kind = Curve2::Kind::Line;
                k.p1 = a, k.p2 = b;
                return k;
            }
        }
        const Point2 p1 = a, p2 = closed ? q[q.size() / 3] : m, p3 = closed ? q[2 * q.size() / 3] : b;
        const double d = 2 * (p1.x() * (p2.y() - p3.y()) + p2.x() * (p3.y() - p1.y()) + p3.x() * (p1.y() - p2.y()));
        if (std::abs(d) < 1e-12) return std::nullopt;
        const double s1 = p1.squaredNorm(), s2 = p2.squaredNorm(), s3 = p3.squaredNorm();
        const Point2 ctr((s1 * (p2.y() - p3.y()) + s2 * (p3.y() - p1.y()) + s3 * (p1.y() - p2.y())) / d,
                         (s1 * (p3.x() - p2.x()) + s2 * (p1.x() - p3.x()) + s3 * (p2.x() - p1.x())) / d);
        double r = 0;
        for (const auto& p : q) r += (p - ctr).norm();
        r /= double(q.size());
        for (const auto& p : q)
            if (std::abs((p - ctr).norm() - r) > KERNEL_SECTION_FIT_TOL) return std::nullopt;
        k.center = ctr;
        k.radius = r;
        if (closed) {
            k.kind = Curve2::Kind::Circle;
            return k;
        }
        auto ang = [&](const Point2& p) { return std::atan2(p.y() - ctr.y(), p.x() - ctr.x()); };
        auto sweep = [](double from, double to) { return geom2::ccwSweep(from, to); };
        k.kind = Curve2::Kind::Arc;
        k.start = a, k.end = b;
        if (sweep(ang(a), ang(m)) > sweep(ang(a), ang(b))) std::swap(k.start, k.end);
        return k;
    }

    template <class UV>
    static std::optional<Curve2> sectionSpline(const TopoDS_Edge& e, UV uv, std::optional<std::pair<double, double>> range = {}) {
        double f = 0, l = 0;
        const Handle(Geom_Curve) gc = BRep_Tool::Curve(e, f, l);
        if (range) f = range->first, l = range->second;
        if (gc.IsNull() || !(l > f)) return std::nullopt;
        Handle(Geom_BSplineCurve) b;
        try {
            b = GeomConvert::CurveToBSplineCurve(new Geom_TrimmedCurve(gc, f, l));
            if (!b.IsNull() && b->IsPeriodic()) b->SetNotPeriodic();
        } catch (const Standard_Failure&) {
            return std::nullopt;
        }
        if (b.IsNull()) return std::nullopt;
        spline::Curve c;
        c.degree = b->Degree();
        for (int i = 1; i <= b->NbPoles(); ++i) c.poles.push_back(uv(b->Pole(i)));
        if (b->IsRational())
            for (int i = 1; i <= b->NbPoles(); ++i) c.weights.push_back(b->Weight(i));
        for (int i = 1; i <= b->NbKnots(); ++i) {
            c.knots.push_back(b->Knot(i));
            c.mults.push_back(b->Multiplicity(i));
        }
        if (!spline::validate(c).empty()) return std::nullopt;
        Curve2 k;
        k.kind = Curve2::Kind::Spline;
        k.p1 = c.poles.front();
        k.p2 = c.poles.back();
        k.spline = std::move(c);
        return k;
    }

    Result<std::vector<Curve2>> planeSection(const Shape& s, const Plane& pl, bool splines) const override {
        std::vector<Curve2> out;
        if (s.null() || D(s).shape.IsNull()) return out;
        auto uv = [&](const gp_Pnt& p) { const Point3 q = fromPnt(p); return Point2((q - pl.origin).dot(pl.x), (q - pl.origin).dot(pl.y)); };
        try {
            BRepAlgoAPI_Section sec(D(s).shape, gp_Pln(toPnt(pl.origin), toDir(pl.normal)), false);
            sec.Approximation(false);
            sec.ComputePCurveOn1(false);
            sec.ComputePCurveOn2(false);
            sec.Build();
            if (!sec.IsDone()) return Error("KERNEL_SECTION_FAILED").with("detail", std::string("not done"));
            for (TopExp_Explorer ex(sec.Shape(), TopAbs_EDGE); ex.More(); ex.Next()) {
                const TopoDS_Edge& e = TopoDS::Edge(ex.Current());
                if (BRep_Tool::Degenerated(e)) continue;
                BRepAdaptor_Curve c(e);
                TopoDS_Vertex v1, v2;
                TopExp::Vertices(e, v1, v2, true);
                const gp_Pnt a = BRep_Tool::Pnt(v1), b = BRep_Tool::Pnt(v2);
                Curve2 k;
                if (c.GetType() == GeomAbs_Line) {
                    if (a.Distance(b) <= LINEAR_TOL) continue;
                    k.kind = Curve2::Kind::Line;
                    k.p1 = uv(a);
                    k.p2 = uv(b);
                } else if (c.GetType() == GeomAbs_Circle) {
                    const gp_Circ ci = c.Circle();
                    k.center = uv(ci.Location());
                    k.radius = ci.Radius();
                    const double span = std::abs(c.LastParameter() - c.FirstParameter());
                    if (a.Distance(b) <= LINEAR_TOL && span > PI) {
                        k.kind = Curve2::Kind::Circle;
                    } else {
                        Point2 p1 = uv(a), p2 = uv(b);
                        const Point2 m = uv(c.Value((c.FirstParameter() + c.LastParameter()) / 2));
                        auto ang = [&](const Point2& q) { return std::atan2(q.y() - k.center.y(), q.x() - k.center.x()); };
                        auto sweep = [](double from, double to) { return geom2::ccwSweep(from, to); };
                        if (sweep(ang(p1), ang(m)) > sweep(ang(p1), ang(p2))) std::swap(p1, p2);
                        k.kind = Curve2::Kind::Arc;
                        k.start = p1;
                        k.end = p2;
                    }
                } else {
                    auto fit = fitSectionCurve(c, uv);
                    const bool curveKind = c.GetType() == GeomAbs_BSplineCurve || c.GetType() == GeomAbs_BezierCurve || c.GetType() == GeomAbs_Ellipse ||
                                           c.GetType() == GeomAbs_Hyperbola || c.GetType() == GeomAbs_Parabola;
                    if (!fit && splines && curveKind && a.Distance(b) <= LINEAR_TOL) {
                        const double f = c.FirstParameter(), l = c.LastParameter(), m = (f + l) / 2;
                        auto h1 = sectionSpline(e, uv, std::make_pair(f, m)), h2 = sectionSpline(e, uv, std::make_pair(m, l));
                        if (h1 && h2) {
                            out.push_back(*h1);
                            out.push_back(*h2);
                            continue;
                        }
                    }
                    if (!fit && splines && curveKind) fit = sectionSpline(e, uv);
                    if (!fit) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("curveType")).with("actual", double(c.GetType()));
                    k = *fit;
                }
                out.push_back(k);
            }
        } catch (const Standard_Failure&) {
            return Error("KERNEL_SECTION_FAILED").with("detail", std::string("exception"));
        }
        return out;
    }

    Result<OpResult> loft(const std::vector<Profile>& sectionsIn, const Cancel* cancel) const override {
        if (sectionsIn.size() < 2) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("sections"));
        std::vector<Profile> sections;
        for (const auto& s : sectionsIn) {
            Profile p;
            auto info = validateProfile(s, &p);
            if (!info) return info.error();
            if (!p.holes.empty()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("sections"));
            sections.push_back(p);
        }
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        try {
            BRepOffsetAPI_ThruSections ts(true, false, 1e-6);
            std::vector<std::pair<TopoDS_Shape, SegmentId>> firstEdges;
            std::vector<TopoDS_Wire> wires;
            bool starts = false;
            for (size_t i = 0; i < sections.size(); ++i) {
                auto bf = buildFace(sections[i]);
                if (!bf) return Error("KERNEL_LOFT_FAILED");
                TopoDS_Wire w = BRepTools::OuterWire(bf->face);
                if (i > 0 && sections[i].plane.normal.dot(sections[0].plane.normal) < 0) w.Reverse();
                if (i == 0) firstEdges = bf->edgeIds;
                if (const auto& st = sectionsIn[i].start) {
                    starts = true;
                    std::vector<TopoDS_Edge> edges;
                    size_t first = 0;
                    double best = std::numeric_limits<double>::infinity();
                    for (BRepTools_WireExplorer ex(w); ex.More(); ex.Next()) {
                        const gp_Pnt q = BRep_Tool::Pnt(ex.CurrentVertex());
                        const double dist = (Point3(q.X(), q.Y(), q.Z()) - *st).norm();
                        if (dist < best) best = dist, first = edges.size();
                        edges.push_back(ex.Current());
                    }
                    BRepBuilderAPI_MakeWire mw;
                    for (size_t k = 0; k < edges.size(); ++k) mw.Add(edges[(first + k) % edges.size()]);
                    if (!mw.IsDone()) return Error("KERNEL_LOFT_FAILED");
                    w = mw.Wire();
                }
                wires.push_back(w);
            }
            bool sameCount = true;
            auto edgeCount = [](const TopoDS_Wire& w) {
                int n = 0;
                for (BRepTools_WireExplorer ex(w); ex.More(); ex.Next()) ++n;
                return n;
            };
            for (const auto& w : wires) sameCount = sameCount && edgeCount(w) == edgeCount(wires.front());
            ts.CheckCompatibility(!(starts && sameCount));
            for (const auto& w : wires) ts.AddWire(w);
            if (!occt::buildCancellable(ts, cancel)) return Error("KERNEL_CANCELLED");
            if (!ts.IsDone()) return Error("KERNEL_LOFT_FAILED");
            const auto solids = solidsOf(ts.Shape());
            if (solids.size() != 1) return Error("KERNEL_LOFT_FAILED");
            auto sd = makeShapeData(solids);
            OpResult r;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            tagProfileFaces(ts, *sd, firstEdges, r.history);
            recoverHistory(*sd, nullptr, 0, r);
            r.shape = wrap(sd);
            if (!(volume(r.shape) > 0) || !checkValidity(r.shape).valid) return Error("KERNEL_LOFT_FAILED");
            return r;
        } catch (const Standard_Failure&) {
            return Error("KERNEL_LOFT_FAILED");
        }
    }

    Result<OpResult> loftAlong(const std::vector<Profile>& sectionsIn, const std::vector<PathSegment>& path, const SweepOptions& opt,
                               const Cancel* cancel) const override {
        if (sectionsIn.size() < 2) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("sections"));
        if (path.empty() || opt.twist != 0 || opt.fixedOrientation || (!opt.guide.empty() && opt.guide.size() < 2) ||
            (!opt.moreGuides.empty() && opt.guide.empty()))
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string(path.empty() ? "path" : "options"));
        for (const auto& g : opt.moreGuides)
            if (g.size() < 2) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("guide"));
        std::vector<Profile> sections;
        for (const auto& s : sectionsIn) {
            Profile p;
            auto info = validateProfile(s, &p);
            if (!info) return info.error();
            if (!p.holes.empty()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("sections"));
            sections.push_back(p);
        }
        auto finite = [](const Vec3& v) { return v.allFinite() && v.cwiseAbs().maxCoeff() <= KERNEL_MAX_COORD; };
        std::vector<Handle(Geom_BSplineCurve)> splines(path.size());
        for (size_t i = 0; i < path.size(); ++i) {
            const PathSegment& g = path[i];
            if (!g.spline()) continue;
            const size_t np = g.poles.size();
            if (g.degree < 1 || g.degree > 25 || np < size_t(g.degree) + 1 || g.knots.size() != np + size_t(g.degree) + 1 ||
                !(g.t1 - g.t0 > 0) || g.t0 < g.knots.front() || g.t1 > g.knots.back())
                return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("path"));
            for (const auto& q : g.poles)
                if (!finite(q)) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("path"));
            try {
                NCollection_Array1<gp_Pnt> poles(1, int(np));
                for (size_t k = 0; k < np; ++k) poles.SetValue(int(k) + 1, toPnt(g.poles[k]));
                std::vector<double> ks;
                std::vector<int> ms;
                for (double u : g.knots)
                    if (ks.empty() || u > ks.back()) ks.push_back(u), ms.push_back(1);
                    else ++ms.back();
                NCollection_Array1<double> kk(1, int(ks.size()));
                NCollection_Array1<int> mm(1, int(ks.size()));
                for (size_t k = 0; k < ks.size(); ++k) kk.SetValue(int(k) + 1, ks[k]), mm.SetValue(int(k) + 1, ms[k]);
                splines[i] = new Geom_BSplineCurve(poles, kk, mm, g.degree);
            } catch (const Standard_Failure&) {
                return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("path"));
            }
        }
        for (size_t i = 0; i < path.size(); ++i) {
            const PathSegment& g = path[i];
            if (!finite(g.a) || !finite(g.b) || (!g.arc && !g.spline() && (g.b - g.a).norm() < KERNEL_MIN_SEGMENT) ||
                (i > 0 && (path[i - 1].b - g.a).norm() > KERNEL_PROFILE_GAP_TOL))
                return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("path"));
            if (g.arc && !g.spline() && (!finite(g.center) || !occt::isUnit(g.axis) || std::abs((g.a - g.center).norm() - (g.b - g.center).norm()) > KERNEL_PROFILE_GAP_TOL))
                return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("path"));
        }
        std::vector<const std::vector<Point3>*> guides;
        if (!opt.guide.empty()) guides.push_back(&opt.guide);
        for (const auto& g : opt.moreGuides) guides.push_back(&g);
        for (const auto* g : guides)
            for (const auto& q : *g)
                if (!finite(q)) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("guide"));
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        try {
            std::vector<TopoDS_Vertex> verts;
            for (const auto& g : path) verts.push_back(BRepBuilderAPI_MakeVertex(toPnt(g.a)).Vertex());
            verts.push_back(BRepBuilderAPI_MakeVertex(toPnt(path.back().b)).Vertex());
            BRepBuilderAPI_MakeWire mw;
            for (size_t i = 0; i < path.size(); ++i) {
                const PathSegment& g = path[i];
                TopoDS_Edge e;
                if (g.spline()) {
                    BRep_Builder bb;
                    bb.UpdateVertex(verts[i], std::max(BRep_Tool::Tolerance(verts[i]), KERNEL_PROFILE_GAP_TOL));
                    bb.UpdateVertex(verts[i + 1], std::max(BRep_Tool::Tolerance(verts[i + 1]), KERNEL_PROFILE_GAP_TOL));
                    BRepBuilderAPI_MakeEdge me(Handle(Geom_Curve)(splines[i]), verts[i], verts[i + 1], g.t0, g.t1);
                    if (!me.IsDone()) return Error("KERNEL_LOFT_FAILED");
                    e = me.Edge();
                } else if (!g.arc) {
                    BRepBuilderAPI_MakeEdge me(verts[i], verts[i + 1]);
                    if (!me.IsDone()) return Error("KERNEL_LOFT_FAILED");
                    e = me.Edge();
                } else {
                    const gp_Circ circ(gp_Ax2(toPnt(g.center), toDir(g.axis), toDir((g.a - g.center).normalized())), (g.a - g.center).norm());
                    BRepBuilderAPI_MakeEdge me(circ, verts[i], verts[i + 1]);
                    if (!me.IsDone()) return Error("KERNEL_LOFT_FAILED");
                    e = me.Edge();
                }
                mw.Add(e);
                if (!mw.IsDone()) return Error("KERNEL_LOFT_FAILED");
            }
            const TopoDS_Wire spine = mw.Wire();
            if (!opt.guide.empty()) {
                BRepAdaptor_CompCurve cc(spine);
                const double len = GCPnts_AbscissaPoint::Length(cc);
                if (!(len > KERNEL_MIN_SEGMENT)) return Error("KERNEL_LOFT_FAILED");
                constexpr int GRID = 512, LOFT_GUIDE_INTERMEDIATE = 8;
                struct Fr {
                    double s;
                    Point3 P;
                    Vec3 T, N, B;
                };
                std::vector<Fr> grid;
                Vec3 N = Vec3::Zero();
                for (int k = 0; k <= GRID; ++k) {
                    const double s = len * k / GRID;
                    GCPnts_AbscissaPoint ap(cc, s, cc.FirstParameter());
                    if (!ap.IsDone()) return Error("KERNEL_LOFT_FAILED");
                    gp_Pnt q;
                    gp_Vec d1;
                    cc.D1(ap.Parameter(), q, d1);
                    const Vec3 T = Vec3(d1.X(), d1.Y(), d1.Z()).normalized();
                    N = k == 0 ? Vec3(sections[0].plane.x - sections[0].plane.x.dot(T) * T) : Vec3(N - N.dot(T) * T);
                    if (N.norm() < 1e-9) N = T.unitOrthogonal();
                    N.normalize();
                    grid.push_back({s, fromPnt(q), T, N, T.cross(N)});
                }
                auto guideIn = [&](const Fr& f, const std::vector<Point3>& gd = {}) -> std::optional<Point3> {
                    const std::vector<Point3>& g = gd.empty() ? opt.guide : gd;
                    for (size_t k = 0; k + 1 < g.size(); ++k) {
                        const double h0 = f.T.dot(g[k] - f.P), h1 = f.T.dot(g[k + 1] - f.P);
                        if ((h0 > 0) == (h1 > 0) && h0 != 0) continue;
                        const double u = std::abs(h1 - h0) > 1e-300 ? h0 / (h0 - h1) : 0.0;
                        return Point3(g[k] + u * (g[k + 1] - g[k]));
                    }
                    return std::nullopt;
                };
                auto offsetsIn = [&](const Fr& f) -> std::optional<std::vector<std::complex<double>>> {
                    std::vector<std::complex<double>> z;
                    for (const auto* g : guides) {
                        const auto q = guideIn(f, *g);
                        if (!q) return std::nullopt;
                        z.emplace_back((*q - f.P).dot(f.N), (*q - f.P).dot(f.B));
                    }
                    return z;
                };
                std::vector<size_t> at;
                for (const auto& sec : sections) {
                    size_t best = 0;
                    for (size_t k = 1; k < grid.size(); ++k)
                        if (std::abs(sec.plane.normal.dot(grid[k].P - sec.plane.origin)) < std::abs(sec.plane.normal.dot(grid[best].P - sec.plane.origin)))
                            best = k;
                    if (!at.empty() && best <= at.back()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("sections"));
                    at.push_back(best);
                }
                BRepOffsetAPI_ThruSections ts(true, false, 1e-6);
                ts.CheckCompatibility(false);
                std::vector<std::pair<TopoDS_Shape, SegmentId>> firstEdges;
                for (size_t i = 0; i < sections.size(); ++i) {
                    auto bf = buildFace(sections[i]);
                    if (!bf) return Error("KERNEL_LOFT_FAILED");
                    TopoDS_Wire w = BRepTools::OuterWire(bf->face);
                    if (i > 0 && sections[i].plane.normal.dot(sections[0].plane.normal) < 0) w.Reverse();
                    if (i == 0) firstEdges = bf->edgeIds;
                    ts.AddWire(w);
                    if (i + 1 == sections.size()) break;
                    const Fr& f0 = grid[at[i]];
                    const auto z0 = offsetsIn(f0);
                    if (!z0) return Error("KERNEL_LOFT_FAILED");
                    std::complex<double> m0 = 0;
                    for (const auto& z : *z0) m0 += z;
                    m0 /= double(z0->size());
                    double spread0 = 0;
                    for (const auto& z : *z0) spread0 += std::norm(z - m0);
                    if (z0->size() == 1 ? !(std::abs(z0->front()) > KERNEL_MIN_DIMENSION) : !(std::sqrt(spread0) > KERNEL_MIN_DIMENSION))
                        return Error("KERNEL_LOFT_FAILED");
                    const gp_Ax3 from(toPnt(f0.P), toDir(f0.T), toDir(f0.N));
                    for (int k = 1; k <= LOFT_GUIDE_INTERMEDIATE; ++k) {
                        const Fr& f = grid[at[i] + (at[i + 1] - at[i]) * size_t(k) / (LOFT_GUIDE_INTERMEDIATE + 1)];
                        const auto zk = offsetsIn(f);
                        if (!zk) return Error("KERNEL_LOFT_FAILED");
                        std::complex<double> A, cz = 0;
                        if (zk->size() == 1) {
                            A = zk->front() / z0->front();
                        } else {
                            std::complex<double> m = 0, num = 0;
                            for (const auto& z : *zk) m += z;
                            m /= double(zk->size());
                            for (size_t j = 0; j < zk->size(); ++j) num += std::conj((*z0)[j] - m0) * ((*zk)[j] - m);
                            A = num / spread0;
                            cz = m - A * m0;
                        }
                        if (!(std::abs(A) > 1e-9)) return Error("KERNEL_LOFT_FAILED");
                        const double th = std::arg(A);
                        const Point3 at2 = f.P + cz.real() * f.N + cz.imag() * f.B;
                        gp_Trsf move, scale;
                        move.SetDisplacement(from, gp_Ax3(toPnt(at2), toDir(f.T), toDir(std::cos(th) * f.N + std::sin(th) * f.B)));
                        scale.SetScale(toPnt(at2), std::abs(A));
                        ts.AddWire(TopoDS::Wire(BRepBuilderAPI_Transform(w, scale * move, true).Shape()));
                    }
                }
                if (!occt::buildCancellable(ts, cancel)) return Error("KERNEL_CANCELLED");
                if (!ts.IsDone()) return Error("KERNEL_LOFT_FAILED");
                const auto solids = solidsOf(ts.Shape());
                if (solids.size() != 1) return Error("KERNEL_LOFT_FAILED");
                auto sd = makeShapeData(solids);
                OpResult r;
                r.history.faceOrigins.assign(sd->faces.Extent(), {});
                tagProfileFaces(ts, *sd, firstEdges, r.history);
                recoverHistory(*sd, nullptr, 0, r);
                r.shape = wrap(sd);
                if (!(volume(r.shape) > 0) || !checkValidity(r.shape).valid) return Error("KERNEL_LOFT_FAILED");
                return r;
            }
            BRepOffsetAPI_MakePipeShell ps(spine);
            ps.SetMode(false);
            std::vector<std::pair<TopoDS_Shape, SegmentId>> firstEdges;
            for (size_t i = 0; i < sections.size(); ++i) {
                auto bf = buildFace(sections[i]);
                if (!bf) return Error("KERNEL_LOFT_FAILED");
                TopoDS_Wire w = BRepTools::OuterWire(bf->face);
                if (i > 0 && sections[i].plane.normal.dot(sections[0].plane.normal) < 0) w.Reverse();
                if (i == 0) firstEdges = bf->edgeIds;
                ps.Add(w, false, false);
            }
            if (!occt::buildCancellable(ps, cancel)) return Error("KERNEL_CANCELLED");
            if (!ps.IsDone() || !ps.MakeSolid()) return Error("KERNEL_LOFT_FAILED");
            const auto solids = solidsOf(ps.Shape());
            if (solids.size() != 1) return Error("KERNEL_LOFT_FAILED");
            auto sd = makeShapeData(solids);
            OpResult r;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            tagProfileFaces(ps, *sd, firstEdges, r.history);
            recoverHistory(*sd, nullptr, 0, r);
            r.shape = wrap(sd);
            if (!(volume(r.shape) > 0) || !checkValidity(r.shape).valid) return Error("KERNEL_LOFT_FAILED");
            return r;
        } catch (const Standard_Failure&) {
            return Error("KERNEL_LOFT_FAILED");
        }
    }

    Result<OpResult> helicalSweep(const Profile& pIn, const Axis& axis, double pitch, double turns, const Cancel* cancel) const override {
        return helixSweep(pIn, axis, pitch, turns, 0, cancel);
    }
    Result<OpResult> taperedHelicalSweep(const Profile& pIn, const Axis& axis, double pitch, double turns, double taper,
                                         const Cancel* cancel) const override {
        if (!(std::isfinite(taper) && std::abs(taper) <= KERNEL_HELIX_MAX_TAPER))
            return Error("KERNEL_INVALID_DIMENSION").with("name", std::string("taper")).with("actual", taper).with("expected", KERNEL_HELIX_MAX_TAPER);
        return helixSweep(pIn, axis, pitch, turns, taper, cancel);
    }
    Result<OpResult> helixSweep(const Profile& pIn, const Axis& axis, double pitch, double turns, double taper, const Cancel* cancel) const {
        Profile p;
        auto info = validateProfile(pIn, &p);
        if (!info) return info.error();
        if (!p.holes.empty()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("profile"));
        auto finite = [](const Vec3& v) { return v.allFinite() && v.cwiseAbs().maxCoeff() <= KERNEL_MAX_COORD; };
        if (!finite(axis.origin) || !finite(axis.direction) || !occt::isUnit(axis.direction))
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("axis"));
        const Vec3& n = p.plane.normal;
        const Vec3 a = axis.direction;
        const double dz = std::abs(a.dot(n));
        const double dist = std::abs((axis.origin - p.plane.origin).dot(n));
        if (dz > KERNEL_AXIS_ANGLE_TOL || dist > KERNEL_PROFILE_GAP_TOL)
            return Error("KERNEL_AXIS_NOT_IN_PLANE").with("angle", std::asin(std::min(1.0, dz))).with("distance", dist);
        if (!(std::isfinite(pitch) && pitch > 0))
            return Error("KERNEL_INVALID_DIMENSION").with("name", std::string("pitch")).with("actual", pitch).with("expected", 0.0);
        if (!(std::isfinite(turns) && turns > 0 && turns <= KERNEL_HELIX_MAX_TURNS))
            return Error("KERNEL_INVALID_DIMENSION").with("name", std::string("turns")).with("actual", turns)
                .with("expected", turns > 0 ? KERNEL_HELIX_MAX_TURNS : 0.0);
        if (pitch * turns > KERNEL_MAX_COORD)
            return Error("KERNEL_INVALID_DIMENSION").with("name", std::string("pitch")).with("actual", pitch).with("expected", KERNEL_MAX_COORD / turns);
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        try {
            auto bf = buildFace(p);
            if (!bf) return Error("KERNEL_HELIX_FAILED");
            const Vec3 w = n.cross(a).normalized();
            int side = 0;
            double lo = 1e300, hi = -1e300, closest = 1e300;
            for (const auto& [e, id] : bf->edgeIds) {
                BRepAdaptor_Curve c(TopoDS::Edge(e));
                for (int k = 0; k <= 32; ++k) {
                    const Point3 q = fromPnt(c.Value(c.FirstParameter() + (c.LastParameter() - c.FirstParameter()) * k / 32));
                    const double sd = (q - axis.origin).dot(w);
                    const int sg = sd > 0 ? 1 : -1;
                    if (std::abs(sd) <= KERNEL_MIN_DIMENSION || (side != 0 && sg != side))
                        return Error("KERNEL_PROFILE_CROSSES_AXIS").withObject(id);
                    side = sg;
                    closest = std::min(closest, std::abs(sd));
                    const double t = (q - axis.origin).dot(a);
                    lo = std::min(lo, t), hi = std::max(hi, t);
                }
            }
            if (pitch <= hi - lo)
                return Error("KERNEL_INVALID_DIMENSION").with("name", std::string("pitch")).with("actual", pitch).with("expected", hi - lo);
            if (closest + taper / 2 * pitch * turns <= KERNEL_MIN_DIMENSION)
                return Error("KERNEL_INVALID_DIMENSION").with("name", std::string("taper")).with("actual", taper).with("expected", 0.0);
            const Vec3 u = double(side) * w;
            GProp_GProps props;
            BRepGProp::SurfaceProperties(bf->face, props);
            const Point3 g = fromPnt(props.CentreOfMass());
            const double area = props.Mass();
            const double rho = (g - axis.origin).dot(u);
            const Point3 base = axis.origin + (g - axis.origin).dot(a) * a;
            const double alpha = std::atan(taper / 2);
            Handle(Geom_Surface) cyl;
            if (taper == 0) cyl = new Geom_CylindricalSurface(gp_Ax3(toPnt(base), toDir(a), toDir(u)), rho);
            else cyl = new Geom_ConicalSurface(gp_Ax3(toPnt(base), toDir(a), toDir(u)), alpha, rho);
            const double vTurn = pitch / std::cos(alpha);
            const double turnLen = std::hypot(2 * PI, vTurn);
            Handle(Geom2d_Line) line = new Geom2d_Line(gp_Pnt2d(0, 0), gp_Dir2d(2 * PI, vTurn));
            BRepBuilderAPI_MakeWire mw;
            for (int i = 0; i < int(std::ceil(turns - 1e-9)); ++i) {
                const double t0 = turnLen * i, t1 = turnLen * std::min<double>(i + 1, turns);
                BRepBuilderAPI_MakeEdge me(line, cyl, t0, t1);
                if (!me.IsDone()) return Error("KERNEL_HELIX_FAILED");
                TopoDS_Edge e = me.Edge();
                BRepLib::BuildCurves3d(e, 1e-7, GeomAbs_C2, 14, 200);
                mw.Add(e);
                if (!mw.IsDone()) return Error("KERNEL_HELIX_FAILED");
            }
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            BRepOffsetAPI_MakePipeShell ps(mw.Wire());
            if (taper == 0) ps.SetMode(true);
            else ps.SetMode(toDir(a));
            ps.Add(BRepTools::OuterWire(bf->face), false, false);
            if (!occt::buildCancellable(ps, cancel)) return Error("KERNEL_CANCELLED");
            if (!ps.IsDone() || !ps.MakeSolid()) return Error("KERNEL_HELIX_FAILED");
            const auto solids = solidsOf(ps.Shape());
            if (solids.size() != 1) return Error("KERNEL_HELIX_FAILED");
            auto sd = makeShapeData(solids);
            OpResult r;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            tagProfileSides(ps, *sd, bf->edgeIds, r.history);
            const double hStart = (g - axis.origin).dot(a), hEnd = hStart + turns * pitch;
            gp_Trsf rot;
            rot.SetRotation(gp_Ax1(toPnt(axis.origin), toDir(a)), 2 * PI * turns);
            const gp_Dir nEnd = toDir(n).Transformed(rot), uEnd = toDir(u).Transformed(rot);
            int orphans = 0;
            for (int fi = 1; fi <= sd->faces.Extent(); ++fi) {
                auto& o = r.history.faceOrigins[fi - 1];
                if (!o.empty()) continue;
                const TopoDS_Face& face = TopoDS::Face(sd->faces(fi));
                BRepAdaptor_Surface su(face);
                if (su.GetType() == GeomAbs_Plane) {
                    GProp_GProps fp;
                    BRepGProp::SurfaceProperties(face, fp);
                    const Vec3 c = fromPnt(fp.CentreOfMass()) - axis.origin;
                    const Vec3 fn = fromDir(su.Plane().Axis().Direction());
                    const Vec3 ne = fromDir(nEnd), ue = fromDir(uEnd);
                    const bool atStart = capPlane(c, n, fn, n) && c.dot(u) > 0;
                    const bool atEnd = capPlane(c, ne, fn, ne) && c.dot(ue) > 0;
                    if (atStart || atEnd) {
                        Origin x;
                        const double h = c.dot(a);
                        const bool start = atStart && (!atEnd || std::abs(h - hStart) <= std::abs(h - hEnd));
                        x.role = start ? ProfileRole::CapStart : ProfileRole::CapEnd;
                        o.push_back(x);
                        continue;
                    }
                }
                tagSideByMidpoint(face, bf->edgeIds, o);
                if (o.empty()) ++orphans;
            }
            for (auto& o : r.history.faceOrigins) sortOrigins(o);
            if (orphans > 0) r.warnings.push_back(Error("KERNEL_HISTORY_INCOMPLETE").with("actual", double(orphans)));
            r.shape = wrap(sd);
            const double expected = turns * 2 * PI * (rho + taper / 4 * pitch * turns) * area;
            const double v = volume(r.shape);
            if (!(v > 0) || std::abs(v - expected) > KERNEL_HELIX_VOLUME_REL * expected || !checkValidity(r.shape).valid)
                return Error("KERNEL_HELIX_FAILED");
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            return r;
        } catch (const Standard_Failure&) {
            return Error("KERNEL_HELIX_FAILED");
        }
    }

    Result<OpResult> pipeSweep(const Profile& pIn, const std::vector<PathSegment>& path, const Cancel* cancel) const override {
        return pipeSweepImpl(pIn, path, SweepOptions{}, cancel);
    }
    Result<OpResult> pipeSweepWith(const Profile& pIn, const std::vector<PathSegment>& path, const SweepOptions& opt,
                                   const Cancel* cancel) const override {
        if (!std::isfinite(opt.twist) || std::abs(opt.twist) > KERNEL_SWEEP_MAX_TWIST || (opt.twist != 0 && !opt.guide.empty()) ||
            (opt.fixedOrientation && (opt.twist != 0 || !opt.guide.empty())) || (!opt.moreGuides.empty() && opt.guide.empty()) ||
            opt.moreGuides.size() > 1)
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("options"));
        std::vector<const std::vector<Point3>*> all{&opt.guide};
        for (const auto& g : opt.moreGuides) all.push_back(&g);
        for (const auto* g : all) {
            if (g->empty() && g != &opt.guide) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("guide"));
            if (g->empty()) continue;
            if (g->size() < 2) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("guide"));
            for (const auto& q : *g)
                if (!q.allFinite() || q.cwiseAbs().maxCoeff() > KERNEL_MAX_COORD) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("guide"));
        }
        return pipeSweepImpl(pIn, path, opt, cancel);
    }
    Result<OpResult> pipeSweepImpl(const Profile& pIn, const std::vector<PathSegment>& path, const SweepOptions& opt, const Cancel* cancel) const {
        auto r = pipeSweepSmoothed(pIn, path, opt, cancel);
        if (r || r.error().code != "KERNEL_SWEEP_FAILED" || r.error().stringParam("detail")) return r;
        return Error("KERNEL_SWEEP_FAILED").with("detail", sweepFailure(pIn, path, opt, cancel));
    }

    static std::optional<PathSegment> arcThrough(const std::vector<Point3>& v, bool whole) {
        if (v.size() < 3) return std::nullopt;
        const Point3 &A = v.front(), &B = v[v.size() / 2], &C = whole ? v[v.size() / 3] : v.back();
        const Vec3 a = A - C, b = B - C, ab = a.cross(b);
        if (ab.squaredNorm() < 1e-18) return std::nullopt;
        const Point3 center = C + Vec3((a.squaredNorm() * b - b.squaredNorm() * a).cross(ab) / (2 * ab.squaredNorm()));
        const double R = (A - center).norm();
        const Vec3 axis = (v[0] - center).cross(v[1] - center).normalized();
        if (!(R >= KERNEL_MIN_DIMENSION) || !axis.allFinite()) return std::nullopt;
        double prev = 0;
        for (size_t k = 0; k < v.size(); ++k) {
            const Vec3 r = v[k] - center;
            if (std::abs(r.norm() - R) > KERNEL_PROFILE_GAP_TOL || std::abs(axis.dot(r)) > KERNEL_PROFILE_GAP_TOL) return std::nullopt;
            if (k == 0) continue;
            double ang = std::atan2(axis.dot((v[0] - center).cross(r)), (v[0] - center).dot(r));
            if (ang < 0 || (whole && k + 1 == v.size())) ang += 2 * PI;
            if (!(ang > prev)) return std::nullopt;
            prev = ang;
        }
        if (!whole && prev >= 2 * PI - KERNEL_MIN_ANGLE) return std::nullopt;
        PathSegment g;
        g.arc = true, g.center = center, g.axis = axis, g.a = v.front(), g.b = whole ? v.front() : v.back();
        return g;
    }

    static std::vector<PathSegment> smoothRuns(const std::vector<PathSegment>& in, std::vector<std::vector<size_t>>& members) {
        members.clear();
        auto plainLine = [](const PathSegment& g) {
            return !g.arc && !g.spline() && g.a.allFinite() && g.b.allFinite() && (g.b - g.a).norm() >= KERNEL_MIN_SEGMENT;
        };
        auto smallJoint = [&](size_t i) {
            if (!plainLine(in[i]) || !plainLine(in[i + 1]) || (in[i].b - in[i + 1].a).norm() > KERNEL_PROFILE_GAP_TOL) return false;
            const Vec3 u = (in[i].b - in[i].a).normalized(), v = (in[i + 1].b - in[i + 1].a).normalized();
            return std::atan2(u.cross(v).norm(), u.dot(v)) < SWEEP_SMOOTH_JOINT_ANGLE;
        };
        std::vector<PathSegment> out;
        bool ring = in.size() > 2 && (in.back().b - in.front().a).norm() <= KERNEL_PROFILE_GAP_TOL;
        for (size_t i = 0; ring && i < in.size(); ++i) {
            if (i + 1 < in.size()) ring = smallJoint(i);
            else if (plainLine(in[i]) && plainLine(in[0])) {
                const Vec3 u = (in[i].b - in[i].a).normalized(), v = (in[0].b - in[0].a).normalized();
                ring = std::atan2(u.cross(v).norm(), u.dot(v)) < SWEEP_SMOOTH_JOINT_ANGLE;
            } else {
                ring = false;
            }
        }
        if (ring) {
            std::vector<Point3> v;
            for (const auto& g : in) v.push_back(g.a);
            v.push_back(in.front().a);
            if (auto arc = arcThrough(v, true)) {
                arc->id = in.front().id;
                std::vector<size_t> all;
                for (size_t k = 0; k < in.size(); ++k) all.push_back(k);
                members.push_back(all);
                return {*arc};
            }
            try {
                Handle(TColgp_HArray1OfPnt) pts = new TColgp_HArray1OfPnt(1, int(in.size()));
                for (size_t k = 0; k < in.size(); ++k) pts->SetValue(int(k) + 1, toPnt(in[k].a));
                GeomAPI_Interpolate interp(pts, true, 1e-9);
                interp.Perform();
                if (interp.IsDone()) {
                    Handle(Geom_BSplineCurve) c = interp.Curve();
                    c->SetNotPeriodic();
                    PathSegment g;
                    g.id = in.front().id;
                    g.degree = c->Degree();
                    for (int k = 1; k <= c->NbPoles(); ++k) g.poles.push_back(fromPnt(c->Pole(k)));
                    for (int k = 1; k <= c->NbKnots(); ++k)
                        for (int m = 0; m < c->Multiplicity(k); ++m) g.knots.push_back(c->Knot(k));
                    g.t0 = c->FirstParameter(), g.t1 = c->LastParameter();
                    g.a = fromPnt(c->Value(g.t0)), g.b = g.a;
                    std::vector<size_t> all;
                    for (size_t k = 0; k < in.size(); ++k) all.push_back(k);
                    members.push_back(all);
                    return {g};
                }
            } catch (const Standard_Failure&) {
            }
        }
        auto splineOf = [&](size_t lo, size_t hi, bool sharpBefore, bool sharpAfter) {
            const size_t si = sharpBefore ? lo + 1 : lo, sj = sharpAfter ? hi - 1 : hi;
            if (hi == lo || sj < si + 1 || sj >= in.size()) {
                for (size_t k = lo; k <= hi; ++k) out.push_back(in[k]), members.push_back({k});
                return;
            }
            if (sharpBefore) out.push_back(in[lo]), members.push_back({lo});
            try {
                Handle(TColgp_HArray1OfPnt) pts = new TColgp_HArray1OfPnt(1, int(sj - si + 2));
                for (size_t k = si; k <= sj; ++k) pts->SetValue(int(k - si) + 1, toPnt(in[k].a));
                pts->SetValue(int(sj - si) + 2, toPnt(in[sj].b));
                GeomAPI_Interpolate interp(pts, false, 1e-9);
                const PathSegment& first = sharpBefore ? in[lo] : in[si];
                const PathSegment& last = sharpAfter ? in[hi] : in[sj];
                interp.Load(gp_Vec(toPnt(first.a), toPnt(first.b)), gp_Vec(toPnt(last.a), toPnt(last.b)), true);
                interp.Perform();
                if (!interp.IsDone()) throw Standard_Failure("interpolation");
                const Handle(Geom_BSplineCurve) c = interp.Curve();
                PathSegment g;
                g.id = in[si].id;
                g.a = in[si].a, g.b = in[sj].b;
                g.degree = c->Degree();
                for (int k = 1; k <= c->NbPoles(); ++k) g.poles.push_back(fromPnt(c->Pole(k)));
                for (int k = 1; k <= c->NbKnots(); ++k)
                    for (int m = 0; m < c->Multiplicity(k); ++m) g.knots.push_back(c->Knot(k));
                g.t0 = c->FirstParameter(), g.t1 = c->LastParameter();
                out.push_back(g);
                std::vector<size_t> run;
                for (size_t k = si; k <= sj; ++k) run.push_back(k);
                members.push_back(run);
            } catch (const Standard_Failure&) {
                for (size_t k = si; k <= sj; ++k) out.push_back(in[k]), members.push_back({k});
            }
            if (sharpAfter) out.push_back(in[hi]), members.push_back({hi});
        };
        for (size_t i = 0; i < in.size();) {
            size_t j = i;
            while (j + 1 < in.size() && smallJoint(j)) ++j;
            size_t k = i, restFrom = i;
            bool rest = false;
            while (k <= j) {
                std::optional<PathSegment> arc;
                size_t e = k;
                if (k + 2 <= j) {
                    std::vector<Point3> v = {in[k].a, in[k].b, in[k + 1].b, in[k + 2].b};
                    if ((arc = arcThrough(v, false))) {
                        e = k + 2;
                        while (e + 1 <= j) {
                            v.push_back(in[e + 1].b);
                            auto wider = arcThrough(v, false);
                            if (!wider) break;
                            arc = wider, ++e;
                        }
                    }
                }
                if (!arc) {
                    if (!rest) rest = true, restFrom = k;
                    ++k;
                    continue;
                }
                if (rest) splineOf(restFrom, k - 1, restFrom == i && i > 0, false), rest = false;
                arc->id = in[k].id;
                out.push_back(*arc);
                std::vector<size_t> run;
                for (size_t m = k; m <= e; ++m) run.push_back(m);
                members.push_back(run);
                k = e + 1;
            }
            if (rest) splineOf(restFrom, j, restFrom == i && i > 0, j + 1 < in.size());
            i = j + 1;
        }
        return out;
    }

    std::string sweepFailure(const Profile& pIn, const std::vector<PathSegment>& path, const SweepOptions& opt, const Cancel* cancel) const {
        char buf[200];
        if (path.empty()) return "path";
        double reach = 0;
        for (const auto& sg : pIn.outer.segments) {
            for (const Point3& q : {sg.p1, sg.p2, sg.start, sg.end}) reach = std::max(reach, (q - path.front().a).norm());
            if (sg.kind == Segment3::Kind::Circle || sg.kind == Segment3::Kind::Ellipse)
                reach = std::max(reach, (sg.center - path.front().a).norm() + std::max(sg.radius, sg.minorRadius));
        }
        for (const auto& g : path)
            if (g.arc && !g.spline() && (g.a - g.center).norm() < reach) {
                std::snprintf(buf, sizeof buf, "curvature: segment %s, radius %.6g below the section reach %.6g", g.id.c_str(),
                              (g.a - g.center).norm(), reach);
                return buf;
            }
        auto builds = [&](size_t k) {
            const std::vector<PathSegment> prefix(path.begin(), path.begin() + long(k));
            return bool(pipeSweepSmoothed(pIn, prefix, opt, cancel));
        };
        if (path.size() == 1 || !builds(1)) {
            std::snprintf(buf, sizeof buf, "segment 1 (%s)", path.front().id.c_str());
            return buf;
        }
        size_t lo = 1, hi = path.size();
        while (hi - lo > 1 && !cancelled(cancel)) {
            const size_t mid = (lo + hi) / 2;
            (builds(mid) ? lo : hi) = mid;
        }
        auto tangent = [](const PathSegment& g, bool atEnd) -> Vec3 {
            if (g.spline()) return atEnd ? Vec3(g.poles.back() - g.poles[g.poles.size() - 2]) : Vec3(g.poles[1] - g.poles.front());
            if (g.arc) return g.axis.cross((atEnd ? g.b : g.a) - g.center);
            return g.b - g.a;
        };
        const Vec3 u = tangent(path[lo - 1], true).normalized(), v = tangent(path[lo % path.size()], false).normalized();
        std::snprintf(buf, sizeof buf, "joint %zu (%s-%s), angle %.1f deg", lo, path[lo - 1].id.c_str(), path[lo % path.size()].id.c_str(),
                      std::atan2(u.cross(v).norm(), u.dot(v)) * 180 / PI);
        return buf;
    }

    Result<OpResult> pipeSweepSmoothed(const Profile& pIn, const std::vector<PathSegment>& given, const SweepOptions& opt,
                                       const Cancel* cancel) const {
        std::vector<std::vector<size_t>> members;
        const std::vector<PathSegment> work = smoothRuns(given, members);
        auto r = pipeSweepBuild(pIn, work, opt, cancel, given, members, false);
        if (r || r.error().code != "KERNEL_SWEEP_FAILED") return r;
        bool spline = false;
        for (size_t i = 0; i < work.size() && i < members.size(); ++i) spline = spline || (work[i].spline() && members[i].size() > 1);
        if (!spline || work.size() < 2) return r;
        return pipeSweepBuild(pIn, work, opt, cancel, given, members, true);
    }

    Result<OpResult> pipeSweepBuild(const Profile& pIn, const std::vector<PathSegment>& path, const SweepOptions& opt, const Cancel* cancel,
                                    const std::vector<PathSegment>& given, const std::vector<std::vector<size_t>>& members,
                                    bool roundCorners) const {
        Profile p;
        auto info = validateProfile(pIn, &p);
        if (!info) return info.error();
        auto bad = [](const char* name) { return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string(name)); };
        auto finite = [](const Vec3& v) { return v.allFinite() && v.cwiseAbs().maxCoeff() <= KERNEL_MAX_COORD; };
        if (path.empty()) return bad("path");
        std::vector<Handle(Geom_BSplineCurve)> splines(path.size());
        for (size_t i = 0; i < path.size(); ++i) {
            const PathSegment& g = path[i];
            if (!g.spline()) continue;
            const size_t np = g.poles.size();
            if (g.degree < 1 || g.degree > 25 || np < size_t(g.degree) + 1 || g.knots.size() != np + size_t(g.degree) + 1)
                return bad("path");
            for (size_t k = 1; k < g.knots.size(); ++k)
                if (!(g.knots[k] >= g.knots[k - 1])) return bad("path");
            if (!(g.t1 - g.t0 > 0) || g.t0 < g.knots.front() || g.t1 > g.knots.back()) return bad("path");
            for (const auto& q : g.poles)
                if (!finite(q)) return bad("path");
            try {
                NCollection_Array1<gp_Pnt> poles(1, int(np));
                for (size_t k = 0; k < np; ++k) poles.SetValue(int(k) + 1, toPnt(g.poles[k]));
                std::vector<double> ks;
                std::vector<int> ms;
                for (double u : g.knots)
                    if (ks.empty() || u > ks.back()) ks.push_back(u), ms.push_back(1);
                    else ++ms.back();
                NCollection_Array1<double> kk(1, int(ks.size()));
                NCollection_Array1<int> mm(1, int(ks.size()));
                for (size_t k = 0; k < ks.size(); ++k) kk.SetValue(int(k) + 1, ks[k]), mm.SetValue(int(k) + 1, ms[k]);
                splines[i] = new Geom_BSplineCurve(poles, kk, mm, g.degree);
            } catch (const Standard_Failure&) {
                return bad("path");
            }
            if ((fromPnt(splines[i]->Value(g.t0)) - g.a).norm() > KERNEL_PROFILE_GAP_TOL ||
                (fromPnt(splines[i]->Value(g.t1)) - g.b).norm() > KERNEL_PROFILE_GAP_TOL)
                return bad("path");
        }
        for (size_t i = 0; i < path.size(); ++i) {
            const PathSegment& g = path[i];
            if (!finite(g.a) || !finite(g.b) || ((g.b - g.a).norm() < KERNEL_MIN_SEGMENT && !g.arc && !g.spline())) return bad("path");
            if (g.arc && !g.spline()) {
                const double ra = (g.a - g.center).norm(), rb = (g.b - g.center).norm();
                if (!finite(g.center) || !finite(g.axis) || !occt::isUnit(g.axis) || ra < KERNEL_MIN_DIMENSION ||
                    std::abs(ra - rb) > KERNEL_PROFILE_GAP_TOL || std::abs(g.axis.dot(g.a - g.center)) > KERNEL_PROFILE_GAP_TOL ||
                    std::abs(g.axis.dot(g.b - g.center)) > KERNEL_PROFILE_GAP_TOL)
                    return bad("path");
            }
            if (i > 0 && (path[i - 1].b - g.a).norm() > KERNEL_PROFILE_GAP_TOL) return bad("path");
        }
        const bool anySpline = std::any_of(path.begin(), path.end(), [](const PathSegment& g) { return g.spline(); });
        const bool closed = (path.size() > 1 || path.front().spline() || path.front().arc) &&
                            (path.back().b - path.front().a).norm() <= KERNEL_PROFILE_GAP_TOL;
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        auto arcAngle = [](const PathSegment& g) {
            const Vec3 ra = g.a - g.center, rb = g.b - g.center;
            double ang = std::atan2(g.axis.dot(ra.cross(rb)), ra.dot(rb));
            if (ang <= KERNEL_MIN_ANGLE) ang += 2 * PI;
            return ang;
        };
        std::vector<TopoDS_Edge> spineEdges(path.size());
        auto segDistance = [&](const PathSegment& g, const Point3& q) {
            if (g.spline()) {
                const size_t i = size_t(&g - path.data());
                BRepExtrema_DistShapeShape dd(BRepBuilderAPI_MakeVertex(toPnt(q)).Vertex(), spineEdges[i]);
                return dd.IsDone() ? dd.Value() : 1e300;
            }
            if (!g.arc) {
                const Vec3 d = g.b - g.a;
                const double t = std::clamp((q - g.a).dot(d) / d.squaredNorm(), 0.0, 1.0);
                return (g.a + t * d - q).norm();
            }
            const Vec3 ra = g.a - g.center;
            Vec3 w = q - g.center;
            const double h = g.axis.dot(w);
            w -= h * g.axis;
            if (w.norm() < 1e-12) return std::hypot(ra.norm(), h);
            double ang = std::atan2(g.axis.dot(ra.cross(w)), ra.dot(w));
            if (ang < 0) ang += 2 * PI;
            if (ang <= arcAngle(g)) return std::hypot(w.norm() - ra.norm(), h);
            return std::min((g.a - q).norm(), (g.b - q).norm());
        };
        try {
            std::vector<TopoDS_Vertex> verts;
            auto jointAt = [&](size_t i) -> Point3 {
                if (i < path.size() && path[i].spline()) return fromPnt(splines[i]->Value(path[i].t0));
                const size_t prev = i == 0 ? path.size() - 1 : i - 1;
                if ((i > 0 || closed) && path[prev].spline()) return fromPnt(splines[prev]->Value(path[prev].t1));
                return i < path.size() ? path[i].a : path.back().b;
            };
            for (size_t i = 0; i < path.size(); ++i) verts.push_back(BRepBuilderAPI_MakeVertex(toPnt(jointAt(i))).Vertex());
            if (!closed) verts.push_back(BRepBuilderAPI_MakeVertex(toPnt(jointAt(path.size()))).Vertex());
            BRepBuilderAPI_MakeWire mw;
            for (size_t i = 0; i < path.size(); ++i) {
                const PathSegment& g = path[i];
                const TopoDS_Vertex& v1 = verts[i];
                const TopoDS_Vertex& v2 = verts[(i + 1) % verts.size()];
                TopoDS_Edge e;
                if (g.spline()) {
                    BRep_Builder bb;
                    bb.UpdateVertex(v1, std::max(BRep_Tool::Tolerance(v1), KERNEL_PROFILE_GAP_TOL));
                    bb.UpdateVertex(v2, std::max(BRep_Tool::Tolerance(v2), KERNEL_PROFILE_GAP_TOL));
                    BRepBuilderAPI_MakeEdge me(Handle(Geom_Curve)(splines[i]), v1, v2, g.t0, g.t1);
                    if (!me.IsDone()) return Error("KERNEL_SWEEP_FAILED");
                    e = me.Edge();
                } else if (!g.arc) {
                    BRepBuilderAPI_MakeEdge me(v1, v2);
                    if (!me.IsDone()) return Error("KERNEL_SWEEP_FAILED");
                    e = me.Edge();
                } else {
                    const gp_Circ circ(gp_Ax2(toPnt(g.center), toDir(g.axis), toDir((g.a - g.center).normalized())), (g.a - g.center).norm());
                    BRepBuilderAPI_MakeEdge me(circ, v1, v2);
                    if (!me.IsDone()) return Error("KERNEL_SWEEP_FAILED");
                    e = me.Edge();
                }
                spineEdges[i] = e;
                mw.Add(e);
                if (!mw.IsDone()) return Error("KERNEL_SWEEP_FAILED");
            }
            const TopoDS_Wire spine = mw.Wire();
            std::optional<Vec3> normal;
            for (const auto& g : path)
                if (g.arc && !g.spline()) normal = g.axis;
            for (const auto& g : path)
                if (!normal && g.spline()) {
                    const Point3& p0 = g.poles.front();
                    Point3 p1 = p0;
                    for (const auto& q : g.poles)
                        if ((q - p0).norm() > (p1 - p0).norm()) p1 = q;
                    Vec3 best = Vec3::Zero();
                    for (const auto& q : g.poles)
                        if ((p1 - p0).cross(q - p0).norm() > best.norm()) best = (p1 - p0).cross(q - p0);
                    if (best.norm() > 1e-9) normal = best.normalized();
                }
            if (!normal)
                for (size_t i = 0; i + 1 < path.size() && !normal; ++i)
                    for (size_t j = i + 1; j < path.size() && !normal; ++j) {
                        const Vec3 c = (path[i].b - path[i].a).normalized().cross((path[j].b - path[j].a).normalized());
                        if (c.norm() > 1e-6) normal = c.normalized();
                    }
            bool planar = normal.has_value();
            if (planar)
                for (const auto& g : path) {
                    planar = planar && std::abs(normal->dot(g.a - path.front().a)) <= KERNEL_PROFILE_GAP_TOL &&
                             std::abs(normal->dot(g.b - path.front().a)) <= KERNEL_PROFILE_GAP_TOL;
                    if (g.arc && !g.spline()) planar = planar && g.axis.cross(*normal).norm() <= 1e-9;
                    for (const auto& q : g.poles) planar = planar && std::abs(normal->dot(q - path.front().a)) <= KERNEL_PROFILE_GAP_TOL;
                }
            constexpr int KERNEL_SWEEP_GUIDE_SECTIONS = 16;
            struct Sample {
                Point3 P;
                Vec3 T, N, B;
                double theta = 0, scale = 1;
                Vec3 shift = Vec3::Zero();
            };
            std::vector<Sample> samples;
            if (opt.twist != 0 || !opt.guide.empty()) {
                BRepAdaptor_CompCurve cc(spine);
                const double len = GCPnts_AbscissaPoint::Length(cc);
                if (!(len > KERNEL_MIN_SEGMENT)) return Error("KERNEL_SWEEP_FAILED");
                const int n = opt.guide.empty() ? std::clamp(int(std::ceil(std::abs(opt.twist) / (PI / 8))), 4, 400)
                                                : KERNEL_SWEEP_GUIDE_SECTIONS;
                auto polylineAt = [](const std::vector<Point3>& g, double f) {
                    std::vector<double> gl(g.size(), 0.0);
                    for (size_t k = 1; k < g.size(); ++k) gl[k] = gl[k - 1] + (g[k] - g[k - 1]).norm();
                    const double s = f * gl.back();
                    size_t k = 1;
                    while (k + 1 < gl.size() && gl[k] < s) ++k;
                    const double span = std::max(gl[k] - gl[k - 1], 1e-300);
                    return Point3(g[k - 1] + std::clamp((s - gl[k - 1]) / span, 0.0, 1.0) * (g[k] - g[k - 1]));
                };
                auto guideAt = [&](double f) { return polylineAt(opt.guide, f); };
                Vec3 N = Vec3::Zero();
                double a0 = 0, b0 = 0, r0 = 0;
                std::complex<double> z10, z20;
                for (int k = 0; k <= n; ++k) {
                    const double s = len * k / n;
                    GCPnts_AbscissaPoint ap(cc, s, cc.FirstParameter());
                    if (!ap.IsDone()) return Error("KERNEL_SWEEP_FAILED");
                    gp_Pnt q;
                    gp_Vec d1;
                    cc.D1(ap.Parameter(), q, d1);
                    Sample sm;
                    sm.P = fromPnt(q);
                    sm.T = Vec3(d1.X(), d1.Y(), d1.Z()).normalized();
                    if (k == 0) N = planar ? Vec3(normal->cross(sm.T)) : Vec3(p.plane.x - p.plane.x.dot(sm.T) * sm.T);
                    else if (planar) N = normal->cross(sm.T);
                    else N = N - N.dot(sm.T) * sm.T;
                    if (N.norm() < 1e-9) {
                        if (k > 0) return Error("KERNEL_SWEEP_FAILED");
                        N = sm.T.unitOrthogonal();
                    }
                    N.normalize();
                    sm.N = N, sm.B = sm.T.cross(N);
                    if (opt.guide.empty()) {
                        sm.theta = opt.twist * s / len;
                    } else if (!opt.moreGuides.empty()) {
                        const Vec3 r1 = guideAt(double(k) / n) - sm.P, r2 = polylineAt(opt.moreGuides.front(), double(k) / n) - sm.P;
                        const std::complex<double> z1(r1.dot(sm.N), r1.dot(sm.B)), z2(r2.dot(sm.N), r2.dot(sm.B));
                        if (k == 0) {
                            z10 = z1, z20 = z2;
                            if (!(std::abs(z20 - z10) > KERNEL_MIN_DIMENSION)) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("guide"));
                        }
                        const std::complex<double> A = (z2 - z1) / (z20 - z10), cz = z1 - A * z10;
                        if (!(std::abs(A) > 1e-9)) return Error("KERNEL_SWEEP_FAILED");
                        sm.theta = std::arg(A);
                        sm.scale = std::abs(A);
                        sm.shift = cz.real() * sm.N + cz.imag() * sm.B;
                    } else {
                        const Vec3 r = guideAt(double(k) / n) - sm.P;
                        const double a = r.dot(sm.N), b = r.dot(sm.B), rr = std::hypot(a, b);
                        if (k == 0) {
                            a0 = a, b0 = b, r0 = rr;
                            if (!(r0 > KERNEL_MIN_DIMENSION)) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("guide"));
                        }
                        if (!(rr > KERNEL_MIN_DIMENSION)) return Error("KERNEL_SWEEP_FAILED");
                        sm.theta = std::atan2(b, a) - std::atan2(b0, a0);
                        sm.scale = rr / r0;
                    }
                    samples.push_back(sm);
                }
            }
            struct Piece {
                TopoDS_Shape solid;
                std::vector<std::vector<Origin>> origins;
            };
            int orphans = 0;
            auto sweepLoop = [&](const Loop3& loop) -> Result<Piece> {
                Profile q;
                q.plane = p.plane;
                q.outer = loop;
                auto bf = buildFace(q);
                if (!bf) return Error("KERNEL_SWEEP_FAILED");
                if (!samples.empty()) {
                    const TopoDS_Wire w0 = BRepTools::OuterWire(bf->face);
                    const Sample& s0 = samples.front();
                    const gp_Ax3 from(toPnt(s0.P), toDir(s0.T), toDir(s0.N));
                    BRepOffsetAPI_ThruSections ts(true, false, 1e-6);
                    ts.CheckCompatibility(false);
                    for (size_t k = 0; k < samples.size(); ++k) {
                        const Sample& sk = samples[k];
                        if (k == 0) {
                            ts.AddWire(w0);
                            continue;
                        }
                        const Vec3 Nk = std::cos(sk.theta) * sk.N + std::sin(sk.theta) * sk.B;
                        gp_Trsf move, scale;
                        const Point3 at = sk.P + sk.shift;
                        move.SetDisplacement(from, gp_Ax3(toPnt(at), toDir(sk.T), toDir(Nk)));
                        if (std::abs(sk.scale - 1) > 1e-12) scale.SetScale(toPnt(at), sk.scale);
                        ts.AddWire(TopoDS::Wire(BRepBuilderAPI_Transform(w0, scale * move, true).Shape()));
                    }
                    if (!occt::buildCancellable(ts, cancel)) return Error("KERNEL_CANCELLED");
                    if (!ts.IsDone()) return Error("KERNEL_SWEEP_FAILED");
                    const auto ss = solidsOf(ts.Shape());
                    if (ss.size() != 1) return Error("KERNEL_SWEEP_FAILED");
                    auto sd = makeShapeData(ss);
                    History h;
                    h.faceOrigins.assign(sd->faces.Extent(), {});
                    tagProfileFaces(ts, *sd, bf->edgeIds, h);
                    Piece pc;
                    pc.solid = ss.front();
                    pc.origins = h.faceOrigins;
                    for (auto& o : pc.origins) {
                        for (auto& x : o)
                            if (x.role == ProfileRole::Side) x.segment += "/" + path.front().id;
                        if (o.empty()) ++orphans;
                    }
                    return pc;
                }
                BRepOffsetAPI_MakePipeShell ps(spine);
                if (opt.fixedOrientation) ps.SetMode(gp_Ax2(toPnt(p.plane.origin), toDir(p.plane.normal), toDir(p.plane.x)));
                else if (planar) ps.SetMode(toDir(*normal));
                else ps.SetMode(false);
                ps.SetTransitionMode(roundCorners ? BRepBuilderAPI_RoundCorner : BRepBuilderAPI_RightCorner);
                ps.Add(BRepTools::OuterWire(bf->face), false, false);
                if (!occt::buildCancellable(ps, cancel)) return Error("KERNEL_CANCELLED");
                if (!ps.IsDone()) return Error("KERNEL_SWEEP_FAILED");
                std::optional<BRepBuilderAPI_Sewing> sewn;
                std::vector<TopoDS_Shape> solids;
                if (closed && anySpline) {
                    sewn.emplace(KERNEL_SURFACE_SEW_TOL);
                    for (TopExp_Explorer ex(ps.Shape(), TopAbs_FACE); ex.More(); ex.Next()) sewn->Add(ex.Current());
                    sewn->Perform();
                    if (sewn->NbFreeEdges() > 0) return Error("KERNEL_SWEEP_FAILED");
                    TopoDS_Shell shell;
                    if (TopExp_Explorer she(sewn->SewedShape(), TopAbs_SHELL); she.More()) {
                        shell = TopoDS::Shell(she.Current());
                    } else {
                        BRep_Builder sb;
                        sb.MakeShell(shell);
                        for (TopExp_Explorer fe(sewn->SewedShape(), TopAbs_FACE); fe.More(); fe.Next()) sb.Add(shell, fe.Current());
                        shell.Closed(true);
                    }
                    BRepBuilderAPI_MakeSolid msd(shell);
                    if (!msd.IsDone()) return Error("KERNEL_SWEEP_FAILED");
                    ShapeFix_Solid fsd;
                    fsd.Init(msd.Solid());
                    fsd.Perform();
                    TopExp_Explorer se(fsd.Solid(), TopAbs_SOLID);
                    if (!se.More()) return Error("KERNEL_SWEEP_FAILED");
                    TopoDS_Solid sol = TopoDS::Solid(se.Current());
                    BRepLib::OrientClosedSolid(sol);
                    solids.push_back(sol);
                } else {
                    if (!ps.MakeSolid()) return Error("KERNEL_SWEEP_FAILED");
                    solids = solidsOf(ps.Shape());
                }
                if (solids.size() != 1) return Error("KERNEL_SWEEP_FAILED");
                auto inSolid = [&](const TopoDS_Shape& f) -> TopoDS_Shape { return sewn && sewn->IsModified(f) ? sewn->Modified(f) : f; };
                Piece pc;
                pc.solid = solids.front();
                ShapeMap faces;
                for (TopExp_Explorer ex(pc.solid, TopAbs_FACE); ex.More(); ex.Next()) faces.Add(ex.Current());
                pc.origins.assign(faces.Extent(), {});
                auto pathOf = [&](const TopoDS_Shape& face) -> std::vector<std::string> {
                    GProp_GProps fp;
                    BRepGProp::SurfaceProperties(face, fp);
                    const Point3 g = fromPnt(fp.CentreOfMass());
                    size_t best = 0;
                    for (size_t i = 1; i < path.size(); ++i)
                        if (segDistance(path[i], g) < segDistance(path[best], g) - 1e-9) best = i;
                    if (best >= members.size() || members[best].size() < 2) return {path[best].id};
                    std::vector<std::string> ids;
                    for (size_t m : members[best]) ids.push_back(given[m].id);
                    return ids;
                };
                for (const auto& [e, id] : bf->edgeIds)
                    for (const TopoDS_Shape& gsh : ps.Generated(e)) {
                        if (gsh.ShapeType() != TopAbs_FACE) continue;
                        const int fi = faces.FindIndex(inSolid(gsh));
                        if (fi <= 0) continue;
                        for (const auto& seg : pathOf(gsh)) {
                            Origin o;
                            o.segment = id + "/" + seg;
                            pc.origins[fi - 1].push_back(o);
                        }
                    }
                for (int fi = 1; fi <= faces.Extent(); ++fi) {
                    auto& o = pc.origins[fi - 1];
                    if (!o.empty()) continue;
                    const TopoDS_Face& face = TopoDS::Face(faces(fi));
                    BRepAdaptor_Surface su(face);
                    GProp_GProps fp;
                    BRepGProp::SurfaceProperties(face, fp);
                    const Point3 g = fromPnt(fp.CentreOfMass());
                    if (!closed && su.GetType() == GeomAbs_Plane) {
                        auto tangent = [&](const PathSegment& sg, const Point3& at) -> Vec3 {
                            if (sg.spline()) {
                                const size_t i = size_t(&sg - path.data());
                                gp_Pnt q;
                                gp_Vec d1;
                                splines[i]->D1((at - sg.a).norm() <= (at - sg.b).norm() ? sg.t0 : sg.t1, q, d1);
                                return Vec3(d1.X(), d1.Y(), d1.Z()).normalized();
                            }
                            return sg.arc ? Vec3(sg.axis.cross(at - sg.center).normalized()) : Vec3((sg.b - sg.a).normalized());
                        };
                        const Vec3 fnv = fromDir(su.Plane().Axis().Direction());
                        const Vec3 t0 = tangent(path.front(), path.front().a), t1 = tangent(path.back(), path.back().b);
                        auto bySection = [&](const TopoDS_Shape& section) {
                            ShapeMap fe;
                            for (TopExp_Explorer ex(face, TopAbs_EDGE); ex.More(); ex.Next()) fe.Add(ex.Current());
                            bool any = false;
                            for (TopExp_Explorer ex(section, TopAbs_EDGE); ex.More(); ex.Next()) {
                                if (!fe.Contains(ex.Current())) return false;
                                any = true;
                            }
                            return any;
                        };
                        const bool atStart = capPlane(g - path.front().a, fnv, fnv, t0) || bySection(ps.FirstShape());
                        const bool atEnd = !atStart && (capPlane(g - path.back().b, fnv, fnv, t1) || bySection(ps.LastShape()));
                        const bool startPlane = capPlane(g - p.plane.origin, p.plane.normal, fnv, p.plane.normal);
                        if (atStart || atEnd || startPlane) {
                            Origin x;
                            x.role = atStart || startPlane ? ProfileRole::CapStart : ProfileRole::CapEnd;
                            o.push_back(x);
                            continue;
                        }
                    }
                    double bestD = 1e300;
                    std::string bestId;
                    for (const auto& [e, id] : bf->edgeIds) {
                        BRepAdaptor_Curve c(TopoDS::Edge(e));
                        const gp_Pnt mid = c.Value((c.FirstParameter() + c.LastParameter()) / 2);
                        BRepExtrema_DistShapeShape dd(BRepBuilderAPI_MakeVertex(mid).Vertex(), face);
                        if (dd.IsDone() && dd.Value() < bestD) bestD = dd.Value(), bestId = id;
                    }
                    if (bestD <= KERNEL_PROFILE_GAP_TOL) {
                        for (const auto& seg : pathOf(face)) {
                            Origin x;
                            x.segment = bestId + "/" + seg;
                            o.push_back(x);
                        }
                    } else {
                        ++orphans;
                    }
                }
                return pc;
            };
            auto outer = sweepLoop(p.outer);
            if (!outer) return outer.error();
            auto sd = makeShapeData({outer->solid});
            OpResult r;
            r.shape = wrap(sd);
            r.history.faceOrigins = outer->origins;
            for (const auto& h : p.holes) {
                if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
                auto hole = sweepLoop(h);
                if (!hole) return hole.error();
                auto hs = wrap(makeShapeData({hole->solid}));
                auto cut = boolean(BoolKind::Subtract, r.shape, hs, cancel);
                if (!cut) return cut.error().code == "KERNEL_CANCELLED" ? cut.error() : Error("KERNEL_SWEEP_FAILED");
                std::vector<std::vector<Origin>> next(cut->history.faceOrigins.size());
                for (size_t f = 0; f < next.size(); ++f)
                    for (const auto& o : cut->history.faceOrigins[f])
                        if (o.kind == Origin::Kind::FromFace) {
                            const auto& from = o.input.operand == 0 ? r.history.faceOrigins : hole->origins;
                            if (o.input.face < int(from.size()))
                                for (const auto& x : from[size_t(o.input.face)]) next[f].push_back(x);
                        }
                r.shape = cut->shape;
                r.history.faceOrigins = std::move(next);
            }
            for (auto& o : r.history.faceOrigins) {
                const bool run = o.size() > 1 && std::all_of(o.begin(), o.end(), [](const Origin& x) { return x.kind == Origin::Kind::Profile; });
                if (!run) {
                    sortOrigins(o);
                    continue;
                }
                std::vector<Origin> unique;
                for (const auto& x : o)
                    if (std::none_of(unique.begin(), unique.end(), [&](const Origin& y) { return y.role == x.role && y.segment == x.segment; }))
                        unique.push_back(x);
                o = std::move(unique);
            }
            if (orphans > 0) r.warnings.push_back(Error("KERNEL_HISTORY_INCOMPLETE").with("actual", double(orphans)));
            if (D(r.shape).solids.size() != 1 || !(volume(r.shape) > 0) || !checkValidity(r.shape).valid)
                return Error("KERNEL_SWEEP_FAILED");
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            return r;
        } catch (const Standard_Failure&) {
            return Error("KERNEL_SWEEP_FAILED");
        }
    }

    OpResult combine(const std::vector<Shape>& shapes) const override {
        std::vector<TopoDS_Shape> solids, sheets;
        for (const auto& s : shapes) {
            for (const auto& x : D(s).solids) solids.push_back(x);
            for (const auto& x : D(s).sheets) sheets.push_back(x);
        }
        auto sd = makeShapeData(solids, sheets);
        if (shapes.size() == 1) shareMeasures(D(shapes[0]), *sd);
        OpResult r;
        r.history.faceOrigins.assign(sd->faces.Extent(), {});
        for (size_t i = 0; i < shapes.size(); ++i)
            for (int f = 1; f <= D(shapes[i]).faces.Extent(); ++f) {
                const int fi = sd->faces.FindIndex(D(shapes[i]).faces(f));
                if (fi <= 0) continue;
                Origin o;
                o.kind = Origin::Kind::FromFace;
                o.input = {static_cast<int>(i), f - 1};
                r.history.faceOrigins[fi - 1].push_back(o);
            }
        r.shape = wrap(sd);
        return r;
    }

    std::vector<std::pair<Shape, std::vector<int>>> components(const Shape& s) const override {
        std::vector<std::pair<Shape, std::vector<int>>> out;
        const OcctShape& d = D(s);
        for (const auto& sol : d.solids) {
            auto sd = makeShapeData({sol});
            if (d.solids.size() == 1 && d.sheets.empty()) shareMeasures(d, *sd);
            std::vector<int> map;
            for (int f = 1; f <= sd->faces.Extent(); ++f) map.push_back(d.faces.FindIndex(sd->faces(f)) - 1);
            out.push_back({wrap(sd), map});
        }
        for (const auto& sh : d.sheets) {
            auto sd = makeShapeData({}, {sh});
            if (d.sheets.size() == 1 && d.solids.empty()) shareMeasures(d, *sd);
            std::vector<int> map;
            for (int f = 1; f <= sd->faces.Extent(); ++f) map.push_back(d.faces.FindIndex(sd->faces(f)) - 1);
            out.push_back({wrap(sd), map});
        }
        return out;
    }

    KernelInfo info() const override { return {"occt", std::string(OCC_VERSION_COMPLETE) + " " + ::construe::kernel_occt::moduleKey(), KERNEL_CONTRACT_VERSION}; }

    Result<std::string> shapeToBrep(const Shape& s) const override { return occt::brepWrite(D(s).shape); }

    Result<Shape> shapeFromBrep(const std::string& text) const override {
        auto r = occt::brepRead(text);
        if (!r) return r.error();
        return wrap(makeBodyData(*r));
    }

    static Shape faceShape(const TopoDS_Face& f) {
        auto d = makeShapeData({f});
        d->solids.clear();
        return wrap(std::move(d));
    }
    Result<Shape> faceCopy(const Shape& s, int face) const override {
        if (s.null() || face < 0 || face >= D(s).faces.Extent()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("face"));
        BRepBuilderAPI_Copy copier(D(s).faces(face + 1), true, false);
        if (!copier.IsDone()) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("copy"));
        return faceShape(TopoDS::Face(copier.Shape()));
    }
    Result<Shape> faceFromBrep(const std::string& text) const override {
        TopoDS_Shape r;
        try {
            std::istringstream is(text);
            BRep_Builder b;
            BRepTools::Read(r, is, b);
        } catch (const Standard_Failure& e) {
            return Error("KERNEL_IMPORT_FAILED").with("detail", std::string(e.GetMessageString()));
        }
        if (r.IsNull()) return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("brep parse"));
        std::vector<TopoDS_Shape> faces;
        for (TopExp_Explorer ex(r, TopAbs_FACE); ex.More(); ex.Next()) faces.push_back(ex.Current());
        if (faces.size() != 1 || !solidsOf(r).empty()) return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("not one face"));
        return faceShape(TopoDS::Face(faces.front()));
    }
    Result<Shape> facePrism(const Shape& face, const Vec3& v) const override {
        if (face.null() || D(face).faces.Extent() != 1 || !D(face).solids.empty())
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("face"));
        if (!v.allFinite() || v.norm() < KERNEL_MIN_DIMENSION || v.cwiseAbs().maxCoeff() > KERNEL_MAX_COORD)
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("v"));
        BRepPrimAPI_MakePrism prism(D(face).faces(1), gp_Vec(v.x(), v.y(), v.z()), true);
        if (!prism.IsDone()) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("prism"));
        const auto solids = solidsOf(prism.Shape());
        if (solids.size() != 1) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("solid"));
        return validBuilt(wrap(makeShapeData(solids)));
    }

    Result<std::string> shapesToBlob(const std::vector<Shape>& shapes) const override {
        try {
            BRep_Builder b;
            TopoDS_Compound top;
            b.MakeCompound(top);
            for (const auto& s : shapes) {
                if (s.null()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("shapes"));
                TopoDS_Compound c;
                b.MakeCompound(c);
                for (const auto& solid : D(s).solids) b.Add(c, solid);
                b.Add(top, c);
            }
            std::ostringstream os(std::ios::binary);
            BinTools::Write(top, os,  false,  false, BinTools_FormatVersion_CURRENT);
            if (!os) return Error("KERNEL_INTERNAL").with("name", std::string("shapesToBlob")).with("detail", std::string("blob write"));
            return os.str();
        } catch (...) {
            throw;
        }
    }

    Result<std::vector<Shape>> shapesFromBlob(const std::string& blob) const override {
        try {
            std::istringstream is(blob, std::ios::binary);
            TopoDS_Shape top;
            BinTools::Read(top, is);
            if (top.IsNull() || top.ShapeType() != TopAbs_COMPOUND)
                return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("blob structure"));
            std::vector<Shape> out;
            for (TopoDS_Iterator it(top,  false,  false); it.More(); it.Next()) {
                const TopoDS_Shape& c = it.Value();
                if (c.ShapeType() != TopAbs_COMPOUND) return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("blob structure"));
                std::vector<TopoDS_Shape> solids, sheets;
                for (TopoDS_Iterator si(c, false, false); si.More(); si.Next()) {
                    if (si.Value().ShapeType() == TopAbs_SOLID) solids.push_back(si.Value());
                    else if (si.Value().ShapeType() == TopAbs_SHELL) sheets.push_back(si.Value());
                    else return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("blob structure"));
                }
                out.push_back(wrap(makeShapeData(solids, sheets)));
                if (!lightValid(D(out.back()))) return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("invalid"));
            }
            return out;
        } catch (const Standard_Failure& e) {
            return Error("KERNEL_IMPORT_FAILED").with("detail", std::string(e.GetMessageString()));
        } catch (...) {
            return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("blob read"));
        }
    }

    Status writeStep(const std::string& path, const StepModel& model, const Cancel* cancel = nullptr) const override {
        if (auto bad = checkExchangeModel(model)) return *bad;
        if (!exchange_.writeStep) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("step"));
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        return exchange_.writeStep(*this, path, model, cancel);
    }
    Status writeIges(const std::string& path, const StepModel& model, const IgesWriteOptions& options) const override {
        if (auto bad = checkExchangeModel(model)) return *bad;
        if (!exchange_.writeIges) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("iges"));
        return exchange_.writeIges(*this, path, model, options);
    }
    std::optional<Error> checkExchangeModel(const StepModel& model) const {
        const int n = static_cast<int>(model.products.size());
        if (model.root < 0 || model.root >= n)
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("root")).with("actual", double(model.root));
        for (const auto& p : model.products)
            for (const auto& c : p.components)
                if (c.product < 0 || c.product >= n)
                    return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("product")).with("actual", double(c.product));
        std::vector<int> state(size_t(n), 0);
        std::function<bool(int)> acyclic = [&](int i) {
            if (state[size_t(i)] == 1) return false;
            if (state[size_t(i)] == 2) return true;
            state[size_t(i)] = 1;
            for (const auto& c : model.products[size_t(i)].components)
                if (!acyclic(c.product)) return false;
            state[size_t(i)] = 2;
            return true;
        };
        for (int i = 0; i < n; ++i)
            if (!acyclic(i)) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("components")).with("detail", std::string("cycle"));
        for (const auto& p : model.products)
            if (p.shape) (void)D(*p.shape);
        return std::nullopt;
    }

    Result<Shape> solidFromFaces(const SolidSpec& spec, const Cancel* cancel) const override {
        auto r = occt::buildSolidFromFaces(spec, cancel);
        if (!r) return r.error();
        return validBuilt(wrap(makeShapeData(solidsOf(*r))));
    }
    Result<Shape> solidFromSurface(const BSplineSurfaceSpec& spec, const Cancel* cancel) const override {
        auto r = occt::buildSolidFromSurface(spec, cancel);
        if (!r) return r.error();
        return validBuilt(wrap(makeShapeData(solidsOf(*r))));
    }
    Result<Shape> prismFromSurface(const BSplineSurfaceSpec& spec, const Vec3& dir, const Cancel* cancel) const override {
        if (!dir.allFinite() || dir.norm() < KERNEL_MIN_DIMENSION || dir.cwiseAbs().maxCoeff() > KERNEL_MAX_COORD)
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("dir"));
        auto r = occt::buildPrismFromSurface(spec, dir, cancel);
        if (!r) return r.error();
        return validBuilt(wrap(makeShapeData(solidsOf(*r))));
    }
    Result<TopoDS_Shape> sheetShape(const SheetSpec& s, std::vector<TopoDS_Face>& faces) const {
        if (s.surface.has_value() == !s.body.null()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("sheet"));
        std::vector<TopoDS_Face> in;
        if (s.surface) {
            auto f = occt::buildSheetFace(*s.surface);
            if (!f) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("surface"));
            in.push_back(*f);
        } else {
            const OcctShape& d = D(s.body);
            if (s.faces.empty()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("sheet"));
            for (int f : s.faces) {
                if (f < 0 || f >= d.faces.Extent())
                    return Error("KERNEL_INVALID_INDEX").with("name", std::string("face")).with("actual", static_cast<double>(f));
                BRepBuilderAPI_Copy cp(d.faces(f + 1));
                in.push_back(TopoDS::Face(cp.Shape()));
            }
        }
        BRepBuilderAPI_Sewing sew(KERNEL_SURFACE_SEW_TOL);
        for (const auto& f : in) sew.Add(f);
        sew.Perform();
        faces.clear();
        const TopoDS_Shape sewn = sew.SewedShape();
        for (const auto& f : in) {
            TopoDS_Face g = f;
            if (sew.IsModified(f))
                for (TopExp_Explorer ex(sew.Modified(f), TopAbs_FACE); ex.More(); ex.Next()) g = TopoDS::Face(ex.Current());
            faces.push_back(g);
        }
        return sewn;
    }

    static std::pair<gp_Pnt, gp_Dir> sheetNormal(const TopoDS_Face& f, const gp_Pnt& p) {
        Handle(Geom_Surface) sf = BRep_Tool::Surface(f);
        GeomAPI_ProjectPointOnSurf pr(p, sf);
        double u = 0, v = 0;
        if (pr.NbPoints() > 0) pr.LowerDistanceParameters(u, v);
        GeomLProp_SLProps pp(sf, u, v, 1, 1e-9);
        gp_Dir n = pp.IsNormalDefined() ? pp.Normal() : gp_Dir(0, 0, 1);
        if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
        return {sf->Value(u, v), n};
    }
    static std::pair<gp_Pnt, gp_Dir> facePoint(const TopoDS_Face& f) {
        GProp_GProps g;
        BRepGProp::SurfaceProperties(f, g);
        auto [p, n] = sheetNormal(f, g.CentreOfMass());
        double u0, u1, v0, v1;
        BRepTools::UVBounds(f, u0, u1, v0, v1);
        Handle(Geom_Surface) sf = BRep_Tool::Surface(f);
        GeomAPI_ProjectPointOnSurf pr(p, sf);
        double u = (u0 + u1) / 2, v = (v0 + v1) / 2;
        if (pr.NbPoints() > 0) pr.LowerDistanceParameters(u, v);
        BRepTopAdaptor_FClass2d cl(f, 1e-7);
        if (cl.Perform(gp_Pnt2d(u, v)) == TopAbs_OUT) {
            for (int i = 1; i < 10; ++i)
                for (int j = 1; j < 10; ++j) {
                    const double uu = u0 + (u1 - u0) * i / 10, vv = v0 + (v1 - v0) * j / 10;
                    if (cl.Perform(gp_Pnt2d(uu, vv)) != TopAbs_OUT) {
                        u = uu, v = vv;
                        i = j = 10;
                    }
                }
        }
        GeomLProp_SLProps pp(sf, u, v, 1, 1e-9);
        gp_Dir nn = pp.IsNormalDefined() ? pp.Normal() : n;
        if (f.Orientation() == TopAbs_REVERSED) nn.Reverse();
        return {sf->Value(u, v), nn};
    }

    static std::optional<Error> curvatureLimit(const std::vector<TopoDS_Face>& faces, double t, SheetSide side) {
        const int n = 24;
        for (const auto& f : faces) {
            Handle(Geom_Surface) sf = BRep_Tool::Surface(f);
            double u0, u1, v0, v1;
            BRepTools::UVBounds(f, u0, u1, v0, v1);
            BRepTopAdaptor_FClass2d cl(f, 1e-7);
            const double rev = f.Orientation() == TopAbs_REVERSED ? -1 : 1;
            for (int i = 0; i <= n; ++i)
                for (int j = 0; j <= n; ++j) {
                    const double u = u0 + (u1 - u0) * i / n, v = v0 + (v1 - v0) * j / n;
                    if (cl.Perform(gp_Pnt2d(u, v)) == TopAbs_OUT) continue;
                    GeomLProp_SLProps pp(sf, u, v, 2, 1e-9);
                    if (!pp.IsCurvatureDefined()) continue;
                    for (double k : {pp.MaxCurvature() * rev, pp.MinCurvature() * rev}) {
                        auto reach = [&](double s, double h) { return s * k > 0 && h * std::abs(k) >= 1 - 1e-9; };
                        const bool bad = side == SheetSide::Normal ? reach(1, t) : side == SheetSide::Reverse ? reach(-1, t) : (reach(1, t / 2) || reach(-1, t / 2));
                        if (bad) {
                            const gp_Pnt p = sf->Value(u, v);
                            return Error("KERNEL_BUILD_FAILED")
                                .with("detail", std::string("curvature"))
                                .with("radius", 1 / std::abs(k))
                                .with("point", std::vector<std::string>{std::to_string(p.X()), std::to_string(p.Y()), std::to_string(p.Z())});
                        }
                    }
                }
        }
        return std::nullopt;
    }

    Result<OpResult> thickenSheet(const SheetSpec& spec, double t, SheetSide side, const Cancel* cancel) const override {
        if (!(t >= KERNEL_MIN_DIMENSION && t <= KERNEL_MAX_COORD))
            return Error("KERNEL_INVALID_DIMENSION").with("name", std::string("thickness")).with("actual", t)
                .with("expected", t > KERNEL_MAX_COORD ? KERNEL_MAX_COORD : KERNEL_MIN_DIMENSION);
        std::vector<TopoDS_Face> faces;
        auto sh = sheetShape(spec, faces);
        if (!sh) return sh.error();
        if (auto e = curvatureLimit(faces, t, side)) return *e;
        if (spec.surface)
            if (auto at = occt::sheetSelfIntersection(*spec.surface))
                return Error("KERNEL_BUILD_FAILED")
                    .with("detail", std::string("self-intersection"))
                    .with("point", std::vector<std::string>{std::to_string(at->x()), std::to_string(at->y()), std::to_string(at->z())});
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        try {
            const double back0 = side == SheetSide::Normal ? 0 : side == SheetSide::Reverse ? -t : -t / 2;
            TopoDS_Shape built;
            if (spec.surface) {
                auto b = occt::buildThickSurface(*spec.surface, back0, back0 + t, cancel);
                if (!b) return b.error();
                built = *b;
            }
            TopoDS_Shape base = *sh;
            double off = side == SheetSide::Reverse ? -t : t;
            if (built.IsNull() && side == SheetSide::Symmetric) {
                BRepOffsetAPI_MakeOffsetShape mo;
                mo.PerformBySimple(base, -t / 2);
                if (!mo.IsDone()) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("solid"));
                base = mo.Shape();
            }
            if (built.IsNull()) {
                BRepOffsetAPI_MakeThickSolid mk;
                mk.MakeThickSolidBySimple(base, off);
                mk.Build();
                if (!mk.IsDone()) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("solid"));
                built = mk.Shape();
            }
            const auto solids = solidsOf(built);
            if (solids.size() != 1) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("solid"));
            TopoDS_Solid sol = TopoDS::Solid(solids.front());
            BRepLib::OrientClosedSolid(sol);
            TopoDS_Shape body = sol;
            if (!BRepCheck_Analyzer(body).IsValid()) {
                ShapeFix_Shape sfs(body);
                sfs.SetPrecision(KERNEL_SURFACE_SEW_TOL);
                sfs.SetMaxTolerance(1e-3);
                sfs.Perform();
                TopExp_Explorer fe(sfs.Shape(), TopAbs_SOLID);
                if (!fe.More()) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("solid"));
                body = fe.Current();
            }
            auto sd = makeShapeData({body});
            Shape out = wrap(sd);
            if (const auto vr = checkValidity(out); !vr.valid)
                return Error("KERNEL_BUILD_FAILED").with("detail", std::string("invalid")).with("issues", vr.issues);
            const double back = side == SheetSide::Normal ? 0 : side == SheetSide::Reverse ? -t : -t / 2, front = back + t;
            const double tol = std::max(1e-6, 1e-4 * t);
            OpResult r;
            r.shape = out;
            r.history.faceOrigins.assign(size_t(sd->faces.Extent()), {});
            for (int fi = 1; fi <= sd->faces.Extent(); ++fi) {
                const auto [p, nf] = facePoint(TopoDS::Face(sd->faces(fi)));
                int best = -1;
                double bestDist = 0;
                gp_Dir ns;
                gp_Pnt q;
                for (size_t k = 0; k < faces.size(); ++k) {
                    BRepExtrema_DistShapeShape ds(BRepBuilderAPI_MakeVertex(p).Vertex(), faces[k]);
                    if (!ds.IsDone() || ds.NbSolution() == 0) continue;
                    if (best < 0 || ds.Value() < bestDist) {
                        best = int(k), bestDist = ds.Value();
                        std::tie(q, ns) = sheetNormal(faces[k], ds.PointOnShape2(1));
                    }
                }
                Origin o;
                o.kind = Origin::Kind::Profile;
                o.role = ProfileRole::Side;
                if (best >= 0 && std::abs(gp_Vec(nf).Dot(gp_Vec(ns))) > 0.99) {
                    const double dsg = gp_Vec(q, p).Dot(gp_Vec(ns));
                    if (std::abs(dsg - back) < tol) o.kind = Origin::Kind::FromFace, o.input = {0, best};
                    else if (std::abs(dsg - front) < tol) o.kind = Origin::Kind::Offset, o.input = {0, best};
                }
                r.history.faceOrigins[size_t(fi - 1)].push_back(o);
            }
            return r;
        } catch (const Standard_Failure& e) {
            return Error("KERNEL_BUILD_FAILED").with("detail", std::string("exception ") + e.what());
        }
    }

    Result<OpResult> trimBySheet(const Shape& body, const SheetSpec& spec, bool keepNormal, const Cancel* cancel) const override {
        if (body.null() || D(body).solids.empty()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("operand"));
        std::vector<TopoDS_Face> faces;
        auto sh = sheetShape(spec, faces);
        if (!sh) return sh.error();
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        try {
            const std::shared_ptr<OcctShape> own = topologyCopy(body);
            const OcctShape& d = own ? *own : D(body);
            BRepAlgoAPI_Splitter sp;
            TopTools_ListOfShape args, tools;
            for (const auto& s : d.solids) args.Append(s);
            tools.Append(*sh);
            sp.SetArguments(args);
            sp.SetTools(tools);
            if (!occt::runCancellable(cancel, [&](const Message_ProgressRange& range) { sp.Build(range); })) return Error("KERNEL_CANCELLED");
            if (!sp.IsDone()) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("split"));
            const auto parts = solidsOf(sp.Shape());
            if (parts.size() <= d.solids.size()) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("not divided"));
            occt::ShapeIndexMap sheetImages;
            for (const auto& f : faces) {
                sheetImages.Add(f);
                for (const TopoDS_Shape& m : sp.Modified(f)) sheetImages.Add(m);
            }
            std::vector<TopoDS_Shape> kept;
            for (const auto& part : parts) {
                int sideOf = 0;
                for (TopExp_Explorer ex(part, TopAbs_FACE); ex.More() && !sideOf; ex.Next()) {
                    if (!sheetImages.Contains(ex.Current())) continue;
                    const auto [p, nf] = facePoint(TopoDS::Face(ex.Current()));
                    for (const auto& f : faces) {
                        BRepExtrema_DistShapeShape ds(BRepBuilderAPI_MakeVertex(p).Vertex(), f);
                        if (!ds.IsDone() || ds.NbSolution() == 0 || ds.Value() > 1e-4) continue;
                        const gp_Dir ns = sheetNormal(f, ds.PointOnShape2(1)).second;
                        sideOf = gp_Vec(nf).Dot(gp_Vec(ns)) > 0 ? -1 : 1;
                        break;
                    }
                }
                if (sideOf == (keepNormal ? 1 : -1)) kept.push_back(part);
            }
            if (kept.empty()) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("empty"));
            auto sd = makeShapeData(kept);
            Shape out = wrap(sd);
            if (!checkValidity(out).valid) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("invalid"));
            OpResult r;
            r.shape = out;
            r.history.faceOrigins.assign(size_t(sd->faces.Extent()), {});
            occt::recordFaceHistory(sp, d.faces, 0, sd->faces, r);
            occt::ShapeIndexMap sheetMap;
            for (const auto& f : faces) sheetMap.Add(f);
            occt::recordFaceHistory(sp, sheetMap, 1, sd->faces, r);
            return r;
        } catch (const Standard_Failure& e) {
            return Error("KERNEL_BUILD_FAILED").with("detail", std::string("exception ") + e.what());
        }
    }

    static std::optional<Error> mapError(const DevelopMap& m) {
        auto bad = [](const char* n) { return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string(n)); };
        auto finite = [](const Vec3& v) { return v.allFinite() && v.cwiseAbs().maxCoeff() <= KERNEL_MAX_COORD; };
        if (!finite(m.origin) || !occt::isUnit(m.axis) || !occt::isUnit(m.xRef) || std::abs(m.axis.dot(m.xRef)) > KERNEL_AXIS_ANGLE_TOL)
            return bad("map");
        const bool curved = m.kind != DevelopMap::Kind::Plane;
        if (curved && !(m.radius >= KERNEL_MIN_DIMENSION && m.radius <= KERNEL_MAX_COORD)) return bad("radius");
        if (m.kind == DevelopMap::Kind::Cone && !(m.halfAngle >= KERNEL_MIN_ANGLE && m.halfAngle <= PI / 2 - KERNEL_MIN_ANGLE))
            return bad("halfAngle");
        return std::nullopt;
    }
    Result<OpResult> knurlCut(const Shape& target, const Shape& tools, const KnurlSpec& spec, const Cancel* cancel) const override {
        auto unsupported = [](const std::string& why) {
            return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("knurlCut")).with("detail", why);
        };
        if (const char* v = std::getenv("CONSTRUE_KERNEL_KNURL"); v && std::string(v) == "0") return unsupported("off");
        const OcctShape& dt = D(target);
        const OcctShape& dl = D(tools);
        const int n = spec.count, systems = spec.systems;
        if (dt.solids.size() != 1) return unsupported("solids");
        if (n < 3 || (systems != 1 && systems != 2) || int(dl.solids.size()) != systems || !(spec.z1 > spec.z0)) return unsupported("tools");
        try {
            const gp_Ax3 frame(toPnt(spec.origin), toDir(spec.axis), toDir(spec.xDir));
            gp_Trsf toLocal;
            toLocal.SetTransformation(frame);
            struct ToolFaces {
                int plus = -1, minus = -1, cap = -1;
            };
            std::vector<ToolFaces> tf(static_cast<size_t>(systems));
            for (int i = 0; i < systems; ++i) {
                const int s = i, k = 0;
                const TopoDS_Shape& sol = dl.solids[size_t(i)];
                NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> own;
                TopExp::MapShapes(sol, TopAbs_FACE, own);
                NCollection_IndexedDataMap<TopoDS_Shape, NCollection_List<TopoDS_Shape>, TopTools_ShapeMapHasher> ef;
                TopExp::MapShapesAndAncestors(sol, TopAbs_EDGE, TopAbs_FACE, ef);
                for (int e = 1; e <= ef.Extent(); ++e) {
                    const BRepAdaptor_Curve cv(TopoDS::Edge(ef.FindKey(e)));
                    bool onVertex = true;
                    for (int j = 0; j <= 4 && onVertex; ++j) {
                        const gp_Pnt q = cv.Value(cv.FirstParameter() + (cv.LastParameter() - cv.FirstParameter()) * j / 4).Transformed(toLocal);
                        onVertex = std::abs(std::hypot(q.X(), q.Y()) - spec.vertex) < 1e-6;
                    }
                    if (!onVertex || ef(e).Extent() != 2) continue;
                    for (const TopoDS_Shape& f : ef(e)) {
                        const BRepAdaptor_Surface sa(TopoDS::Face(f));
                        const gp_Pnt q = sa.Value((sa.FirstUParameter() + sa.LastUParameter()) / 2, (sa.FirstVParameter() + sa.LastVParameter()) / 2)
                                             .Transformed(toLocal);
                        const double turn = k * 2 * PI / n + (s == 0 ? 1 : -1) * spec.twist * (q.Z() - spec.z0) / (spec.z1 - spec.z0);
                        const double a = std::remainder(std::atan2(q.Y(), q.X()) - turn, 2 * PI);
                        (a > 0 ? tf[size_t(i)].plus : tf[size_t(i)].minus) = own.FindIndex(f) - 1;
                    }
                }
                for (TopExp_Explorer ex(sol, TopAbs_FACE); ex.More(); ex.Next()) {
                    const BRepAdaptor_Surface sa(TopoDS::Face(ex.Current()), false);
                    if (sa.GetType() != GeomAbs_Plane) continue;
                    const gp_Pln pl = sa.Plane().Transformed(toLocal);
                    if (std::abs(std::abs(pl.Axis().Direction().Z()) - 1) < 1e-9 && std::abs(pl.Location().Z() - spec.z1) < 1e-7)
                        tf[size_t(i)].cap = own.FindIndex(ex.Current()) - 1;
                }
                if (tf[size_t(i)].plus < 0 || tf[size_t(i)].minus < 0 || tf[size_t(i)].cap < 0) return unsupported("tool faces");
            }
            occt::KnurlParams kp;
            kp.frame = frame;
            kp.vertex = spec.vertex, kp.half = spec.half, kp.sideEnd = spec.sideEnd, kp.outer = spec.outer;
            kp.count = n, kp.z0 = spec.z0, kp.z1 = spec.z1, kp.twist = spec.twist, kp.systems = systems;
            std::string why;
            auto res = occt::knurlCut(dt.shape, kp, cancel, &why);
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            if (!res) return unsupported(why);
            auto sd = makeShapeData(solidsOf(res->solid));
            NCollection_IndexedDataMap<TopoDS_Shape, NCollection_List<TopoDS_Shape>, TopTools_ShapeMapHasher> edgeFaces;
            TopExp::MapShapesAndAncestors(sd->shape, TopAbs_EDGE, TopAbs_FACE, edgeFaces);
            for (int e = 1; e <= edgeFaces.Extent(); ++e)
                if (edgeFaces(e).Extent() != 2) return unsupported("result");
            OpResult r;
            r.history.faceOrigins.assign(size_t(sd->faces.Extent()), {});

            for (const auto& [face, origins] : res->faces) {
                const int fi = sd->faces.FindIndex(face);
                if (fi <= 0) return unsupported("result faces");
                for (const auto& o : origins) {
                    Origin h;
                    h.kind = Origin::Kind::FromFace;
                    if (o.kind == occt::KnurlOrigin::Kind::Body) {
                        const int bi = dt.faces.FindIndex(o.body);
                        if (bi <= 0) return unsupported("body face");
                        h.input = {0, bi - 1};
                        h.modified = o.modified;
                    } else {
                        const ToolFaces& t = tf[size_t(o.system)];
                        h.input = {1 + o.system * n + o.copy, o.kind == occt::KnurlOrigin::Kind::Cap ? t.cap : o.side > 0 ? t.plus : t.minus};
                        h.modified = true;
                    }
                    r.history.faceOrigins[size_t(fi - 1)].push_back(h);
                }
            }
            r.shape = wrap(sd);
            return r;
        } catch (const Standard_Failure&) {
            return unsupported("exception");
        }
    }

    Result<FaceBlend> faceBlendTool(const Shape& body, const std::vector<int>& faces1, const std::vector<int>& faces2, double radius,
                                    const Cancel* cancel, int corner = 0) const override {
        const OcctShape& d = D(body);
        const int nf = d.faces.Extent();
        if (faces1.empty() || faces2.empty() || !(radius > KERNEL_MIN_DIMENSION))
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string(faces1.empty() || faces2.empty() ? "faces" : "radius"));
        std::vector<TopoDS_Face> f1, f2;
        for (const auto* set : {&faces1, &faces2})
            for (int f : *set) {
                if (f < 0 || f >= nf) return Error("KERNEL_INVALID_INDEX").with("name", std::string("faces"));
                (set == &faces1 ? f1 : f2).push_back(TopoDS::Face(d.faces(f + 1)));
            }
        std::optional<Error> firstError;
        bool narrowed = false;
        for (const auto& [extend, narrow] : {std::pair{true, true}, std::pair{true, false}, std::pair{false, true}, std::pair{false, false}}) {
            if (!narrow && !narrowed) continue;
            narrowed = false;
            auto blend = occt::faceBlendSolid(d.shape, f1, f2, radius, cancel, extend, corner, narrow, &narrowed);
            if (!blend) {
                if (blend.error().code == "KERNEL_CANCELLED") return blend.error();
                if (!firstError) firstError = blend.error();
                continue;
            }
            auto sd = makeShapeData(blend->solids);
            FaceBlend out;
            out.cut = blend->cut;
            if (!blend->sectors.empty()) {
                auto bd = makeShapeData(blend->sectors);
                out.sector.history.faceOrigins.assign(bd->faces.Extent(), {});
                for (auto& o : out.sector.history.faceOrigins) {
                    Origin x;
                    x.kind = Origin::Kind::Profile;
                    x.role = ProfileRole::Side;
                    x.segment = "ball1";
                    o.push_back(x);
                }
                out.sector.shape = wrap(bd);
            }
            OpResult& r = out.tool;
            r.history.faceOrigins.assign(sd->faces.Extent(), {});
            for (const auto& [face, label] : blend->labels) {
                const int fi = sd->faces.FindIndex(face);
                if (fi <= 0) continue;
                Origin o;
                o.kind = Origin::Kind::Profile;
                o.role = label == "capStart" ? ProfileRole::CapStart : label == "capEnd" ? ProfileRole::CapEnd : ProfileRole::Side;
                if (o.role == ProfileRole::Side) o.segment = label;
                r.history.faceOrigins[fi - 1].push_back(o);
            }
            bool historyOk = true;
            for (auto& o : r.history.faceOrigins) {
                historyOk = historyOk && !o.empty();
                sortOrigins(o);
            }
            r.shape = wrap(sd);
            if (!historyOk || !checkValidity(r.shape).valid || !(volume(r.shape) > 0)) {
                if (!firstError) firstError = Error("KERNEL_RESULT_INVALID").with("name", std::string("faceBlendTool"));
                continue;
            }
            return out;
        }
        return *firstError;
    }
    static std::optional<TopoDS_Wire> logicalWire(const OcctShape& d, const LogicalEdge& L) {
        try {
            BRepBuilderAPI_MakeWire w;
            for (int ke : L.edges) w.Add(TopoDS::Edge(d.edges(ke + 1)));
            if (!w.IsDone()) return std::nullopt;
            return w.Wire();
        } catch (const Standard_Failure&) {
            return std::nullopt;
        }
    }
    static bool spineReversed(const OcctShape& d, const LogicalEdge& L, const TopoDS_Wire& w) {
        if (L.ends.empty()) return false;
        TopoDS_Vertex v0, v1;
        TopExp::Vertices(w, v0, v1);
        if (v0.IsNull() || v1.IsNull()) return false;
        const gp_Pnt e = BRep_Tool::Pnt(TopoDS::Vertex(d.vertices(L.ends[0] + 1)));
        return BRep_Tool::Pnt(v1).Distance(e) < BRep_Tool::Pnt(v0).Distance(e);
    }
    static std::vector<std::pair<double, double>> flipped(std::vector<std::pair<double, double>> law) {
        for (auto& [t, r] : law) t = 1 - t;
        std::reverse(law.begin(), law.end());
        return law;
    }
    Result<FaceBlend> sectionBlendResult(const occt::SectionBlendSolid& s, const char* name) const {
        auto sd = makeShapeData({s.solid});
        FaceBlend out;
        out.cut = s.cut;
        OpResult& r = out.tool;
        r.history.faceOrigins.assign(sd->faces.Extent(), {});
        for (const auto& [face, label] : s.labels) {
            const int fi = sd->faces.FindIndex(face);
            if (fi <= 0) continue;
            Origin o;
            o.kind = Origin::Kind::Profile;
            o.role = label == "capStart" ? ProfileRole::CapStart : label == "capEnd" ? ProfileRole::CapEnd : ProfileRole::Side;
            if (o.role == ProfileRole::Side) o.segment = label;
            r.history.faceOrigins[fi - 1].push_back(o);
        }
        for (auto& o : r.history.faceOrigins)
            if (o.empty()) {
                Origin x;
                x.kind = Origin::Kind::Profile;
                x.role = ProfileRole::Side;
                x.segment = "side1";
                o.push_back(x);
            }
        r.shape = wrap(sd);
        if (!checkValidity(r.shape).valid || !(volume(r.shape) > 0))
            return Error("KERNEL_RESULT_INVALID").with("name", std::string(name));
        if (!s.sector.IsNull()) {
            auto bd = makeShapeData({s.sector});
            out.sector.history.faceOrigins.assign(bd->faces.Extent(), {});
            for (auto& o : out.sector.history.faceOrigins) {
                Origin x;
                x.kind = Origin::Kind::Profile;
                x.role = ProfileRole::Side;
                x.segment = "ball1";
                o.push_back(x);
            }
            out.sector.shape = wrap(bd);
            if (!checkValidity(out.sector.shape).valid) out.sector = OpResult{};
        }
        return out;
    }
    Result<FaceBlend> edgeBlendTool(const Shape& body, int edge, const std::vector<std::pair<double, double>>& law, bool chamfer,
                                    const Cancel* cancel) const override {
        const CanonicalTopology& ct = topology(body);
        if (edge < 0 || edge >= int(ct.logicalEdges.size()))
            return Error("KERNEL_INVALID_INDEX").with("name", std::string("logicalEdge")).with("actual", double(edge));
        if (law.empty()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("law"));
        for (const auto& [t, r] : law)
            if (!(t >= 0 && t <= 1) || !(r >= 0 && r <= KERNEL_MAX_COORD))
                return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("law"));
        const OcctShape& d = D(body);
        const LogicalEdge& L = ct.logicalEdges[size_t(edge)];
        const auto w = logicalWire(d, L);
        if (!w) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("edgeBlendTool")).with("detail", std::string("spine"));
        auto r = occt::edgeSectionBlend(d.shape, *w, TopoDS::Face(d.faces(L.faces.first + 1)), TopoDS::Face(d.faces(L.faces.second + 1)),
                                        spineReversed(d, L, *w) ? flipped(law) : law,
                                        chamfer ? occt::SectionKind::Chamfer : occt::SectionKind::Fillet, cancel);
        if (!r) return r.error();
        return sectionBlendResult(*r, "edgeBlendTool");
    }
    Result<std::vector<std::pair<double, double>>> edgeBlendLimits(const Shape& body, int edge, double size, int samples, bool chamfer,
                                                                   const Cancel* cancel) const override {
        const CanonicalTopology& ct = topology(body);
        if (edge < 0 || edge >= int(ct.logicalEdges.size()))
            return Error("KERNEL_INVALID_INDEX").with("name", std::string("logicalEdge")).with("actual", double(edge));
        if (!(size >= KERNEL_MIN_DIMENSION && size <= KERNEL_MAX_COORD) || samples < 1)
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string(samples < 1 ? "samples" : "size"));
        const OcctShape& d = D(body);
        const LogicalEdge& L = ct.logicalEdges[size_t(edge)];
        const auto w = logicalWire(d, L);
        if (!w) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("edgeBlendLimits")).with("detail", std::string("spine"));
        auto lim = occt::edgeSectionLimits(d.shape, *w, TopoDS::Face(d.faces(L.faces.first + 1)), TopoDS::Face(d.faces(L.faces.second + 1)),
                                           size, samples, chamfer ? occt::SectionKind::Chamfer : occt::SectionKind::Fillet, cancel);
        if (lim && spineReversed(d, L, *w)) *lim = flipped(*lim);
        return lim;
    }
    Result<FaceBlend> fullRoundTool(const Shape& body, int spine, int side1, int side2, int middle, const Cancel* cancel) const override {
        const CanonicalTopology& ct = topology(body);
        const OcctShape& d = D(body);
        const int nf = d.faces.Extent();
        if (spine < 0 || spine >= int(ct.logicalEdges.size()))
            return Error("KERNEL_INVALID_INDEX").with("name", std::string("logicalEdge")).with("actual", double(spine));
        for (int f : {side1, side2, middle})
            if (f < 0 || f >= nf) return Error("KERNEL_INVALID_INDEX").with("name", std::string("faces"));
        const auto w = logicalWire(d, ct.logicalEdges[size_t(spine)]);
        if (!w) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("fullRoundTool")).with("detail", std::string("spine"));
        auto r = occt::fullRoundSectionBlend(d.shape, *w, TopoDS::Face(d.faces(side1 + 1)), TopoDS::Face(d.faces(side2 + 1)),
                                             TopoDS::Face(d.faces(middle + 1)), cancel);
        if (!r) return r.error();
        return sectionBlendResult(*r, "fullRoundTool");
    }
    Result<OpResult> developedSolid(const DevelopedSpec& spec, const Cancel* cancel) const override {
        const DevelopMap& m = spec.map;
        auto bad = [](const char* n) { return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string(n)); };
        if (auto e = mapError(m)) return *e;
        const bool curved = m.kind != DevelopMap::Kind::Plane;
        if (!std::isfinite(spec.inner) || !std::isfinite(spec.outer) || std::abs(spec.inner) > KERNEL_MAX_COORD ||
            std::abs(spec.outer) > KERNEL_MAX_COORD)
            return bad("thickness");
        const double T = spec.outer - spec.inner;
        if (!(T >= KERNEL_MIN_DIMENSION)) {
            Error e("KERNEL_INVALID_DIMENSION");
            e.with("name", std::string("thickness")).with("actual", T).with("expected", KERNEL_MIN_DIMENSION);
            return e;
        }
        const double rIn = m.kind == DevelopMap::Kind::Cylinder ? m.radius + spec.inner
                           : m.kind == DevelopMap::Kind::Cone   ? m.radius + spec.inner * std::cos(m.halfAngle)
                                                                : 1.0;
        if (curved && !(rIn >= KERNEL_MIN_DIMENSION)) return bad("inner");
        Profile p;
        auto info = validateProfile(spec.region, &p);
        if (!info) return info.error();
        std::vector<Profile> minus;
        for (const auto& q : spec.minus) {
            Profile n;
            auto mi = validateProfile(q, &n);
            if (!mi) return mi.error();
            if (std::abs(std::abs(n.plane.normal.dot(p.plane.normal)) - 1) > KERNEL_AXIS_ANGLE_TOL ||
                std::abs((n.plane.origin - p.plane.origin).dot(p.plane.normal)) > KERNEL_PROFILE_GAP_TOL)
                return bad("minus");
            minus.push_back(std::move(n));
        }
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        auto bf = buildFace(p);
        if (!bf) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid"));
        std::vector<std::pair<TopoDS_Shape, SegmentId>> edgeIds = bf->edgeIds;
        std::vector<TopoDS_Face> faces{bf->face};
        if (!minus.empty()) {
            ShapeList args, tools;
            args.Append(bf->face);
            for (const auto& q : minus) {
                auto mf = buildFace(q);
                if (!mf) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid"));
                tools.Append(mf->face);
                edgeIds.insert(edgeIds.end(), mf->edgeIds.begin(), mf->edgeIds.end());
            }
            BRepAlgoAPI_Cut cut;
            cut.SetArguments(args);
            cut.SetTools(tools);
            cut.SetRunParallel(occtParallel());
            if (!occt::buildCancellable(cut, cancel)) return Error("KERNEL_CANCELLED");
            if (!cut.IsDone() || cut.HasErrors()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid"));
            std::vector<std::pair<TopoDS_Shape, SegmentId>> next;
            for (const auto& [e, id] : edgeIds) {
                const ShapeList& mod = cut.Modified(e);
                if (!mod.IsEmpty())
                    for (const TopoDS_Shape& x : mod) next.push_back({x, id});
                else if (!cut.IsDeleted(e))
                    next.push_back({e, id});
            }
            edgeIds = std::move(next);
            faces.clear();
            for (TopExp_Explorer ex(cut.Shape(), TopAbs_FACE); ex.More(); ex.Next()) faces.push_back(TopoDS::Face(ex.Current()));
            if (faces.empty()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid")).with("detail", std::string("empty"));
        }
        auto pieces = occt::developFaces(faces, p.plane, m, spec.inner, T, cancel);
        if (!pieces) return pieces.error();
        std::vector<TopoDS_Shape> solids;
        for (const auto& pc : *pieces) solids.push_back(pc.solid);
        auto sd = makeShapeData(solids);
        OpResult r;
        r.history.faceOrigins.assign(sd->faces.Extent(), {});
        auto idOf = [&](const TopoDS_Shape& planar) -> const SegmentId* {
            for (const auto& [e, id] : edgeIds)
                if (e.IsSame(planar)) return &id;
            return nullptr;
        };
        for (const auto& pc : *pieces) {
            std::set<int> tagged;
            if (const int fi = sd->faces.FindIndex(pc.base); fi > 0) {
                Origin o;
                o.kind = Origin::Kind::Profile;
                o.role = ProfileRole::CapStart;
                r.history.faceOrigins[fi - 1].push_back(o);
                tagged.insert(fi);
            }
            NCollection_IndexedDataMap<TopoDS_Shape, ShapeList, TopTools_ShapeMapHasher> edgeFaces;
            TopExp::MapShapesAndAncestors(pc.solid, TopAbs_EDGE, TopAbs_FACE, edgeFaces);
            for (const auto& [ne, planar] : pc.edges) {
                const SegmentId* id = idOf(planar);
                const int ei = edgeFaces.FindIndex(ne);
                if (!id || ei <= 0) continue;
                for (const TopoDS_Shape& g : edgeFaces(ei)) {
                    const int fi = sd->faces.FindIndex(g);
                    if (fi <= 0 || g.IsSame(pc.base)) continue;
                    Origin o;
                    o.kind = Origin::Kind::Profile;
                    o.role = ProfileRole::Side;
                    o.segment = *id;
                    r.history.faceOrigins[fi - 1].push_back(o);
                    tagged.insert(fi);
                }
            }
            for (TopExp_Explorer ex(pc.solid, TopAbs_FACE); ex.More(); ex.Next()) {
                const int fi = sd->faces.FindIndex(ex.Current());
                if (fi <= 0 || tagged.count(fi)) continue;
                Origin o;
                o.kind = Origin::Kind::Profile;
                o.role = ProfileRole::CapEnd;
                r.history.faceOrigins[fi - 1].push_back(o);
                tagged.insert(fi);
            }
        }
        for (auto& o : r.history.faceOrigins) {
            if (o.empty()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("developedSolid"));
            sortOrigins(o);
        }
        r.shape = wrap(sd);
        if (!checkValidity(r.shape).valid || !(volume(r.shape) > 0))
            return Error("KERNEL_RESULT_INVALID").with("name", std::string("developedSolid"));
        return r;
    }
    Result<std::vector<DevelopedSection>> sectionCurvesOnFace(const Shape& tool, const DevelopMap& m, const Profile& region,
                                                           const Cancel* cancel) const override {
        if (tool.null() || solidsOf(D(tool).shape).empty()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("tool"));
        if (auto e = mapError(m)) return *e;
        Profile p;
        auto info = validateProfile(region, &p);
        if (!info) return info.error();
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        auto bf = buildFace(p);
        if (!bf) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("sectionCurvesOnFace"));
        auto mf = occt::mapFace(bf->face, p.plane, m, 0.0);
        if (!mf) return mf.error();
        return occt::sectionOfMappedFace(D(tool).shape, *mf, m, cancel);
    }
    Result<RuledDevelopment> developRuled(const Shape& s, int f, double tol, const Cancel* cancel) const override {
        if (f < 0 || f >= D(s).faces.Extent()) return Error("KERNEL_INVALID_INDEX").with("name", std::string("face")).with("actual", static_cast<double>(f));
        if (!std::isfinite(tol) || tol < KERNEL_MIN_DIMENSION / 100 || tol > 1)
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("tol")).with("actual", tol);
        return occt::developRuledFace(TopoDS::Face(D(s).faces(f + 1)), f, tol, cancel);
    }
    Result<std::vector<SilhouetteCurve>> silhouette(const Shape& s, const Vec3& dirIn, const Cancel* cancel) const override {
        if (!dirIn.allFinite() || dirIn.norm() < KERNEL_MIN_DIMENSION) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("dir"));
        const Vec3 dir = dirIn.normalized();
        const OcctShape& d = D(s);
        std::vector<SilhouetteCurve> out;
        constexpr int N = KERNEL_SILHOUETTE_GRID;
        for (int f = 1; f <= d.faces.Extent(); ++f) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            const TopoDS_Face face = TopoDS::Face(d.faces(f));
            BRepAdaptor_Surface surf(face, true);
            if (surf.GetType() == GeomAbs_Plane) continue;
            double u0 = 0, u1 = 0, v0 = 0, v1 = 0;
            BRepTools::UVBounds(face, u0, u1, v0, v1);
            if (!(u1 > u0) || !(v1 > v0)) continue;
            const bool reversed = face.Orientation() == TopAbs_REVERSED;
            auto g = [&](double u, double v) {
                gp_Pnt q;
                gp_Vec du, dv;
                surf.D1(u, v, q, du, dv);
                gp_Vec n = du.Crossed(dv);
                const double m = n.Magnitude();
                if (m < 1e-300) return 0.0;
                const double c = (n.X() * dir.x() + n.Y() * dir.y() + n.Z() * dir.z()) / m;
                return reversed ? -c : c;
            };
            auto U = [&](double i) { return u0 + (u1 - u0) * i / N; };
            auto V = [&](double j) { return v0 + (v1 - v0) * j / N; };
            std::vector<double> G(size_t((N + 1) * (N + 1)));
            double lo = HUGE_VAL, hi = -HUGE_VAL;
            for (int i = 0; i <= N; ++i)
                for (int j = 0; j <= N; ++j) {
                    const double x = g(U(i), V(j));
                    G[size_t(i * (N + 1) + j)] = x;
                    lo = std::min(lo, x), hi = std::max(hi, x);
                }
            if (hi <= KERNEL_SILHOUETTE_TOL && lo >= -KERNEL_SILHOUETTE_TOL) continue;
            if (!(lo < -KERNEL_SILHOUETTE_TOL && hi > KERNEL_SILHOUETTE_TOL)) continue;
            auto at = [&](int i, int j) { return G[size_t(i * (N + 1) + j)]; };
            auto pos = [](double x) { return x > 0; };
            std::map<long, gp_Pnt2d> cross;
            auto crossing = [&](int i, int j, bool vert) -> long {
                const int i2 = vert ? i : i + 1, j2 = vert ? j + 1 : j;
                if (pos(at(i, j)) == pos(at(i2, j2))) return -1;
                const long key = 2L * (i * (N + 1) + j) + (vert ? 1 : 0);
                if (!cross.count(key)) {
                    double a = 0, b = 1;
                    const bool pa = pos(at(i, j));
                    for (int it = 0; it < 40; ++it) {
                        const double m = 0.5 * (a + b);
                        const double x = g(U(i + (vert ? 0 : m)), V(j + (vert ? m : 0)));
                        (pos(x) == pa ? a : b) = m;
                    }
                    const double t = 0.5 * (a + b);
                    cross[key] = gp_Pnt2d(U(i + (vert ? 0 : t)), V(j + (vert ? t : 0)));
                }
                return key;
            };
            std::multimap<long, long> links;
            for (int i = 0; i < N; ++i)
                for (int j = 0; j < N; ++j) {
                    const long e[4] = {crossing(i, j, false), crossing(i + 1, j, true), crossing(i, j + 1, false), crossing(i, j, true)};
                    std::vector<long> c;
                    for (long k : e)
                        if (k >= 0) c.push_back(k);
                    if (c.size() == 2) {
                        links.emplace(c[0], c[1]), links.emplace(c[1], c[0]);
                    } else if (c.size() == 4) {
                        const bool centre = pos(g(U(i + 0.5), V(j + 0.5)));
                        const bool joinFirst = centre == pos(at(i, j));
                        const int a0 = joinFirst ? 0 : 1, b0 = joinFirst ? 1 : 2, a1 = joinFirst ? 2 : 3, b1 = joinFirst ? 3 : 0;
                        links.emplace(e[a0], e[b0]), links.emplace(e[b0], e[a0]);
                        links.emplace(e[a1], e[b1]), links.emplace(e[b1], e[a1]);
                    }
                }
            BRepTopAdaptor_FClass2d cls(face, KERNEL_MIN_DIMENSION);
            auto inside = [&](const gp_Pnt2d& q) { return cls.Perform(q) != TopAbs_OUT; };
            std::set<long> used;
            auto emit = [&](std::vector<gp_Pnt2d>& uv, bool closed) {
                std::vector<SilhouetteCurve> parts;
                SilhouetteCurve cur;
                cur.face = f - 1;
                bool allIn = true;
                for (const auto& q : uv) {
                    if (inside(q)) {
                        const gp_Pnt p = surf.Value(q.X(), q.Y());
                        cur.points.emplace_back(p.X(), p.Y(), p.Z());
                    } else {
                        allIn = false;
                        if (cur.points.size() >= 2) parts.push_back(cur);
                        cur.points.clear();
                    }
                }
                if (cur.points.size() >= 2) parts.push_back(cur);
                if (allIn && closed && !parts.empty()) parts.front().closed = true;
                for (auto& p : parts) out.push_back(std::move(p));
            };
            for (const auto& [start, unused] : cross) {
                (void)unused;
                if (used.count(start)) continue;
                long first = start;
                {
                    long prev = -1, cur = start;
                    std::set<long> seen{cur};
                    for (;;) {
                        long next = -1;
                        for (auto [it, end] = links.equal_range(cur); it != end; ++it)
                            if (it->second != prev && !seen.count(it->second)) next = it->second;
                        if (next < 0) break;
                        prev = cur, cur = next, seen.insert(cur);
                    }
                    first = cur;
                }
                std::vector<gp_Pnt2d> uv;
                long prev = -1, cur = first;
                bool closed = false;
                for (;;) {
                    used.insert(cur);
                    uv.push_back(cross.at(cur));
                    long next = -1;
                    for (auto [it, end] = links.equal_range(cur); it != end; ++it)
                        if (it->second != prev && !used.count(it->second)) next = it->second;
                    if (next < 0) {
                        for (auto [it, end] = links.equal_range(cur); it != end; ++it)
                            if (it->second == first && it->second != prev && uv.size() > 2) closed = true;
                        break;
                    }
                    prev = cur, cur = next;
                }
                if (uv.size() >= 2) emit(uv, closed);
            }
        }
        return out;
    }

    Result<OpResult> scale(const Shape& s, const Point3& c, const Vec3& f, const Cancel* cancel) const override {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        if (s.null() || (D(s).solids.empty() && D(s).sheets.empty())) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("operand"));
        for (int i = 0; i < 3; ++i)
            if (!std::isfinite(f[i]) || f[i] < KERNEL_SCALE_MIN || f[i] > KERNEL_SCALE_MAX)
                return Error("KERNEL_INVALID_DIMENSION").with("name", std::string("factors")).with("actual", f[i]).with("expected", f[i] < KERNEL_SCALE_MIN ? KERNEL_SCALE_MIN : KERNEL_SCALE_MAX);
        if (!c.allFinite()) return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("center"));
        const OcctShape& in = D(s);
        TopoDS_Shape res;
        std::function<TopoDS_Shape(const TopoDS_Shape&)> modified;
        std::optional<BRepBuilderAPI_Transform> sim;
        std::optional<BRepBuilderAPI_GTransform> gen;
        if (f.x() == f.y() && f.y() == f.z()) {
            gp_Trsf t;
            t.SetScale(toPnt(c), f.x());
            sim.emplace(in.shape, t, true);
            if (!sim->IsDone()) return Error("KERNEL_INTERNAL").with("name", std::string("scale")).with("detail", std::string("scale not done"));
            res = sim->Shape();
            modified = [&](const TopoDS_Shape& x) { return sim->ModifiedShape(x); };
        } else {
            gp_GTrsf t;
            t.SetValue(1, 1, f.x()), t.SetValue(2, 2, f.y()), t.SetValue(3, 3, f.z());
            t.SetTranslationPart(gp_XYZ(c.x() * (1 - f.x()), c.y() * (1 - f.y()), c.z() * (1 - f.z())));
            gen.emplace(in.shape, t, true);
            if (!gen->IsDone()) return Error("KERNEL_INTERNAL").with("name", std::string("scale")).with("detail", std::string("gtransform not done"));
            res = gen->Shape();
            modified = [&](const TopoDS_Shape& x) {
                const TopTools_ListOfShape& l = gen->Modified(x);
                return l.IsEmpty() ? TopoDS_Shape() : l.First();
            };
        }
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        auto sd = makeBodyData(res);
        OpResult r;
        r.history.faceOrigins.assign(sd->faces.Extent(), {});
        for (int i = 1; i <= in.faces.Extent(); ++i) {
            const TopoDS_Shape m = modified(in.faces(i));
            const int fi = m.IsNull() ? 0 : sd->faces.FindIndex(m);
            if (fi <= 0) continue;
            Origin o;
            o.kind = Origin::Kind::FromFace;
            o.input = {0, i - 1};
            r.history.faceOrigins[fi - 1].push_back(o);
        }
        r.shape = wrap(sd);
        if (!checkValidity(r.shape).valid) return Error("KERNEL_RESULT_INVALID").with("name", std::string("scale"));
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        return r;
    }

    Result<OpResult> splitFace(const Shape& s, int f, const std::vector<Segment3>& cuts, const Cancel* cancel) const override {
        const OcctShape& d = D(s);
        if (f < 0 || f >= d.faces.Extent()) return Error("KERNEL_INVALID_INDEX").with("name", std::string("face")).with("actual", static_cast<double>(f));
        auto bad = [](const char* detail, double actual) {
            return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("cuts")).with("detail", std::string(detail)).with("actual", actual);
        };
        if (cuts.empty()) return bad("empty", 0);
        const TopoDS_Face face = TopoDS::Face(d.faces(f + 1));
        ShapeList tools;
        for (const Segment3& c : cuts) {
            TopoDS_Edge e;
            if (c.kind == Segment3::Kind::Line) {
                if ((c.p2 - c.p1).norm() < KERNEL_MIN_DIMENSION) return bad("length", (c.p2 - c.p1).norm());
                BRepBuilderAPI_MakeEdge me(toPnt(c.p1), toPnt(c.p2));
                if (!me.IsDone()) return bad("kind", 0);
                e = me.Edge();
            } else if (c.kind == Segment3::Kind::Spline) {
                BRepBuilderAPI_MakeEdge me(splineCurve3(c));
                if (!me.IsDone()) return bad("kind", 0);
                e = me.Edge();
            } else {
                return bad("kind", 0);
            }
            BRepAdaptor_Curve ac(e);
            double farthest = 0;
            for (int i = 0; i <= 8; ++i) {
                const gp_Pnt q = ac.Value(ac.FirstParameter() + (ac.LastParameter() - ac.FirstParameter()) * i / 8);
                BRepExtrema_DistShapeShape dist(BRepBuilderAPI_MakeVertex(q).Vertex(), face);
                farthest = std::max(farthest, dist.IsDone() && dist.NbSolution() > 0 ? dist.Value() : HUGE_VAL);
            }
            if (farthest > KERNEL_PROFILE_GAP_TOL) return bad("distance", farthest);
            tools.Append(e);
        }
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        BRepAlgoAPI_Splitter sp;
        ShapeList args;
        args.Append(d.shape);
        sp.SetArguments(args);
        sp.SetTools(tools);
        sp.SetRunParallel(occtParallel());
        sp.SetNonDestructive(true);
        if (!occt::buildCancellable(sp, cancel)) return Error("KERNEL_CANCELLED");
        if (!sp.IsDone() || sp.HasErrors()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("splitFace"));
        std::vector<TopoDS_Shape> solids = solidsOf(sp.Shape());
        if (solids.empty()) return Error("KERNEL_OPERATION_FAILED").with("name", std::string("splitFace"));
        OpResult r;
        r.shape = wrap(makeShapeData(solids));
        const OcctShape& rd = D(r.shape);
        r.history.faceOrigins.assign(size_t(rd.faces.Extent()), {});
        for (int j = 0; j < rd.faces.Extent(); ++j) {
            const TopoDS_Shape& out = rd.faces(j + 1);
            for (int k = 0; k < d.faces.Extent(); ++k) {
                const TopoDS_Shape& in = d.faces(k + 1);
                bool mod = false;
                for (const TopoDS_Shape& m : sp.Modified(in)) mod = mod || m.IsSame(out);
                if (in.IsSame(out) || mod) {
                    Origin o;
                    o.kind = Origin::Kind::FromFace;
                    o.input = {0, k};
                    o.modified = mod && k == f;
                    r.history.faceOrigins[size_t(j)].push_back(o);
                    break;
                }
            }
        }
        if (!checkValidity(r.shape).valid) return Error("KERNEL_RESULT_INVALID").with("name", std::string("splitFace"));
        return r;
    }
    Result<Developability> faceDevelopability(const Shape& s, int f) const override {
        if (f < 0 || f >= D(s).faces.Extent()) return Error("KERNEL_INVALID_INDEX").with("name", std::string("face")).with("actual", static_cast<double>(f));
        return occt::developabilityOf(TopoDS::Face(D(s).faces(f + 1)), f);
    }

    Result<Shape> solidFromMesh(const MeshSpec& mesh, const Cancel* cancel) const override {
        auto r = occt::buildSolidFromMesh(mesh, cancel);
        if (!r) return r.error();
        return validBuilt(wrap(makeShapeData(solidsOf(*r))));
    }
    Result<Shape> shellFromMesh(const MeshSpec& mesh, const Cancel* cancel) const override {
        auto r = occt::buildShellFromMesh(mesh, cancel);
        if (!r) return r.error();
        auto d = makeShapeData({*r});
        d->solids.clear();
        return wrap(std::move(d));
    }
    Result<Shape> validBuilt(Shape s) const {
        if (!checkValidity(s).valid) return Error("KERNEL_BUILD_FAILED").with("detail", std::string("invalid"));
        return s;
    }

    Result<StepModel> readStep(const std::string& path, const Cancel* cancel = nullptr) const override {
        if (!exchange_.readStep) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("step"));
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        return exchange_.readStep(*this, path, cancel);
    }
    Result<StepModel> readIges(const std::string& path) const override {
        if (!exchange_.readIges) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("iges"));
        return exchange_.readIges(*this, path);
    }

private:
    const kernel_occt::StepExchange exchange_;
};

}

std::optional<std::string> shellResultDefect(const Kernel& k, const Shape& body, const Shape& res, const std::vector<int>& removeFaces,
                                             double t, bool outward) {
    const OcctShape& d = D(body);
    const OcctShape& rd = D(res);
    if (rd.solids.size() != 1) return "notSingleSolid";
    if (!healing(k).checkValidity(res).valid) return "selfIntersection";
    for (int f : removeFaces) {
        if (f < 0 || f >= d.faces.Extent()) continue;
        int judged = 0, on = 0;
        for (const auto& p : OcctKernel::faceGridPoints(TopoDS::Face(d.faces(f + 1)))) {
            if (p.second <= 1.05 * t) continue;
            ++judged;
            BRepClass3d_SolidClassifier cls(rd.solids.front(), toPnt(p.first), 1e-7);
            if (cls.State() == TopAbs_ON) ++on;
        }
        if (judged > 0 && on == judged) return "faceNotOpened";
    }
    const double v0 = mass(k).volume(body), v1 = mass(k).volume(res);
    if (!(v1 > 0)) return "selfIntersection";
    const bool changed = outward ? std::abs(v1 - v0) > KERNEL_SHELL_VOLUME_RTOL * v0 : v1 < v0 * (1 - KERNEL_SHELL_VOLUME_RTOL);
    if (!changed) return "volumeUnchanged";
    return std::nullopt;
}

namespace {

}

std::unique_ptr<Kernel> createOcctKernel(const kernel_occt::StepExchange& exchange) {
    (void)occtThreads();
    return guardKernel(std::make_unique<OcctKernel>(exchange));
}

namespace {
std::atomic<int> g_occtThreads{0};
void applyOcctThreads(int n) {
    const occ::handle<OSD_ThreadPool>& pool = OSD_ThreadPool::DefaultPool();
    if (pool->NbThreads() != n) try {
            if (!pool->IsInUse()) pool->Init(n);
        } catch (const Standard_Failure&) {
        }
    pool->SetNbDefaultThreadsToLaunch(std::min(n, pool->NbThreads()));
    BOPAlgo_Options::SetParallelMode(n > 1 && pool->NbThreads() <= n);
}
}

int defaultOcctThreads() {
    const unsigned hw = std::thread::hardware_concurrency();
    return std::clamp(hw == 0 ? 1 : int(hw), 1, KERNEL_THREADS_MAX);
}

void setOcctThreads(int n) {
    n = std::clamp(n, 1, KERNEL_THREADS_MAX);
    g_occtThreads.store(n);
    applyOcctThreads(n);
}

bool occtParallel() {
    const int n = occtThreads();
    return n > 1 && OSD_ThreadPool::DefaultPool()->NbThreads() <= n;
}

int occtThreads() {
    int n = g_occtThreads.load();
    if (n == 0) {
        static std::once_flag once;
        std::call_once(once, [] {
            if (g_occtThreads.load() == 0) setOcctThreads(defaultOcctThreads());
        });
        n = g_occtThreads.load();
    }
    return n;
}

}
