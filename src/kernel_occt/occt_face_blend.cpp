// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel_occt/occt_face_blend.h"

#include "kernel_occt/occt_ops.h"
#include "kernel/tolerances.h"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepLib.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <GeomConvert_CompCurveToBSplineCurve.hxx>
#include <Geom_BSplineCurve.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <deque>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GProp_GProps.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <GeomLProp_CLProps.hxx>
#include <GeomAPI_IntSS.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <BOPAlgo_ArgumentAnalyzer.hxx>
#include <array>
#include <TColgp_HArray1OfPnt.hxx>
#include <BRepFill_TypeOfContact.hxx>
#include <GeomConvert.hxx>
#include <GeomLib.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_BoundedSurface.hxx>
#include <Geom_ElementarySurface.hxx>
#include <Geom_RectangularTrimmedSurface.hxx>
#include <BRepTools.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <Geom_Plane.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <Geom_ConicalSurface.hxx>
#include <Geom_SphericalSurface.hxx>
#include <Geom_ToroidalSurface.hxx>
#include <GeomAPI_ProjectPointOnCurve.hxx>
#include <GeomAPI_ProjectPointOnSurf.hxx>
#include <GeomAdaptor_Curve.hxx>
#include <Geom_OffsetSurface.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <Precision.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <gp_Circ.hxx>

#include <algorithm>
#include <cmath>
#include <optional>

namespace construe::kernel::occt {

namespace {

constexpr int BLEND_SAMPLES = 64;
constexpr int BLEND_SECTIONS = 25;
constexpr double BLEND_TUBE_GROW = 2e-5;
constexpr double BLEND_STITCH_TOL = 1e-6;
constexpr int BLEND_LOOP_AXIS_SAMPLES = 200;
constexpr double BLEND_LOOP_AXIS_COS = 0.95;
constexpr int BLEND_MIN_GOOD = 4;
constexpr double BLEND_SWEEP_TURN = 3.141592653589793;
constexpr double BLEND_SEW_TOL = 1e-5;
constexpr double BLEND_ON_FACE_TOL = 1e-4;
constexpr double BLEND_LOOP_SECTION_CURV = 0.5;
constexpr double BLEND_LOOP_SECTION_CURV_NARROW = 0.1;
constexpr double BLEND_TUBE_GROW_SEAM = 1e-3;

Error failed(const char* detail) {
    return Error("KERNEL_OPERATION_FAILED").with("name", std::string("faceBlendTool")).with("detail", std::string(detail));
}

std::pair<Handle(Geom_Surface), double> surfaceOf(const TopoDS_Face& f) {
    BRepAdaptor_Surface ad(f, true);
    Handle(Geom_Surface) s;
    switch (ad.GetType()) {
        case GeomAbs_Plane: s = new Geom_Plane(ad.Plane()); break;
        case GeomAbs_Cylinder: s = new Geom_CylindricalSurface(ad.Cylinder()); break;
        case GeomAbs_Cone: s = new Geom_ConicalSurface(ad.Cone()); break;
        case GeomAbs_Sphere: s = new Geom_SphericalSurface(ad.Sphere()); break;
        case GeomAbs_Torus: s = new Geom_ToroidalSurface(ad.Torus()); break;
        default: s = BRep_Tool::Surface(f); break;
    }
    double u0, u1, v0, v1;
    BRepTools::UVBounds(f, u0, u1, v0, v1);
    gp_Pnt p;
    gp_Vec du, dv;
    ad.D1((u0 + u1) / 2, (v0 + v1) / 2, p, du, dv);
    gp_Vec out = du.Crossed(dv);
    if (f.Orientation() == TopAbs_REVERSED) out.Reverse();
    double sign = 1;
    try {
        GeomAPI_ProjectPointOnSurf proj(p, s);
        if (proj.IsDone() && proj.NbPoints() > 0) {
            double u, v;
            proj.LowerDistanceParameters(u, v);
            gp_Pnt q;
            gp_Vec su, sv;
            s->D1(u, v, q, su, sv);
            if (su.Crossed(sv).Dot(out) < 0) sign = -1;
        }
    } catch (const Standard_Failure&) {
    }
    return {s, sign};
}

gp_Dir canonicalSign(const gp_Dir& d) {
    for (const double c : {d.X(), d.Y(), d.Z()})
        if (std::abs(c) > 1e-9) return c > 0 ? d : d.Reversed();
    return d;
}

bool axisOf(const Handle(Geom_Surface)& s, gp_Pnt& p, gp_Dir& d) {
    if (auto c = Handle(Geom_CylindricalSurface)::DownCast(s)) return p = c->Location(), d = c->Axis().Direction(), true;
    if (auto t = Handle(Geom_ToroidalSurface)::DownCast(s)) return p = t->Location(), d = t->Axis().Direction(), true;
    if (auto pl = Handle(Geom_Plane)::DownCast(s)) return p = pl->Location(), d = pl->Axis().Direction(), true;
    return false;
}

Handle(Geom_Surface) canonical(const Handle(Geom_Surface)& s, const Handle(Geom_Surface)& other, bool side2) {
    gp_Pnt p;
    gp_Dir d;
    const auto cyl = Handle(Geom_CylindricalSurface)::DownCast(s);
    const auto tor = Handle(Geom_ToroidalSurface)::DownCast(s);
    if ((cyl.IsNull() && tor.IsNull()) || !axisOf(s, p, d)) return s;
    d = canonicalSign(d);
    gp_Vec x;
    gp_Pnt q;
    gp_Dir e;
    if (axisOf(other, q, e)) {
        e = canonicalSign(e);
        x = gp_Vec(e) - gp_Vec(d) * gp_Vec(e).Dot(gp_Vec(d));
        if (x.Magnitude() < 1e-9) {
            const gp_Vec pq(p, q);
            x = pq - gp_Vec(d) * pq.Dot(gp_Vec(d));
        }
    }
    if (x.Magnitude() < 1e-9) {
        const gp_Vec w = std::abs(d.X()) < 0.6 ? gp_Vec(1, 0, 0) : gp_Vec(0, 1, 0);
        x = w - gp_Vec(d) * w.Dot(gp_Vec(d));
    }
    if (side2) x.Reverse();
    if (!cyl.IsNull()) {
        return new Geom_CylindricalSurface(gp_Ax3(p, d, gp_Dir(x)), cyl->Radius());
    }
    return new Geom_ToroidalSurface(gp_Ax3(p, d, gp_Dir(x)), tor->MajorRadius(), tor->MinorRadius());
}

double normalSign(const Handle(Geom_Surface)& from, const Handle(Geom_Surface)& to, const gp_Pnt& p) {
    try {
        GeomAPI_ProjectPointOnSurf pa(p, from), pb(p, to);
        if (!pa.IsDone() || pa.NbPoints() == 0 || !pb.IsDone() || pb.NbPoints() == 0) return 1;
        double u, v;
        gp_Pnt q;
        gp_Vec su, sv;
        pa.LowerDistanceParameters(u, v);
        from->D1(u, v, q, su, sv);
        const gp_Vec na = su.Crossed(sv);
        pb.LowerDistanceParameters(u, v);
        to->D1(u, v, q, su, sv);
        return na.Dot(su.Crossed(sv)) < 0 ? -1 : 1;
    } catch (const Standard_Failure&) {
        return 1;
    }
}

bool withinTolerance(const TopoDS_Shape& s) {
    for (TopExp_Explorer ex(s, TopAbs_VERTEX); ex.More(); ex.Next())
        if (BRep_Tool::Tolerance(TopoDS::Vertex(ex.Current())) > KERNEL_MAX_ENTITY_TOL) return false;
    for (TopExp_Explorer ex(s, TopAbs_EDGE); ex.More(); ex.Next())
        if (BRep_Tool::Tolerance(TopoDS::Edge(ex.Current())) > KERNEL_MAX_ENTITY_TOL) return false;
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next())
        if (BRep_Tool::Tolerance(TopoDS::Face(ex.Current())) > KERNEL_MAX_ENTITY_TOL) return false;
    return true;
}

bool selfIntersecting(const TopoDS_Shape& sh) {
    BOPAlgo_ArgumentAnalyzer an;
    an.SetShape1(sh);
    an.SelfInterMode() = true;
    an.Perform();
    for (const BOPAlgo_CheckResult& cr : an.GetCheckResult())
        if (cr.GetCheckStatus() == BOPAlgo_SelfIntersect) return true;
    return false;
}

std::optional<gp_Pnt> foot(const Handle(Geom_Surface)& s, const gp_Pnt& p) {
    try {
        GeomAPI_ProjectPointOnSurf proj(p, s);
        if (!proj.IsDone() || proj.NbPoints() == 0) return std::nullopt;
        return proj.NearestPoint();
    } catch (const Standard_Failure&) {
        return std::nullopt;
    }
}

bool onFaces(const std::vector<TopoDS_Face>& faces, const gp_Pnt& p) {
    const TopoDS_Vertex v = BRepBuilderAPI_MakeVertex(p);
    for (const auto& f : faces) {
        BRepExtrema_DistShapeShape d(v, f);
        if (d.IsDone() && d.NbSolution() > 0 && d.Value() <= BLEND_ON_FACE_TOL) return true;
    }
    return false;
}

struct Branch {
    Handle(Geom_Curve) curve;
    double first = 0, last = 0;
    int good = 0;
    double a = 0, b = 0;
    std::vector<bool> goodAt;
};

}

Result<FaceBlendSolid> faceBlendSolid(const TopoDS_Shape& body, const std::vector<TopoDS_Face>& faces1,
                                      const std::vector<TopoDS_Face>& faces2, double radius, const Cancel* cancel, bool extend,
                                      int corner, bool narrow, bool* narrowed) {
    try {
        Bnd_Box box;
        BRepBndLib::Add(body, box);
        const double diag = std::sqrt(box.SquareExtent());
        const double h = std::max(2 * radius, 0.05 * diag);
        auto [S1, o1] = surfaceOf(faces1.front());
        auto [S2, o2] = surfaceOf(faces2.front());
        {
            const Handle(Geom_Surface) c1 = canonical(S1, S2, false), c2 = canonical(S2, S1, true);
            auto pointOf = [](const TopoDS_Face& f) {
                double u0, u1, v0, v1;
                BRepTools::UVBounds(f, u0, u1, v0, v1);
                return BRepAdaptor_Surface(f, true).Value((u0 + u1) / 2, (v0 + v1) / 2);
            };
            if (c1 != S1) o1 *= normalSign(S1, c1, pointOf(faces1.front())), S1 = c1;
            if (c2 != S2) o2 *= normalSign(S2, c2, pointOf(faces2.front())), S2 = c2;
        }
        auto extended = [&](const Handle(Geom_Surface)& sf, const TopoDS_Face& face) -> Handle(Geom_Surface) {
            if (sf->IsKind(STANDARD_TYPE(Geom_ElementarySurface))) return sf;
            try {
                double u0, u1, v0, v1;
                BRepTools::UVBounds(face, u0, u1, v0, v1);
                Handle(Geom_RectangularTrimmedSurface) tr = new Geom_RectangularTrimmedSurface(sf, u0, u1, v0, v1);
                Handle(Geom_BoundedSurface) bs = GeomConvert::SurfaceToBSplineSurface(tr);
                for (const bool inU : {true, false})
                    for (const bool after : {true, false}) GeomLib::ExtendSurfByLength(bs, h, 2, inU, after);
                return bs;
            } catch (const Standard_Failure&) {
                return sf;
            }
        };
        if (extend) S1 = extended(S1, faces1.front()), S2 = extended(S2, faces2.front());
        double x0, y0, z0, x1, y1, z1;
        box.Get(x0, y0, z0, x1, y1, z1);
        const gp_Pnt mid((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2);
        std::optional<Branch> chosen;
        std::vector<Branch> chosenAll;
        bool chosenConvex = true;
        for (const bool convex : {true, false}) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            if ((corner > 0 && !convex) || (corner < 0 && convex)) continue;
            const double k = convex ? -1.0 : 1.0;
            auto offsetOf = [](const Handle(Geom_Surface)& sf, double d) -> Handle(Geom_Surface) {
                Handle(Geom_OffsetSurface) off = new Geom_OffsetSurface(sf, d);
                const Handle(Geom_Surface) eq = off->Surface();
                return eq.IsNull() ? Handle(Geom_Surface)(off) : eq;
            };
            const Handle(Geom_Surface) off1 = offsetOf(S1, k * o1 * radius);
            const Handle(Geom_Surface) off2 = offsetOf(S2, k * o2 * radius);
            auto evaluate = [&](const Handle(Geom_Curve)& c, double a, double b) {
                Branch br;
                br.curve = c;
                br.first = b, br.last = a;
                br.a = a, br.b = b;
                br.goodAt.assign(BLEND_SAMPLES + 1, false);
                for (int j = 0; j <= BLEND_SAMPLES; ++j) {
                    const double t = a + (b - a) * j / BLEND_SAMPLES;
                    const gp_Pnt C = c->Value(t);
                    BRepClass3d_SolidClassifier cls(body, C, 1e-7);
                    if ((cls.State() == TopAbs_IN) != convex) continue;
                    const auto t1 = foot(S1, C), t2 = foot(S2, C);
                    if (!t1 || !t2 || !onFaces(faces1, *t1) || !onFaces(faces2, *t2)) continue;
                    ++br.good;
                    br.goodAt[size_t(j)] = true;
                    br.first = std::min(br.first, t), br.last = std::max(br.last, t);
                }
                return br;
            };
            GeomAPI_IntSS inter(off1, off2, 1e-7);
            if (!inter.IsDone()) continue;
            std::vector<Branch> branches;
            for (int i = 1; i <= inter.NbLines(); ++i) {
                Handle(Geom_Curve) c = inter.Line(i);
                double a = c->FirstParameter(), b = c->LastParameter();
                if (Precision::IsInfinite(a) || Precision::IsInfinite(b)) {
                    GeomAPI_ProjectPointOnCurve pc(mid, c);
                    const double t = pc.NbPoints() > 0 ? pc.LowerDistanceParameter() : 0.0;
                    const double reach = 2 * diag + mid.Distance(c->Value(t));
                    auto edge = [&](double dir) {
                        double lo = 0, hi = 1;
                        while (hi < 1e6 && c->Value(t + dir * hi).Distance(mid) < reach) lo = hi, hi *= 2;
                        for (int it = 0; it < 60; ++it) {
                            const double m = (lo + hi) / 2;
                            (c->Value(t + dir * m).Distance(mid) < reach ? lo : hi) = m;
                        }
                        return t + dir * lo;
                    };
                    a = Precision::IsInfinite(a) ? edge(-1) : std::max(a, edge(-1));
                    b = Precision::IsInfinite(b) ? edge(1) : std::min(b, edge(1));
                }
                branches.push_back(evaluate(c, a, b));
            }
            {
                const double tol = BLEND_STITCH_TOL * std::max(diag, 1.0);
                std::vector<Branch> chains;
                std::vector<bool> used(branches.size(), false);
                auto ends = [](const Branch& b) { return std::pair{b.curve->Value(b.a), b.curve->Value(b.b)}; };
                for (size_t i = 0; i < branches.size(); ++i) {
                    if (used[i]) continue;
                    used[i] = true;
                    std::deque<std::pair<size_t, bool>> chain{{i, false}};
                    auto [head, tail] = ends(branches[i]);
                    for (bool grown = true; grown && head.Distance(tail) > tol;) {
                        grown = false;
                        for (size_t j = 0; j < branches.size() && !grown; ++j) {
                            if (used[j]) continue;
                            const auto [p, q] = ends(branches[j]);
                            grown = true;
                            if (tail.Distance(p) < tol) chain.push_back({j, false}), tail = q;
                            else if (tail.Distance(q) < tol) chain.push_back({j, true}), tail = p;
                            else if (head.Distance(q) < tol) chain.push_front({j, false}), head = p;
                            else if (head.Distance(p) < tol) chain.push_front({j, true}), head = q;
                            else grown = false;
                            if (grown) used[j] = true;
                        }
                    }
                    if (chain.size() == 1) {
                        chains.push_back(branches[i]);
                        continue;
                    }
                    Handle(Geom_BSplineCurve) joined;
                    try {
                        GeomConvert_CompCurveToBSplineCurve cc;
                        bool ok = true;
                        for (const auto& [j, rev] : chain) {
                            Handle(Geom_BSplineCurve) piece = GeomConvert::CurveToBSplineCurve(
                                new Geom_TrimmedCurve(branches[j].curve, branches[j].a, branches[j].b));
                            if (rev) piece->Reverse();
                            ok = ok && cc.Add(piece, 10 * tol, true);
                        }
                        if (ok) joined = cc.BSplineCurve();
                        if (!joined.IsNull() && head.Distance(tail) <= tol && !joined->IsClosed())
                            joined->SetPole(joined->NbPoles(), joined->Pole(1));
                    } catch (const Standard_Failure&) {
                        joined.Nullify();
                    }
                    if (joined.IsNull()) {
                        for (const auto& [j, rev] : chain) chains.push_back(branches[j]);
                        continue;
                    }
                    chains.push_back(evaluate(joined, joined->FirstParameter(), joined->LastParameter()));
                }
                branches = std::move(chains);
            }
            std::optional<Branch> best;
            for (const auto& br : branches)
                if (br.good > 0 && (!best || br.good > best->good)) best = br;
            if (best && (!chosen || best->good > chosen->good)) chosen = best, chosenConvex = convex, chosenAll = branches;
        }
        double grow = BLEND_TUBE_GROW;
        struct Outer {
            const Geom_Curve* curve = nullptr;
            double curv = 0;
            TopoDS_Shape shape;
            std::vector<std::pair<TopoDS_Shape, std::string>> sides;
            bool binormal = true;
            int selfInt = -1;
        };
        std::vector<Outer> outerCache;
        for (const bool convex : {chosenConvex}) {
            if (!chosen) break;
            auto toolOf = [&](const Branch& chain) -> Result<FaceBlendSolid> {
            const std::optional<Branch> best = chain;
            Handle(Geom_Curve) curve = best->curve;
            const bool closed = curve->IsClosed() || curve->IsPeriodic();
            const double ca = curve->FirstParameter(), cb = curve->LastParameter();
            double a = best->first, b = best->last;
            bool wholeLoop = false;
            bool extended = false;
            if (closed) {
                const int N = BLEND_SAMPLES;
                int allGood = 0;
                for (int j = 0; j < N; ++j) allGood += best->goodAt[size_t(j)] ? 1 : 0;
                if (allGood == N) {
                    wholeLoop = true;
                } else {
                    int bestStart = 0, bestLen = 0;
                    for (int j = 0; j < N; ++j) {
                        if (!best->goodAt[size_t(j)] || best->goodAt[size_t((j + N - 1) % N)]) continue;
                        int len = 0;
                        while (len < N && best->goodAt[size_t((j + len) % N)]) ++len;
                        if (len > bestLen) bestLen = len, bestStart = j;
                    }
                    const double step = (best->b - best->a) / N;
                    a = best->a + bestStart * step;
                    b = a + (bestLen - 1) * step;
                    if (b > cb && !curve->IsPeriodic()) {
                        Handle(Geom_BSplineCurve) joined;
                        try {
                            GeomAdaptor_Curve gc(curve);
                            GCPnts_AbscissaPoint back(gc, -h, a), fwd(gc, h, b - (cb - ca));
                            const double ja = back.IsDone() ? std::max(ca + (cb - ca) / BLEND_SAMPLES, back.Parameter()) : a;
                            const double jb = fwd.IsDone() ? std::min(cb - (cb - ca) / BLEND_SAMPLES, fwd.Parameter()) : b - (cb - ca);
                            GeomConvert_CompCurveToBSplineCurve cc(GeomConvert::CurveToBSplineCurve(new Geom_TrimmedCurve(curve, std::min(ja, a), cb)));
                            if (cc.Add(GeomConvert::CurveToBSplineCurve(new Geom_TrimmedCurve(curve, ca, std::max(jb, b - (cb - ca)))),
                                       BLEND_STITCH_TOL * std::max(diag, 1.0) * 10, true))
                                joined = cc.BSplineCurve();
                        } catch (const Standard_Failure&) {
                            joined.Nullify();
                        }
                        if (!joined.IsNull()) {
                            curve = joined;
                            a = joined->FirstParameter(), b = joined->LastParameter();
                            extended = true;
                        } else if (cb - a >= b - cb) {
                            b = cb;
                        } else {
                            a = ca, b = b - (cb - ca);
                        }
                    }
                }
            }
            if (!wholeLoop && !extended) {
                GeomAdaptor_Curve gc(curve);
                auto along = [&gc](double dist, double from) {
                    try {
                        GCPnts_AbscissaPoint p(gc, dist, from);
                        return p.IsDone() ? p.Parameter() : from;
                    } catch (const Standard_Failure&) {
                    }
                    try {
                        const double sign = dist < 0 ? -1 : 1, want = std::abs(dist);
                        const double end = sign < 0 ? gc.FirstParameter() : gc.LastParameter();
                        auto length = [&](double t) { return GCPnts_AbscissaPoint::Length(gc, std::min(from, t), std::max(from, t)); };
                        gp_Pnt p0;
                        gp_Vec d1;
                        gc.D1(from, p0, d1);
                        double step = want / std::max(d1.Magnitude(), 1e-9), lo = from, hi = from;
                        for (int i = 0; i < 60; ++i, step *= 2) {
                            hi = sign < 0 ? std::max(end, lo - step) : std::min(end, lo + step);
                            if (length(hi) >= want) break;
                            if (hi == end) return end;
                            lo = hi;
                        }
                        if (length(hi) < want) return from;
                        for (int i = 0; i < 60; ++i) {
                            const double mid = (lo + hi) / 2;
                            (length(mid) < want ? lo : hi) = mid;
                        }
                        return (lo + hi) / 2;
                    } catch (const Standard_Failure&) {
                        return from;
                    }
                };
                const double span = closed && curve->IsPeriodic() ? (cb - ca) * (1 - 1.0 / BLEND_SAMPLES) : 0;
                double na = along(-h, a), nb = along(h, b);
                if (!curve->IsPeriodic()) na = std::max({ca, best->a, na}), nb = std::min({cb, best->b, nb});
                if (span > 0 && nb - na > span) {
                    const double cut = (nb - na - span) / 2;
                    na += cut, nb -= cut;
                }
                a = na, b = nb;
            }
            if (!(b > a)) return failed("no ball path");
            auto pentagon = [&](const gp_Pnt& C, double hh) -> Result<TopoDS_Wire> {
                const auto t1 = foot(S1, C), t2 = foot(S2, C);
                if (!t1 || !t2) return failed("projection");
                const gp_Vec u1(C, *t1), u2(C, *t2);
                if (u1.Magnitude() < 1e-9 || u2.Magnitude() < 1e-9) return failed("degenerate section");
                const double r2 = radius * radius, g = u1.Dot(u2);
                gp_Vec q = u1 + u2;
                if (q.Magnitude() < 1e-9) return failed("opposite faces");
                const gp_Vec qn = q.Normalized();
                const gp_Pnt Q = r2 + g < 1e-6 * r2 ? C.Translated(qn * hh) : C.Translated(q * (r2 / (r2 + g)));
                BRepBuilderAPI_MakePolygon poly;
                poly.Add(C.Translated(u1 * 0.5));
                poly.Add(t1->Translated(u1.Normalized() * hh));
                poly.Add(Q.Translated(qn * hh));
                poly.Add(t2->Translated(u2.Normalized() * hh));
                poly.Add(C.Translated(u2 * 0.5));
                poly.Close();
                if (!poly.IsDone()) return failed("section");
                return poly.Wire();
            };
            auto ballOf = [&](const TopoDS_Shape& sections, const TopoDS_Shape& tubeSolid) {
                std::vector<TopoDS_Shape> out;
                NCollection_List<TopoDS_Shape> args, tools;
                args.Append(sections);
                tools.Append(tubeSolid);
                auto common = makeBoolean(BoolKind::Intersect, args, tools, 0.0);
                if (!buildCancellable(*common, cancel) || !common->IsDone() || common->HasErrors()) return out;
                for (TopExp_Explorer ex(common->Shape(), TopAbs_SOLID); ex.More(); ex.Next())
                    if (BRepCheck_Analyzer(ex.Current()).IsValid()) out.push_back(ex.Current());
                return out;
            };
            auto piece = [&](double a, double b) -> Result<FaceBlendSolid> {
            {
                auto projects = [&](double t) {
                    const gp_Pnt C = curve->Value(t);
                    return foot(S1, C).has_value() && foot(S2, C).has_value();
                };
                if (!projects(a) || !projects(b)) {
                    int first = -1, last = -1;
                    for (int j = 0; j < BLEND_SECTIONS; ++j) {
                        if (projects(a + (b - a) * j / (BLEND_SECTIONS - 1))) {
                            if (first < 0) first = j;
                            last = j;
                        }
                    }
                    if (first < 0 || last - first < 2) return failed("projection");
                    auto refine = [&](double good, double bad) {
                        for (int k = 0; k < 30; ++k) {
                            const double mid = (good + bad) / 2;
                            (projects(mid) ? good : bad) = mid;
                        }
                        return good;
                    };
                    const double ta = a + (b - a) * first / (BLEND_SECTIONS - 1);
                    const double tb = a + (b - a) * last / (BLEND_SECTIONS - 1);
                    const double step = (b - a) / (BLEND_SECTIONS - 1);
                    const double na = first > 0 ? refine(ta, ta - step) : ta;
                    const double nb = last < BLEND_SECTIONS - 1 ? refine(tb, tb + step) : tb;
                    a = na, b = nb;
                }
            }
            Handle(Geom_TrimmedCurve) spine = new Geom_TrimmedCurve(curve, a, b);
            const TopoDS_Edge spineEdge = BRepBuilderAPI_MakeEdge(spine);
            const TopoDS_Wire spineWire = BRepBuilderAPI_MakeWire(spineEdge);
            double turn = 0;
            {
                gp_Vec prev;
                for (int j = 0; j <= BLEND_SAMPLES; ++j) {
                    gp_Pnt P;
                    gp_Vec d;
                    spine->D1(a + (b - a) * j / BLEND_SAMPLES, P, d);
                    if (j > 0 && d.Magnitude() > 1e-12 && prev.Magnitude() > 1e-12) turn += prev.Angle(d);
                    prev = d;
                }
            }
            const bool swept = turn > BLEND_SWEEP_TURN;
            BRepOffsetAPI_ThruSections lofted(true, false, 1e-6);
            lofted.CheckCompatibility(false);
            BRepOffsetAPI_MakePipeShell sweep(spineWire);
            sweep.SetMode(false);
            TopoDS_Wire firstWire;
            for (int j = 0; j < BLEND_SECTIONS; ++j) {
                const double t = a + (b - a) * j / (BLEND_SECTIONS - 1);
                const gp_Pnt C = spine->Value(t);
                auto poly = pentagon(C, h);
                if (!poly) return poly.error();
                if (j == 0) firstWire = *poly;
                if (swept) sweep.Add(*poly, BRepBuilderAPI_MakeVertex(C).Vertex(), false, false);
                else lofted.AddWire(*poly);
            }
            BRepBuilderAPI_MakeShape& loft = swept ? static_cast<BRepBuilderAPI_MakeShape&>(sweep) : lofted;
            if (!buildCancellable(loft, cancel)) return Error("KERNEL_CANCELLED");
            if (!loft.IsDone() || (swept && !sweep.MakeSolid())) return failed("sections");
            gp_Pnt p0;
            gp_Vec d0;
            spine->D1(a, p0, d0);
            const TopoDS_Edge circ = BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(p0, gp_Dir(d0)), radius * (1 + grow)));
            BRepOffsetAPI_MakePipeShell pipe(spineWire);
            pipe.SetMode(false);
            pipe.Add(BRepBuilderAPI_MakeWire(circ).Wire());
            if (!buildCancellable(pipe, cancel)) return Error("KERNEL_CANCELLED");
            if (!pipe.IsDone() || !pipe.MakeSolid()) return failed("tube");
            const TopoDS_Shape tube = pipe.Shape();
            TopoDS_Shape loftShape = loft.Shape();
            {
                GProp_GProps gp;
                BRepGProp::VolumeProperties(loftShape, gp);
                if (gp.Mass() < 0) loftShape.Reverse();
            }
            TopoDS_Shape tubeShape = tube;
            {
                GProp_GProps gp;
                BRepGProp::VolumeProperties(tubeShape, gp);
                if (gp.Mass() < 0) tubeShape.Reverse();
            }
            NCollection_List<TopoDS_Shape> args, tools;
            args.Append(loftShape);
            tools.Append(tubeShape);
            std::unique_ptr<BRepAlgoAPI_BooleanOperation> cut;
            TopoDS_Shape solid;
            for (const double fuzzy : {0.0, double(KERNEL_BOOLEAN_FUZZY)}) {
                cut = makeBoolean(BoolKind::Subtract, args, tools, fuzzy);
                if (!buildCancellable(*cut, cancel)) return Error("KERNEL_CANCELLED");
                if (!cut->IsDone() || cut->HasErrors()) return failed("cut");
                double vmax = 0;
                for (TopExp_Explorer ex(cut->Shape(), TopAbs_SOLID); ex.More(); ex.Next()) {
                    GProp_GProps gp;
                    BRepGProp::VolumeProperties(ex.Current(), gp);
                    if (gp.Mass() > vmax) vmax = gp.Mass(), solid = ex.Current();
                }
                if (!solid.IsNull()) break;
            }
            if (solid.IsNull()) return failed("empty tool");
            std::vector<std::pair<TopoDS_Shape, std::string>> sources;
            for (TopExp_Explorer ex(tubeShape, TopAbs_FACE); ex.More(); ex.Next()) sources.push_back({ex.Current(), "round1"});
            int side = 0;
            for (TopExp_Explorer ex(firstWire, TopAbs_EDGE); ex.More(); ex.Next()) {
                ++side;
                if (swept)
                    for (const TopoDS_Shape& gf : sweep.Generated(ex.Current())) sources.push_back({gf, "side" + std::to_string(side)});
                else if (const TopoDS_Shape gf = lofted.GeneratedFace(ex.Current()); !gf.IsNull())
                    sources.push_back({gf, "side" + std::to_string(side)});
            }
            for (TopExp_Explorer ex(loftShape, TopAbs_FACE); ex.More(); ex.Next()) {
                bool known = false;
                for (const auto& sl : sources) known = known || sl.first.IsSame(ex.Current());
                if (known) continue;
                GProp_GProps gp;
                BRepGProp::SurfaceProperties(ex.Current(), gp);
                const gp_Pnt c = gp.CentreOfMass();
                sources.push_back({ex.Current(), c.Distance(spine->Value(a)) <= c.Distance(spine->Value(b)) ? "capStart" : "capEnd"});
            }
            FaceBlendSolid out;
            out.solids = {solid};
            {
                int first = -1, last = -1;
                for (int j = 0; j < BLEND_SECTIONS; ++j) {
                    const gp_Pnt C = spine->Value(a + (b - a) * j / (BLEND_SECTIONS - 1));
                    const auto t1 = foot(S1, C), t2 = foot(S2, C);
                    const bool on = t1 && t2 && onFaces(faces1, *t1) && onFaces(faces2, *t2);
                    if (on && first < 0) first = j;
                    if (on && first >= 0 && (last < 0 || last == j - 1)) last = j;
                }
                if (first >= 0 && last > first) {
                    const double ga = a + (b - a) * first / (BLEND_SECTIONS - 1), gb = a + (b - a) * last / (BLEND_SECTIONS - 1);
                    try {
                        BRepOffsetAPI_ThruSections good(true, false, 1e-6);
                        good.CheckCompatibility(false);
                        bool ok = true;
                        for (int j = 0; j < BLEND_SECTIONS && ok; ++j) {
                            auto w = pentagon(spine->Value(ga + (gb - ga) * j / (BLEND_SECTIONS - 1)), h);
                            ok = bool(w);
                            if (ok) good.AddWire(*w);
                        }
                        if (ok && buildCancellable(good, cancel) && good.IsDone()) {
                            TopoDS_Shape g = good.Shape();
                            GProp_GProps gp;
                            BRepGProp::VolumeProperties(g, gp);
                            if (gp.Mass() < 0) g.Reverse();
                            out.sectors = ballOf(g, tubeShape);
                        }
                    } catch (const Standard_Failure&) {
                    }
                }
            }
            out.cut = convex;
            for (TopExp_Explorer ex(solid, TopAbs_FACE); ex.More(); ex.Next()) {
                const TopoDS_Face f = TopoDS::Face(ex.Current());
                std::string label;
                for (const auto& [src, l] : sources) {
                    if (!label.empty()) break;
                    if (src.IsSame(f)) label = l;
                    for (const TopoDS_Shape& m : cut->Modified(src))
                        if (m.IsSame(f)) label = l;
                }
                if (label.empty()) return failed("history");
                out.labels.push_back({f, label});
            }
            return out;
            };
            const auto closedLine = [] {
                return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("faceBlendTool")).with("detail", std::string("closed centre line"));
            };
            auto loopWith = [&](const Handle(Geom_Curve)& lc, double sectionCurv, bool& selfInt, bool& usedBinormal) -> Result<FaceBlendSolid> {
                const double la = lc->FirstParameter(), lb = lc->LastParameter(), lm = (la + lb) / 2;
                gp_Vec area(0, 0, 0);
                for (int j = 0; j < BLEND_LOOP_AXIS_SAMPLES; ++j) {
                    const gp_XYZ p = lc->Value(la + (lb - la) * j / BLEND_LOOP_AXIS_SAMPLES).XYZ();
                    const gp_XYZ q = lc->Value(la + (lb - la) * (j + 1) / BLEND_LOOP_AXIS_SAMPLES).XYZ();
                    area += gp_Vec(p.Crossed(q));
                }
                if (area.Magnitude() < 1e-12) return closedLine();
                const gp_Dir axis(area);
                double hLoop = h;
                for (int j = 0; j < BLEND_LOOP_AXIS_SAMPLES; ++j) {
                    GeomLProp_CLProps props(lc, la + (lb - la) * j / BLEND_LOOP_AXIS_SAMPLES, 2, 1e-9);
                    if (props.IsTangentDefined() && props.Curvature() > 1e-9) hLoop = std::min(hLoop, sectionCurv / props.Curvature());
                }
                const TopoDS_Vertex v0 = BRepBuilderAPI_MakeVertex(lc->Value(la)), vm = BRepBuilderAPI_MakeVertex(lc->Value(lm));
                BRepBuilderAPI_MakeWire mw;
                mw.Add(BRepBuilderAPI_MakeEdge(lc, v0, vm, la, lm).Edge());
                mw.Add(BRepBuilderAPI_MakeEdge(lc, vm, v0, lm, lb).Edge());
                if (!mw.IsDone() || !mw.Wire().Closed()) return closedLine();
                const TopoDS_Wire spineWire = mw.Wire();
                TopoDS_Shape outerShape;
                std::vector<std::pair<TopoDS_Shape, std::string>> sides;
                bool binormal = true;
                Outer* cached = nullptr;
                for (Outer& o : outerCache)
                    if (o.curve == lc.get() && o.curv == sectionCurv) cached = &o;
                if (cached) {
                    outerShape = cached->shape, sides = cached->sides, binormal = cached->binormal;
                } else {
                    BRepOffsetAPI_MakePipeShell outer(spineWire);
                    const int n = BLEND_SECTIONS - 1;
                    binormal = true;
                    for (int j = 0; j < n && binormal; ++j) {
                        gp_Pnt C;
                        gp_Vec d;
                        lc->D1(la + (lb - la) * j / n, C, d);
                        if (d.Magnitude() < 1e-12) return closedLine();
                        binormal = std::abs(gp_Dir(d).Dot(axis)) <= BLEND_LOOP_AXIS_COS;
                    }
                    if (binormal) {
                        outer.SetMode(axis);
                    } else {
                        const int half = BLEND_LOOP_AXIS_SAMPLES / 2;
                        std::array<Handle(Geom_BSplineCurve), 2> halves;
                        for (int h2 = 0; h2 < 2; ++h2) {
                            Handle(TColgp_HArray1OfPnt) pts = new TColgp_HArray1OfPnt(1, half + 1);
                            for (int j = 0; j <= half; ++j) {
                                const double t = h2 == 0 ? la + (lm - la) * j / half : lm + (lb - lm) * j / half;
                                const auto t1 = foot(S1, lc->Value(t));
                                if (!t1) return closedLine();
                                pts->SetValue(j + 1, *t1);
                            }
                            GeomAPI_Interpolate interp(pts, false, 1e-9);
                            interp.Perform();
                            if (!interp.IsDone()) return closedLine();
                            halves[size_t(h2)] = interp.Curve();
                        }
                        const TopoDS_Vertex a0 = BRepBuilderAPI_MakeVertex(halves[0]->StartPoint()), am = BRepBuilderAPI_MakeVertex(halves[0]->EndPoint());
                        BRepBuilderAPI_MakeWire aux;
                        aux.Add(BRepBuilderAPI_MakeEdge(halves[0], a0, am).Edge());
                        aux.Add(BRepBuilderAPI_MakeEdge(halves[1], am, a0).Edge());
                        if (!aux.IsDone() || !aux.Wire().Closed()) return closedLine();
                        outer.SetMode(aux.Wire(), true, BRepFill_NoContact);
                    }
                    TopoDS_Wire firstWire;
                    for (int j = 0; j < n; ++j) {
                        const double t = la + (lb - la) * j / n;
                        const gp_Pnt C = lc->Value(t);
                        auto w = pentagon(C, hLoop);
                        if (!w) return w.error();
                        if (j == 0) firstWire = *w;
                        outer.Add(*w, BRepBuilderAPI_MakeVertex(C).Vertex(), false, false);
                    }
                    if (!buildCancellable(outer, cancel)) return Error("KERNEL_CANCELLED");
                    if (!outer.IsDone() || !outer.MakeSolid()) return closedLine();
                    outerShape = outer.Shape();
                    for (TopExp_Explorer ex(outerShape, TopAbs_SOLID); ex.More(); ex.Next()) {
                        TopoDS_Solid so = TopoDS::Solid(ex.Current());
                        BRepLib::OrientClosedSolid(so);
                        outerShape = so;
                        break;
                    }
                    int side = 0;
                    for (TopExp_Explorer ex(firstWire, TopAbs_EDGE); ex.More(); ex.Next()) {
                        ++side;
                        for (const TopoDS_Shape& gf : outer.Generated(ex.Current())) sides.push_back({gf, "side" + std::to_string(side)});
                    }
                    outerCache.push_back({lc.get(), sectionCurv, outerShape, sides, binormal, -1});
                    cached = &outerCache.back();
                }
                gp_Pnt p0;
                gp_Vec d0;
                lc->D1(la, p0, d0);
                const TopoDS_Edge circ = BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(p0, gp_Dir(d0)), radius * (1 + grow)));
                BRepOffsetAPI_MakePipe pipe(spineWire, BRepBuilderAPI_MakeWire(circ).Wire());
                if (!buildCancellable(pipe, cancel)) return Error("KERNEL_CANCELLED");
                if (!pipe.IsDone()) return closedLine();
                BRepBuilderAPI_Sewing sew(BLEND_SEW_TOL);
                sew.Add(pipe.Shape());
                sew.Perform();
                TopoDS_Shell shell;
                int shells = 0;
                for (TopExp_Explorer ex(sew.SewedShape(), TopAbs_SHELL); ex.More(); ex.Next()) shell = TopoDS::Shell(ex.Current()), ++shells;
                if (shells != 1 || !BRep_Tool::IsClosed(shell)) return closedLine();
                TopoDS_Solid tube = BRepBuilderAPI_MakeSolid(shell).Solid();
                BRepLib::OrientClosedSolid(tube);
                NCollection_List<TopoDS_Shape> args, tools;
                args.Append(outerShape);
                tools.Append(tube);
                auto cut = makeBoolean(BoolKind::Subtract, args, tools, 0.0);
                if (!buildCancellable(*cut, cancel)) return Error("KERNEL_CANCELLED");
                if (!cut->IsDone() || cut->HasErrors()) return closedLine();
                TopoDS_Shape solid;
                double vmax = 0;
                for (TopExp_Explorer ex(cut->Shape(), TopAbs_SOLID); ex.More(); ex.Next()) {
                    GProp_GProps gp;
                    BRepGProp::VolumeProperties(ex.Current(), gp);
                    if (gp.Mass() > vmax) vmax = gp.Mass(), solid = ex.Current();
                }
                if (solid.IsNull() || !BRepCheck_Analyzer(solid).IsValid()) return closedLine();
                usedBinormal = binormal;
                if (cached->selfInt < 0) cached->selfInt = selfIntersecting(solid) ? 1 : 0;
                selfInt = cached->selfInt == 1;
                std::vector<std::pair<TopoDS_Shape, std::string>> sources;
                for (TopExp_Explorer ex(tube, TopAbs_FACE); ex.More(); ex.Next()) sources.push_back({ex.Current(), "round1"});
                sources.insert(sources.end(), sides.begin(), sides.end());
                FaceBlendSolid out;
                out.solids = {solid};
                out.sectors = ballOf(outerShape, tube);
                out.cut = convex;
                for (TopExp_Explorer ex(solid, TopAbs_FACE); ex.More(); ex.Next()) {
                    const TopoDS_Face f = TopoDS::Face(ex.Current());
                    std::string label;
                    for (const auto& [src, l] : sources) {
                        if (!label.empty()) break;
                        if (src.IsSame(f)) label = l;
                        for (const TopoDS_Shape& m : cut->Modified(src))
                            if (m.IsSame(f)) label = l;
                    }
                    if (label.empty()) return closedLine();
                    out.labels.push_back({f, label});
                }
                return out;
            };
            auto loop = [&](const Handle(Geom_Curve)& lc) -> Result<FaceBlendSolid> {
                bool selfInt = false, binormal = false;
                auto r = loopWith(lc, BLEND_LOOP_SECTION_CURV, selfInt, binormal);
                if (!r || !selfInt) return r;
                if (narrow) {
                    bool selfInt2 = false, binormal2 = false;
                    auto r2 = loopWith(lc, BLEND_LOOP_SECTION_CURV_NARROW, selfInt2, binormal2);
                    if (r2 && !selfInt2) {
                        if (narrowed) *narrowed = true;
                        return r2;
                    }
                    if (!r2 && r2.error().code == "KERNEL_CANCELLED") return r2;
                }
                if (binormal) return r;
                return closedLine();
            };
            return wholeLoop ? loop(curve) : piece(a, b);
            };
            auto chainTool = [&](const Branch& chain) -> Result<FaceBlendSolid> {
                for (const double g : {BLEND_TUBE_GROW, BLEND_TUBE_GROW_SEAM}) {
                    grow = g;
                    auto r = toolOf(chain);
                    if (!r || convex) return r;
                    FaceBlendSolid trimmed;
                    trimmed.cut = false;
                    trimmed.sectors = r->sectors;
                    bool untrimmed = false;
                    for (const TopoDS_Shape& tool : r->solids) {
                        NCollection_List<TopoDS_Shape> args, tools;
                        args.Append(tool);
                        tools.Append(body);
                        auto out = makeBoolean(BoolKind::Subtract, args, tools, 0.0);
                        if (!buildCancellable(*out, cancel)) return Error("KERNEL_CANCELLED");
                        const bool held = out->IsDone() && !out->HasErrors() && withinTolerance(out->Shape());
                        if (!held && withinTolerance(tool)) {
                            untrimmed = true;
                            trimmed.solids.push_back(tool);
                            for (TopExp_Explorer fx(tool, TopAbs_FACE); fx.More(); fx.Next())
                                for (const auto& [src, l] : r->labels)
                                    if (src.IsSame(fx.Current())) {
                                        trimmed.labels.push_back({TopoDS::Face(fx.Current()), l});
                                        break;
                                    }
                            continue;
                        }
                        if (!out->IsDone() || out->HasErrors()) return failed("trim");
                        for (TopExp_Explorer ex(out->Shape(), TopAbs_SOLID); ex.More(); ex.Next()) {
                            trimmed.solids.push_back(ex.Current());
                            for (TopExp_Explorer fx(ex.Current(), TopAbs_FACE); fx.More(); fx.Next()) {
                                const TopoDS_Face f = TopoDS::Face(fx.Current());
                                std::string label;
                                for (const auto& [src, l] : r->labels) {
                                    if (!label.empty()) break;
                                    if (src.IsSame(f)) label = l;
                                    for (const TopoDS_Shape& m : out->Modified(src))
                                        if (m.IsSame(f)) label = l;
                                }
                                if (label.empty()) label = "side1";
                                trimmed.labels.push_back({f, label});
                            }
                        }
                    }
                    if (trimmed.solids.empty()) return failed("trim");
                    if (!untrimmed || g == BLEND_TUBE_GROW_SEAM) return trimmed;
                }
                return failed("trim");
            };
            auto result = chainTool(*chosen);
            if (!result) return result;
            for (const auto& other : chosenAll) {
                if (other.curve == chosen->curve || other.good < BLEND_MIN_GOOD) continue;
                auto more = chainTool(other);
                if (!more) return more;
                result->solids.insert(result->solids.end(), more->solids.begin(), more->solids.end());
                result->labels.insert(result->labels.end(), more->labels.begin(), more->labels.end());
                result->sectors.insert(result->sectors.end(), more->sectors.begin(), more->sectors.end());
            }
            return result;
        }
        return failed("no ball path");
    } catch (const Standard_Failure&) {
        return failed("occt");
    }
}

}
