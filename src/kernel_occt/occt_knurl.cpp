// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel_occt/occt_knurl.h"

#include "kernel_occt/occt_ops.h"
#include "base_geom/constants.h"

#include <Bnd_Box.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepTools.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <ElCLib.hxx>
#include <ElSLib.hxx>
#include <Geom2d_BSplineCurve.hxx>
#include <Geom2dAPI_Interpolate.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_Circle.hxx>
#include <Geom_Line.hxx>
#include <Geom_Plane.hxx>
#include <Geom_Surface.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <gp_Circ.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Pln.hxx>
#include <NCollection_Array1.hxx>
#include <NCollection_Array2.hxx>
#include <NCollection_DataMap.hxx>
#include <NCollection_HArray1.hxx>
#include <NCollection_List.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Datum3D.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <TopTools_ShapeMapHasher.hxx>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <unordered_map>

namespace construe::kernel::occt {

namespace {

using construe::PI;
constexpr double KNURL_TOL = 1e-6;
constexpr double KNURL_SEW_TOL = 1e-5;
constexpr double KNURL_MIN_EDGE = 1e-6;
constexpr double KNURL_GAP = 0.05;

enum class Lab { Bottom, TopR, ZS, ZW, Other, Rect };

struct Half {
    double A = 0, B = 0, C = 0;
    Lab lab = Lab::Rect;
    int system = 0, copy = 0, side = 0;
};

struct P2 {
    double x = 0, y = 0;
};

struct Poly {
    std::vector<P2> v;
    std::vector<Half> e;
    double area() const {
        double s = 0;
        for (size_t i = 0; i < v.size(); ++i) {
            const P2& a = v[i];
            const P2& b = v[(i + 1) % v.size()];
            s += a.x * b.y - b.x * a.y;
        }
        return s / 2;
    }
};

Poly rect(double x0, double x1, double y0, double y1) {
    Poly p;
    p.v = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    Half zs, zw, r;
    zs.lab = Lab::ZS;
    zw.lab = Lab::ZW;
    zs.B = 1, zs.C = -y0;
    zw.B = -1, zw.C = y1;
    p.e = {zs, r, zw, r};
    return p;
}

Poly clip(const Poly& p, const Half& h) {
    Poly out;
    const size_t n = p.v.size();
    if (n == 0) return out;
    auto f = [&](const P2& q) { return h.A * q.x + h.B * q.y + h.C; };
    for (size_t k = 0; k < n; ++k) {
        const P2& P = p.v[k];
        const P2& Q = p.v[(k + 1) % n];
        const double fp = f(P), fq = f(Q);
        auto cut = [&] {
            const double t = fp / (fp - fq);
            return P2{P.x + t * (Q.x - P.x), P.y + t * (Q.y - P.y)};
        };
        if (fp >= 0) {
            out.v.push_back(P), out.e.push_back(p.e[k]);
            if (fq < 0) out.v.push_back(cut()), out.e.push_back(h);
        } else if (fq >= 0) {
            out.v.push_back(cut()), out.e.push_back(p.e[k]);
        }
    }
    Poly c;
    for (size_t k = 0; k < out.v.size(); ++k) {
        const P2& a = out.v[k];
        const P2& b = out.v[(k + 1) % out.v.size()];
        if (std::hypot(a.x - b.x, a.y - b.y) <= 1e-13) continue;
        c.v.push_back(a), c.e.push_back(out.e[k]);
    }
    if (c.v.size() < 3) return {};
    return c;
}

Poly clipAll(Poly p, const std::vector<Half>& hs) {
    for (const auto& h : hs) {
        p = clip(p, h);
        if (p.v.empty()) break;
    }
    return p;
}

Handle(Geom2d_Curve) line2d(const gp_Pnt2d& a, double fa, const gp_Pnt2d& b, double fb) {
    if (fa > fb) return line2d(b, fb, a, fa);
    NCollection_Array1<gp_Pnt2d> poles(1, 2);
    poles(1) = a, poles(2) = b;
    NCollection_Array1<double> knots(1, 2);
    knots(1) = fa, knots(2) = fb;
    NCollection_Array1<int> mults(1, 2);
    mults(1) = 2, mults(2) = 2;
    return new Geom2d_BSplineCurve(poles, knots, mults, 1);
}

Handle(Geom_Curve) line3d(const gp_Pnt& a, double fa, const gp_Pnt& b, double fb) {
    if (fa > fb) return line3d(b, fb, a, fa);
    NCollection_Array1<gp_Pnt> poles(1, 2);
    poles(1) = a, poles(2) = b;
    NCollection_Array1<double> knots(1, 2);
    knots(1) = fa, knots(2) = fb;
    NCollection_Array1<int> mults(1, 2);
    mults(1) = 2, mults(2) = 2;
    return new Geom_BSplineCurve(poles, knots, mults, 1);
}

gp_Pnt rotZ(const gp_Pnt& p, double a) {
    const double c = std::cos(a), s = std::sin(a);
    return gp_Pnt(c * p.X() - s * p.Y(), s * p.X() + c * p.Y(), p.Z());
}

TopLoc_Location rotation(double a) {
    gp_Trsf t;
    t.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), a);
    return TopLoc_Location(t);
}

struct EdgeSpec {
    Handle(Geom_Curve) c3;
    Handle(Geom2d_Curve) c2;
    double pf = 0, pt = 0;
};

class Builder {
public:
    Builder(const KnurlParams& p, double r, double zs) : p_(p), zs_(zs) {
        R = r, rv = p.vertex, half = p.half, n = p.count;
        step = 2 * PI / n;
        k = p.twist / (p.z1 - p.z0);
        straight = p.twist == 0;
        sig[0] = 1, sig[1] = -1;
        dR = half - std::asin(rv * std::sin(half) / R);
        sR = sideAt(dR);
        Ls = sR * 1.02;
        ys = zs - p.z0;
        yW = p.z1 - p.z0;
    }

    const KnurlParams& p_;
    double zs_;
    double R = 0, rv = 0, half = 0, step = 0, k = 0, dR = 0, sR = 0, Ls = 0, ys = 0, yW = 0;
    int n = 0;
    int sig[2] = {1, -1};
    bool straight = false;
    Handle(Geom_Surface) master[2][2];

    double sideAt(double a) const { return rv * std::sin(a) / std::sin(half - a); }
    double radiusAt(double a) const { return rv * std::sin(half) / std::sin(half - a); }
    double tOf(double a) const {
        const double s = sideAt(std::clamp(a, 0.0, dR + 1e-9));
        return straight ? s : s / Ls;
    }
    double tR() const { return straight ? sR : sR / Ls; }
    gp_Pnt2d groovePar(double z, double t) const { return straight ? gp_Pnt2d(t, z) : gp_Pnt2d(z, t); }

    bool buildMasters() {
        for (int s = 0; s < p_.systems; ++s)
            for (int si = 0; si < 2; ++si) {
                const double e = si == 0 ? 1 : -1;
                const gp_Dir d(std::cos(half), e * std::sin(half), 0);
                if (straight) {
                    master[s][si] = new Geom_Plane(gp_Ax3(gp_Pnt(rv, 0, 0), d.Crossed(gp_Dir(0, 0, 1)), d));
                    continue;
                }
                const int m = std::max(8, int(std::ceil(p_.twist / 0.02)) + 1);
                Handle(NCollection_HArray1<gp_Pnt>) A = new NCollection_HArray1<gp_Pnt>(1, m), B = new NCollection_HArray1<gp_Pnt>(1, m);
                Handle(NCollection_HArray1<double>) prm = new NCollection_HArray1<double>(1, m);
                for (int i = 1; i <= m; ++i) {
                    const double z = p_.z0 + (p_.z1 - p_.z0) * (i - 1) / (m - 1);
                    const double turn = sig[s] * k * (z - p_.z0);
                    A->SetValue(i, rotZ(gp_Pnt(rv, 0, z), turn));
                    B->SetValue(i, rotZ(gp_Pnt(rv + Ls * std::cos(half), e * Ls * std::sin(half), z), turn));
                    prm->SetValue(i, z);
                }
                GeomAPI_Interpolate ia(A, prm, false, 1e-9), ib(B, prm, false, 1e-9);
                ia.Perform(), ib.Perform();
                if (!ia.IsDone() || !ib.IsDone()) return false;
                const Handle(Geom_BSplineCurve) ca = ia.Curve(), cb = ib.Curve();
                if (ca->NbPoles() != cb->NbPoles() || ca->Degree() != cb->Degree() || ca->NbKnots() != cb->NbKnots()) return false;
                NCollection_Array2<gp_Pnt> poles(1, ca->NbPoles(), 1, 2);
                for (int i = 1; i <= ca->NbPoles(); ++i) poles(i, 1) = ca->Pole(i), poles(i, 2) = cb->Pole(i);
                NCollection_Array1<double> vk(1, 2);
                NCollection_Array1<int> vm(1, 2);
                vk(1) = 0, vk(2) = 1, vm(1) = 2, vm(2) = 2;
                master[s][si] = new Geom_BSplineSurface(poles, ca->Knots(), vk, ca->Multiplicities(), vm, ca->Degree(), 1);
            }
        return true;
    }

    double aOf(const P2& q, int s) const { return q.x - sig[s] * k * q.y; }

    gp_Pnt sidePoint(double x, double y, int s, double e) const {
        const double a = std::clamp(e * aOf(P2{x, y}, s), 0.0, dR + 1e-9);
        const double r = radiusAt(a);
        return gp_Pnt(r * std::cos(x), r * std::sin(x), y + p_.z0);
    }
};

}

std::optional<KnurlResult> knurlCut(const TopoDS_Shape& solid, const KnurlParams& p, const Cancel* cancel, std::string* why) {
    auto no = [&](const char* w) -> std::optional<KnurlResult> {
        if (why) *why = w;
        return std::nullopt;
    };
    if (p.count < 3 || !(p.vertex > 0) || !(p.sideEnd > p.vertex) || !(p.half > 0) || !(p.half < PI / 2) || !(p.z1 > p.z0) ||
        !(p.twist >= 0) || (p.systems != 1 && p.systems != 2) || (p.systems == 2 && p.twist == 0) || !(p.outer >= p.sideEnd))
        return no("parameters");
    gp_Trsf toLocal;
    toLocal.SetTransformation(p.frame);
    const TopLoc_Location toLoc(toLocal), toGlob = toLoc.Inverted();
    const TopoDS_Shape body = solid.Moved(toLoc);
    int solids = 0;
    for (TopExp_Explorer ex(body, TopAbs_SOLID); ex.More(); ex.Next()) ++solids;
    if (solids != 1) return no("solids");

    double R = 0;
    TopoDS_Face C, E;
    std::vector<TopoDS_Face> others;
    for (TopExp_Explorer ex(body, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face f = TopoDS::Face(ex.Current());
        const BRepAdaptor_Surface s(f, false);
        if (s.GetType() == GeomAbs_Cylinder) {
            const gp_Cylinder cy = s.Cylinder();
            const gp_Ax1 ax = cy.Axis();
            if (std::abs(std::abs(ax.Direction().Z()) - 1) < 1e-12 && std::hypot(ax.Location().X(), ax.Location().Y()) < 1e-9 &&
                cy.Radius() > p.vertex + 1e-9 && cy.Radius() < p.sideEnd - 1e-9) {
                if (!C.IsNull()) return no("two cylinder faces");
                C = f;
                R = cy.Radius();
                continue;
            }
        }
        others.push_back(f);
    }
    if (C.IsNull()) return no("no cylinder face");
    double cz0 = 1e300, cz1 = -1e300;
    {
        Bnd_Box bb;
        BRepBndLib::Add(C, bb, false);
        double x0, y0, x1, y1;
        bb.Get(x0, y0, cz0, x1, y1, cz1);
    }
    TopoDS_Edge bottom;
    for (TopExp_Explorer ex(C, TopAbs_EDGE); ex.More(); ex.Next()) {
        const TopoDS_Edge e = TopoDS::Edge(ex.Current());
        if (BRep_Tool::IsClosed(e, C)) continue;
        Bnd_Box bb;
        BRepBndLib::Add(e, bb, false);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        if (z1 - cz0 < 1e-5) {
            if (!bottom.IsNull() && !bottom.IsSame(e)) return no("bottom of the cylinder");
            bottom = e;
        } else if (z0 < p.z1 + KNURL_GAP) {
            return no("cylinder edge in the zone");
        }
    }
    if (bottom.IsNull()) return no("bottom circle");
    const double zs = BRep_Tool::Pnt(TopExp::FirstVertex(bottom)).Z();
    if (!(zs > p.z0 + 1e-6) || !(zs < p.z1 - 1e-6) || !(cz1 > p.z1 + KNURL_GAP)) return no("extent");
    for (auto it = others.begin(); it != others.end(); ++it) {
        for (TopExp_Explorer ex(*it, TopAbs_EDGE); ex.More(); ex.Next())
            if (ex.Current().IsSame(bottom)) {
                E = *it;
                break;
            }
        if (!E.IsNull()) {
            others.erase(it);
            break;
        }
    }
    if (E.IsNull()) return no("end face");
    {
        const BRepAdaptor_Surface s(E, false);
        if (s.GetType() != GeomAbs_Plane || std::abs(std::abs(s.Plane().Axis().Direction().Z()) - 1) > 1e-12) return no("end face not a plane");
    }
    const double rin = p.vertex - KNURL_GAP;
    TopoDS_Shape zone;
    for (const auto& f : others) {
        if (cancelled(cancel)) return no("cancelled");
        Bnd_Box bb;
        BRepBndLib::Add(f, bb, false);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        if (z1 < p.z0 - KNURL_GAP || z0 > p.z1 + KNURL_GAP) continue;
        const double far = std::max({std::hypot(x0, y0), std::hypot(x0, y1), std::hypot(x1, y0), std::hypot(x1, y1)});
        if (far < rin) continue;
        if (zone.IsNull())
            zone = BRepAlgoAPI_Cut(BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, p.z0 - KNURL_GAP), gp_Dir(0, 0, 1)), p.outer + KNURL_GAP,
                                                            p.z1 - p.z0 + 2 * KNURL_GAP).Shape(),
                                   BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, p.z0 - 2 * KNURL_GAP), gp_Dir(0, 0, 1)), rin,
                                                            p.z1 - p.z0 + 4 * KNURL_GAP).Shape()).Shape();
        BRepExtrema_DistShapeShape d(f, zone);
        if (!d.IsDone() || d.Value() < 1e-9) return no("a face of the body near the zone");
    }
    {
        const TopoDS_Wire ow = BRepTools::OuterWire(E);
        int ne = 0;
        bool hasBottom = false;
        for (TopExp_Explorer ex(ow, TopAbs_EDGE); ex.More(); ex.Next()) ++ne, hasBottom = hasBottom || ex.Current().IsSame(bottom);
        if (ne != 1 || !hasBottom) return no("end face boundary");
        for (TopExp_Explorer ex(E, TopAbs_WIRE); ex.More(); ex.Next()) {
            if (ex.Current().IsSame(ow)) continue;
            Bnd_Box bb;
            BRepBndLib::Add(ex.Current(), bb, false);
            double x0, y0, z0, x1, y1, z1;
            bb.Get(x0, y0, z0, x1, y1, z1);
            if (std::max({std::hypot(x0, y0), std::hypot(x0, y1), std::hypot(x1, y0), std::hypot(x1, y1)}) > rin) return no("hole near the zone");
        }
    }

    Builder g(p, R, zs);
    if (!(2 * g.dR < g.step - 1e-9)) return no("grooves overlap");
    if (!g.buildMasters()) return no("surfaces");
    const int S = p.systems, n = p.count;
    const double D = g.step, k = g.k, dR = g.dR, ys = g.ys, yW = g.yW, z0 = p.z0;

    struct Piece {
        int s = 0, si = 0;
        Poly poly;
    };
    std::vector<Piece> grooves;
    for (int s = 0; s < S; ++s)
        for (int si = 0; si < 2; ++si) {
            const double e = si == 0 ? 1 : -1, sk = g.sig[s] * k;
            Poly base = rect(std::min(sk * ys, sk * yW) - dR - 1, std::max(sk * ys, sk * yW) + dR + 1, ys, yW);
            base = clipAll(base, {Half{e, -e * sk, 0, Lab::Bottom, s, 0, int(e)}, Half{-e, e * sk, dR, Lab::TopR, s, 0, int(e)}});
            if (base.v.empty()) return no("groove outside");
            if (S == 1) {
                grooves.push_back({s, si, base});
                continue;
            }
            const int o = 1 - s;
            const double so = g.sig[o] * k, m1 = -dR + std::min((sk - so) * ys, (sk - so) * yW), m2 = dR + std::max((sk - so) * ys, (sk - so) * yW);
            for (int i = int(std::floor((m1 - D - dR) / D)) - 1; i <= int(std::ceil((m2 + dR) / D)) + 1; ++i) {
                Poly q = clipAll(base, {Half{1 - e, -so + e * sk, -i * D, Lab::Other, o, i, +1},
                                        Half{-1 - e, so + e * sk, (i + 1) * D, Lab::Other, o, i + 1, -1}});
                if (q.v.empty() || q.area() < 1e-14) continue;
                grooves.push_back({s, si, q});
            }
        }
    std::vector<Poly> tops, tongues;
    {
        Poly base = rect(dR + std::min(k * ys, k * yW) - 1, D - dR + std::max(k * ys, k * yW) + 1, ys, yW);
        base = clipAll(base, {Half{1, -k, -dR, Lab::TopR, 0, 0, +1}, Half{-1, k, D - dR, Lab::TopR, 0, 1, -1}});
        if (base.v.empty()) return no("top");
        auto put = [&](const Poly& q) {
            bool w = false;
            for (const auto& h : q.e) w = w || h.lab == Lab::ZW;
            (w ? tongues : tops).push_back(q);
        };
        if (S == 1) {
            put(base);
        } else {
            for (int i = int(std::floor((dR + 2 * k * ys - D) / D)) - 2; i <= int(std::ceil((D + 2 * k * yW) / D)) + 2; ++i) {
                Poly q = clipAll(base, {Half{1, k, -i * D - dR, Lab::TopR, 1, i, +1}, Half{-1, -k, (i + 1) * D - dR, Lab::TopR, 1, i + 1, -1}});
                if (q.v.empty() || q.area() < 1e-14) continue;
                put(q);
            }
        }
    }
    auto degenerate = [&](const Poly& q) {
        for (size_t i = 0; i < q.v.size(); ++i) {
            if (q.e[i].lab == Lab::Rect) return true;
            const P2& a = q.v[i];
            const P2& b = q.v[(i + 1) % q.v.size()];
            if (std::hypot((a.x - b.x) * R, a.y - b.y) < KNURL_MIN_EDGE) return true;
        }
        return false;
    };
    for (const auto& q : grooves)
        if (degenerate(q.poly)) return no("degenerate groove piece");
    for (const auto& q : tops)
        if (degenerate(q)) return no("degenerate top");
    for (const auto& q : tongues)
        if (degenerate(q)) return no("degenerate tongue");
    if (cancelled(cancel)) return no("cancelled");

    BRep_Builder bb;
    struct VCell {
        long long x, y, z;
        bool operator==(const VCell& o) const { return x == o.x && y == o.y && z == o.z; }
    };
    struct VHash {
        size_t operator()(const VCell& c) const {
            return std::hash<long long>()(c.x * 73856093LL ^ c.y * 19349663LL ^ c.z * 83492791LL);
        }
    };
    constexpr double CELL = 1e-7;
    std::unordered_map<VCell, std::vector<int>, VHash> vgrid;
    std::vector<TopoDS_Vertex> verts;
    std::vector<gp_Pnt> vpts;
    auto vertexAt = [&](const gp_Pnt& q) -> int {
        const VCell c{(long long)std::floor(q.X() / CELL), (long long)std::floor(q.Y() / CELL), (long long)std::floor(q.Z() / CELL)};
        for (long long dx = -1; dx <= 1; ++dx)
            for (long long dy = -1; dy <= 1; ++dy)
                for (long long dz = -1; dz <= 1; ++dz) {
                    const auto it = vgrid.find(VCell{c.x + dx, c.y + dy, c.z + dz});
                    if (it == vgrid.end()) continue;
                    for (int id : it->second)
                        if (vpts[size_t(id)].Distance(q) < 1e-8) return id;
                }
        TopoDS_Vertex v;
        bb.MakeVertex(v, q, KNURL_TOL);
        verts.push_back(v), vpts.push_back(q);
        vgrid[c].push_back(int(verts.size()) - 1);
        return int(verts.size()) - 1;
    };
    struct EEntry {
        TopoDS_Edge e;
        int vf = 0, vt = 0;
        gp_Pnt mid;
    };
    std::vector<EEntry> edgeList;
    std::unordered_map<unsigned long long, std::vector<int>> egrid;
    auto ekey = [](int a, int b) { return (unsigned long long)(std::min(a, b)) << 32 | (unsigned long long)(std::max(a, b)); };
    auto findEdge = [&](int a, int b, const gp_Pnt& mid) -> int {
        const auto it = egrid.find(ekey(a, b));
        if (it == egrid.end()) return -1;
        for (int i : it->second)
            if (edgeList[size_t(i)].mid.Distance(mid) < 1e-6) return i;
        return -1;
    };
    auto addEdge = [&](const TopoDS_Edge& e, int vf, int vt, const gp_Pnt& mid) {
        edgeList.push_back({e, vf, vt, mid});
        egrid[ekey(vf, vt)].push_back(int(edgeList.size()) - 1);
        return int(edgeList.size()) - 1;
    };
    auto oriented = [&](int i, int from) {
        const EEntry& en = edgeList[size_t(i)];
        return from == en.vf ? en.e : TopoDS::Edge(en.e.Reversed());
    };
    auto edgeOf = [&](const EdgeSpec& sp, const TopLoc_Location& cl, const Handle(Geom_Surface)& surf, const TopLoc_Location& sl, int a,
                      int b) {
        gp_Pnt mid = sp.c3->Value((sp.pf + sp.pt) / 2);
        if (!cl.IsIdentity()) mid.Transform(cl.Transformation());
        int i = findEdge(a, b, mid);
        if (i >= 0) {
            if (!surf.IsNull()) bb.UpdateEdge(edgeList[size_t(i)].e, sp.c2, surf, sl, KNURL_TOL);
            return oriented(i, a);
        }
        TopoDS_Edge ed;
        bb.MakeEdge(ed, sp.c3, cl, KNURL_TOL);
        if (!surf.IsNull()) bb.UpdateEdge(ed, sp.c2, surf, sl, KNURL_TOL);
        const bool fwd = sp.pf <= sp.pt;
        bb.Range(ed, std::min(sp.pf, sp.pt), std::max(sp.pf, sp.pt));
        const int vf = fwd ? a : b, vt = fwd ? b : a;
        bb.Add(ed, verts[size_t(vf)].Oriented(TopAbs_FORWARD));
        bb.Add(ed, verts[size_t(vt)].Oriented(TopAbs_REVERSED));
        bb.SameRange(ed, true);
        bb.SameParameter(ed, true);
        return oriented(addEdge(ed, vf, vt, mid), a);
    };
    auto makeFace = [&](const Handle(Geom_Surface)& surf, const TopLoc_Location& sl, const std::vector<TopoDS_Edge>& edges,
                        const std::vector<gp_Pnt2d>& uv, const gp_Pnt2d& at, const gp_Vec& out) {
        double area = 0;
        for (size_t i = 0; i < uv.size(); ++i) {
            const gp_Pnt2d& a = uv[i];
            const gp_Pnt2d& b = uv[(i + 1) % uv.size()];
            area += a.X() * b.Y() - b.X() * a.Y();
        }
        TopoDS_Wire w;
        bb.MakeWire(w);
        for (const auto& e : edges) bb.Add(w, e);
        if (area < 0) w.Reverse();
        TopoDS_Face f;
        bb.MakeFace(f, surf, sl, KNURL_TOL);
        bb.Add(f, w);
        gp_Pnt q;
        gp_Vec du, dv;
        surf->D1(at.X(), at.Y(), q, du, dv);
        gp_Vec nrm = du.Crossed(dv);
        if (!sl.IsIdentity()) nrm.Transform(sl.Transformation());
        if (nrm.Dot(out) < 0) f.Reverse();
        return f;
    };
    std::vector<std::pair<TopoDS_Face, std::vector<KnurlOrigin>>> all;

    TopLoc_Location locC;
    const Handle(Geom_Surface) sC = BRep_Tool::Surface(C, locC);
    const gp_Cylinder cyl = BRepAdaptor_Surface(C, false).Cylinder();
    double U0 = 0, V0 = 0, U1 = 0, V1 = 0;
    ElSLib::Parameters(cyl, gp_Pnt(R, 0, 0), U0, V0);
    ElSLib::Parameters(cyl, gp_Pnt(R * std::cos(0.1), R * std::sin(0.1), 1), U1, V1);
    const double usgn = std::remainder(U1 - U0, 2 * PI) > 0 ? 1 : -1, vsgn = V1 > V0 ? 1 : -1;
    auto Uof = [&](double x) { return usgn * x + U0; };
    auto Vof = [&](double z) { return vsgn * z + V0; };
    auto circleAt = [&](double z) -> Handle(Geom_Curve) { return new Geom_Circle(gp_Ax2(gp_Pnt(0, 0, z), gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)), R); };
    auto onR = [&](double x, double y) { return gp_Pnt(R * std::cos(x), R * std::sin(x), y + z0); };
    std::map<std::pair<int, int>, Handle(Geom_Curve)> helices;
    auto helix = [&](int s, int e) -> Handle(Geom_Curve) {
        auto& h = helices[{s, e}];
        if (h.IsNull())
            h = g.straight ? Handle(Geom_Curve)(new Geom_Line(gp_Pnt(g.rv + g.sR * std::cos(g.half), e * g.sR * std::sin(g.half), 0), gp_Dir(0, 0, 1)))
                           : g.master[s][e > 0 ? 0 : 1]->VIso(g.tR());
        return h;
    };
    auto cylEdge = [&](const P2& P, const P2& Q, const Half& h, double off, const TopLoc_Location& sl, int a, int b,
                       std::optional<TopoDS_Edge>& out) -> bool {
        EdgeSpec sp;
        TopLoc_Location cl;
        const double zP = P.y + z0, zQ = Q.y + z0;
        if (h.lab == Lab::TopR) {
            sp.c3 = helix(h.system, h.side);
            cl = rotation(h.copy * D);
            sp.c2 = line2d(gp_Pnt2d(Uof(P.x) + off, Vof(zP)), zP, gp_Pnt2d(Uof(Q.x) + off, Vof(zQ)), zQ);
            sp.pf = zP, sp.pt = zQ;
        } else if (h.lab == Lab::ZS || h.lab == Lab::ZW) {
            sp.c3 = circleAt(zP);
            sp.c2 = line2d(gp_Pnt2d(Uof(P.x) + off, Vof(zP)), P.x, gp_Pnt2d(Uof(Q.x) + off, Vof(zQ)), Q.x);
            sp.pf = P.x, sp.pt = Q.x;
        } else {
            return false;
        }
        out = edgeOf(sp, cl, sC, sl, a, b);
        return true;
    };
    const double xs = std::remainder(-U0 / usgn, 2 * PI);
    P2 hit{xs, yW};
    int hitV = -1;
    auto hitOn = [&](const P2& a, const P2& b) -> double {
        if (hitV < 0) return -1;
        if (std::abs(b.y - a.y) > 1e-12) {
            const double t = (hit.y - a.y) / (b.y - a.y);
            if (!(t > 1e-9 && t < 1 - 1e-9)) return -1;
            const double x = a.x + t * (b.x - a.x);
            return std::abs(std::remainder(x - hit.x, 2 * PI)) < 1e-9 ? t : -1;
        }
        if (std::abs(a.y - hit.y) > 1e-12) return -1;
        const double lo = std::min(a.x, b.x), hi = std::max(a.x, b.x);
        const double xh = hit.x + 2 * PI * std::floor((lo - hit.x) / (2 * PI) + 1);
        if (!(xh > lo + 1e-9 && xh < hi - 1e-9)) return -1;
        return (xh - a.x) / (b.x - a.x);
    };
    {
        struct Tong {
            Poly q;
            double xa = 0, xb = 0;
        };
        std::vector<Tong> ts;
        for (int c = -2 * n; c <= 2 * n; ++c)
            for (const auto& q : tongues) {
                Tong t;
                t.q = q;
                for (auto& w : t.q.v) w.x += c * D;
                for (auto& h : t.q.e) h.copy += c;
                for (size_t i = 0; i < t.q.v.size(); ++i)
                    if (t.q.e[i].lab == Lab::ZW) t.xb = t.q.v[i].x, t.xa = t.q.v[(i + 1) % t.q.v.size()].x;
                if (!(t.xa < t.xb)) return no("tongue");
                if (t.xb > xs - 1e-9 && t.xa < xs + 2 * PI + 1e-9) ts.push_back(t);
            }
        std::sort(ts.begin(), ts.end(), [](const Tong& a, const Tong& b) { return a.xa < b.xa; });
        std::vector<double> splits;
        for (int s = 0; s < S; ++s)
            for (int c = -2 * n; c <= 2 * n; ++c)
                for (double e : {1.0, -1.0}) splits.push_back(c * D + g.sig[s] * k * yW + e * dR);
        std::sort(splits.begin(), splits.end());
        struct Seg {
            P2 a, b;
            Half h;
        };
        std::vector<Seg> loop;
        auto arcs = [&](double xa, double xb) {
            double x = xa;
            Half h;
            h.lab = Lab::ZW;
            if (xb - xa < 1e-9) return;
            for (auto it = std::upper_bound(splits.begin(), splits.end(), xa + 1e-9); it != splits.end() && *it < xb - 1e-9; ++it) {
                loop.push_back({P2{x, yW}, P2{*it, yW}, h});
                x = *it;
            }
            loop.push_back({P2{x, yW}, P2{xb, yW}, h});
        };
        auto path = [&](const Tong& t) {
            std::vector<Seg> out;
            const size_t m = t.q.v.size();
            size_t i0 = 0;
            for (size_t i = 0; i < m; ++i)
                if (t.q.e[i].lab == Lab::ZW) i0 = (i + 1) % m;
            for (size_t j = 0; j + 1 < m; ++j) {
                const size_t i = (i0 + j) % m;
                out.push_back({t.q.v[i], t.q.v[(i + 1) % m], t.q.e[i]});
            }
            return out;
        };
        const Tong* holder = nullptr;
        for (const auto& t : ts)
            if (t.xa < xs - 1e-9 && xs < t.xb - 1e-9) holder = &t;
        hit = P2{xs, yW};
        size_t hitSeg = 0;
        bool atVertex = false;
        std::vector<Seg> hp;
        if (holder) {
            hp = path(*holder);
            bool found = false;
            for (size_t i = 0; i < hp.size() && !found; ++i) {
                const P2& a = hp[i].a;
                const P2& b = hp[i].b;
                if (std::abs(a.x - xs) < 1e-9 && std::abs(b.x - xs) < 1e-9) return no("seam along a tongue edge");
                if (std::abs(a.x - xs) < 1e-9) {
                    hit = a, hitSeg = i, atVertex = found = true;
                } else if ((a.x - xs) * (b.x - xs) < 0 && std::abs(b.x - xs) >= 1e-9) {
                    const double t = (xs - a.x) / (b.x - a.x);
                    hit = P2{xs, a.y + t * (b.y - a.y)};
                    hitSeg = i;
                    found = true;
                }
            }
            if (!found) return no("seam in a tongue");
            loop.push_back({hit, hp[hitSeg].b, hp[hitSeg].h});
            for (size_t i = hitSeg + 1; i < hp.size(); ++i) loop.push_back(hp[i]);
        }
        double x = holder ? holder->xb : xs;
        const double xEnd = holder ? holder->xa + 2 * PI : xs + 2 * PI;
        for (const auto& t : ts) {
            if (&t == holder || t.xa < x - 1e-9) continue;
            if (t.xa > xEnd - 1e-9) break;
            arcs(x, t.xa);
            for (const auto& sgm : path(t)) loop.push_back(sgm);
            x = t.xb;
        }
        arcs(x, xEnd);
        if (holder) {
            for (size_t i = 0; i < hitSeg; ++i) {
                Seg sgm = hp[i];
                sgm.a.x += 2 * PI, sgm.b.x += 2 * PI;
                if (sgm.h.lab == Lab::TopR) sgm.h.copy += n;
                loop.push_back(sgm);
            }
            if (!atVertex) {
                Seg last = hp[hitSeg];
                last.a.x += 2 * PI;
                last.b = P2{hit.x + 2 * PI, hit.y};
                if (last.h.lab == Lab::TopR) last.h.copy += n;
                loop.push_back(last);
            }
        }
        for (size_t i = 0; i + 1 < loop.size(); ++i)
            if (std::hypot(loop[i].b.x - loop[i + 1].a.x, loop[i].b.y - loop[i + 1].a.y) > 1e-9) return no("cylinder boundary");
        if (std::hypot(loop.back().b.x - loop.front().a.x - 2 * PI, loop.back().b.y - loop.front().a.y) > 1e-9) return no("cylinder boundary");
        const double off = -Uof(xs) + (usgn > 0 ? 0 : 2 * PI);
        std::vector<int> vs;
        for (const auto& sgm : loop) vs.push_back(vertexAt(onR(sgm.a.x, sgm.a.y)));
        hitV = vs.front();
        vs.push_back(vs.front());
        TopoDS_Wire w;
        bb.MakeWire(w);
        for (size_t i = 0; i < loop.size(); ++i) {
            std::optional<TopoDS_Edge> ed;
            if (!cylEdge(loop[i].a, loop[i].b, loop[i].h, off, locC, vs[i], vs[i + 1], ed)) return no("cylinder edge");
            bb.Add(w, *ed);
        }
        TopoDS_Edge seamC;
        std::vector<TopoDS_Edge> chain;
        {
            const TopoDS_Wire cw = BRepTools::OuterWire(C);
            std::vector<TopoDS_Edge> seq;
            for (BRepTools_WireExplorer we(cw, C); we.More(); we.Next()) seq.push_back(we.Current());
            size_t ib = seq.size();
            for (size_t i = 0; i < seq.size(); ++i)
                if (seq[i].IsSame(bottom)) ib = i;
            if (ib == seq.size() || seq.size() < 4) return no("cylinder wire");
            for (size_t j = 1; j < seq.size(); ++j) {
                const TopoDS_Edge& e = seq[(ib + j) % seq.size()];
                if (BRep_Tool::IsClosed(e, C)) {
                    if (seamC.IsNull()) seamC = e;
                    continue;
                }
                chain.push_back(e);
            }
            int wires = 0;
            for (TopExp_Explorer ex(C, TopAbs_WIRE); ex.More(); ex.Next()) ++wires;
            if (wires != 1 || seamC.IsNull() || chain.empty()) return no("cylinder wire");
        }
        TopoDS_Vertex top;
        {
            TopoDS_Vertex a, b;
            TopExp::Vertices(seamC, a, b);
            const TopoDS_Vertex c0 = TopExp::FirstVertex(chain.front(), true), c1 = TopExp::LastVertex(chain.back(), true);
            for (const auto& v : {a, b})
                if (v.IsSame(c0) || v.IsSame(c1)) top = v;
            if (top.IsNull()) return no("seam vertex");
        }
        const double zT = BRep_Tool::Pnt(top).Z(), zH = hit.y + z0;
        TopoDS_Edge seam;
        bb.MakeEdge(seam, line3d(onR(xs, hit.y), zH, gp_Pnt(R * std::cos(xs), R * std::sin(xs), zT), zT), KNURL_TOL);
        const bool ccw = usgn * vsgn > 0;
        const double ua = Uof(xs) + off, ub = Uof(xs + 2 * PI) + off;
        const Handle(Geom2d_Curve) la = line2d(gp_Pnt2d(ua, Vof(zH)), zH, gp_Pnt2d(ua, Vof(zT)), zT), lb = line2d(gp_Pnt2d(ub, Vof(zH)), zH, gp_Pnt2d(ub, Vof(zT)), zT);
        bb.UpdateEdge(seam, ccw ? lb : la, ccw ? la : lb, sC, locC, KNURL_TOL);
        bb.Range(seam, zH, zT);
        bb.Add(seam, verts[size_t(vs.front())].Oriented(TopAbs_FORWARD));
        bb.Add(seam, top.Oriented(TopAbs_REVERSED));
        bb.SameRange(seam, true);
        bb.SameParameter(seam, true);
        bb.Add(w, seam);
        {
            double f, l;
            const TopoDS_Edge& e0 = chain.front();
            const Handle(Geom2d_Curve) c2 = BRep_Tool::CurveOnSurface(e0, C, f, l);
            const double u0 = c2->Value(e0.Orientation() == TopAbs_REVERSED ? l : f).X();
            if (std::abs(u0 - ua) < std::abs(u0 - ub)) {
                std::reverse(chain.begin(), chain.end());
                for (auto& e : chain) e.Reverse();
            }
            for (const auto& e : chain) bb.Add(w, e);
        }
        bb.Add(w, TopoDS::Edge(seam.Reversed()));
        if (!ccw) w.Reverse();
        TopoDS_Face f;
        bb.MakeFace(f, sC, locC, KNURL_TOL);
        bb.Add(f, w);
        gp_Pnt q;
        gp_Vec du, dv;
        sC->D1(Uof(xs + PI) + off, Vof((zT + p.z1) / 2), q, du, dv);
        gp_Vec nrm = du.Crossed(dv);
        if (!locC.IsIdentity()) nrm.Transform(locC.Transformation());
        if (nrm.Dot(gp_Vec(std::cos(xs + PI), std::sin(xs + PI), 0)) < 0) f.Reverse();
        KnurlOrigin o;
        o.kind = KnurlOrigin::Kind::Body, o.body = C, o.modified = true;
        all.push_back({f, {o}});
    }
    if (cancelled(cancel)) return no("cancelled");

    std::vector<std::vector<EdgeSpec>> gspecs(grooves.size());
    for (size_t gi = 0; gi < grooves.size(); ++gi) {
        const auto& pc = grooves[gi];
        const int s = pc.s;
        const double e = pc.si == 0 ? 1 : -1;
        const Handle(Geom_Surface)& surf = g.master[s][pc.si];
        const auto& v = pc.poly.v;
        for (size_t i = 0; i < v.size(); ++i) {
            const P2& P = v[i];
            const P2& Q = v[(i + 1) % v.size()];
            const Half& h = pc.poly.e[i];
            const double zP = P.y + z0, zQ = Q.y + z0, tP = g.tOf(e * g.aOf(P, s)), tQ = g.tOf(e * g.aOf(Q, s));
            EdgeSpec sp;
            if (h.lab == Lab::Bottom || h.lab == Lab::TopR) {
                const double t = h.lab == Lab::Bottom ? 0.0 : g.tR();
                sp.c3 = g.straight ? Handle(Geom_Curve)(new Geom_Line(gp_Pnt(g.rv + t * std::cos(g.half), e * t * std::sin(g.half), 0), gp_Dir(0, 0, 1)))
                                   : surf->VIso(t);
                sp.c2 = line2d(g.groovePar(zP, t), zP, g.groovePar(zQ, t), zQ);
                sp.pf = zP, sp.pt = zQ;
            } else if (std::abs(h.A) < 1e-12) {
                const double z = zP;
                sp.c3 = g.straight ? line3d(g.sidePoint(P.x, P.y, s, e), tP, g.sidePoint(Q.x, Q.y, s, e), tQ) : surf->UIso(z);
                sp.c2 = line2d(g.groovePar(z, tP), tP, g.groovePar(z, tQ), tQ);
                sp.pf = tP, sp.pt = tQ;
            } else if (std::abs(h.B) < 1e-12 && h.lab == Lab::Other) {
                const double ya = std::min(P.y, Q.y), yb = std::max(P.y, Q.y);
                bool fine = false;
                for (int M = 9; M <= 1025 && !fine; M = 2 * M - 1) {
                    Handle(NCollection_HArray1<gp_Pnt>) p3 = new NCollection_HArray1<gp_Pnt>(1, M);
                    Handle(NCollection_HArray1<gp_Pnt2d>) p2 = new NCollection_HArray1<gp_Pnt2d>(1, M);
                    Handle(NCollection_HArray1<double>) prm = new NCollection_HArray1<double>(1, M);
                    for (int j = 1; j <= M; ++j) {
                        const double y = ya + (yb - ya) * (j - 1) / (M - 1);
                        p3->SetValue(j, g.sidePoint(P.x, y, s, e));
                        p2->SetValue(j, g.groovePar(y + z0, g.tOf(e * g.aOf(P2{P.x, y}, s))));
                        prm->SetValue(j, y + z0);
                    }
                    GeomAPI_Interpolate i3(p3, prm, false, 1e-12);
                    Geom2dAPI_Interpolate i2(p2, prm, false, 1e-12);
                    i3.Perform(), i2.Perform();
                    if (!i3.IsDone() || !i2.IsDone()) return no("meridian curve");
                    sp.c3 = i3.Curve(), sp.c2 = i2.Curve();
                    fine = true;
                    for (int j = 1; j < M && fine; ++j) {
                        const double y = ya + (yb - ya) * (j - 0.5) / (M - 1);
                        const gp_Pnt exact = g.sidePoint(P.x, y, s, e);
                        const gp_Pnt2d uv = sp.c2->Value(y + z0);
                        fine = sp.c3->Value(y + z0).Distance(exact) < KNURL_TOL / 10 && surf->Value(uv.X(), uv.Y()).Distance(exact) < KNURL_TOL / 4;
                    }
                }
                if (!fine) return no("meridian curve");
                sp.pf = zP, sp.pt = zQ;
            } else {
                return no("edge kind");
            }
            gspecs[gi].push_back(sp);
        }
    }
    for (int c = 0; c < n; ++c) {
        if (cancelled(cancel)) return no("cancelled");
        const TopLoc_Location L = rotation(c * D);
        for (size_t gi = 0; gi < grooves.size(); ++gi) {
            const auto& pc = grooves[gi];
            const int s = pc.s;
            const double e = pc.si == 0 ? 1 : -1;
            const Handle(Geom_Surface)& surf = g.master[s][pc.si];
            const auto& v = pc.poly.v;
            std::vector<int> vs;
            std::vector<gp_Pnt2d> uv;
            for (const auto& q : v) {
                vs.push_back(vertexAt(rotZ(g.sidePoint(q.x, q.y, s, e), c * D)));
                uv.push_back(g.groovePar(q.y + z0, g.tOf(e * g.aOf(q, s))));
            }
            std::vector<TopoDS_Edge> edges;
            for (size_t i = 0; i < v.size(); ++i) {
                const EdgeSpec& sp = gspecs[gi][i];
                const size_t j = (i + 1) % v.size();
                const double t = pc.poly.e[i].lab == Lab::TopR ? hitOn(P2{v[i].x + c * D, v[i].y}, P2{v[j].x + c * D, v[j].y}) : -1;
                if (t > 0) {
                    EdgeSpec s1 = sp, s2 = sp;
                    s1.pt = s2.pf = hit.y + z0;
                    edges.push_back(edgeOf(s1, L, surf, L, vs[i], hitV));
                    edges.push_back(edgeOf(s2, L, surf, L, hitV, vs[j]));
                } else {
                    edges.push_back(edgeOf(sp, L, surf, L, vs[i], vs[j]));
                }
            }
            P2 m{0, 0};
            for (const auto& q : v) m.x += q.x / double(v.size()), m.y += q.y / double(v.size());
            const double phi = m.x + c * D;
            KnurlOrigin o;
            o.kind = KnurlOrigin::Kind::Side, o.system = s, o.side = int(e), o.copy = c;
            all.push_back({makeFace(surf, L, edges, uv, g.groovePar(m.y + z0, g.tOf(e * g.aOf(m, s))), gp_Vec(e * std::sin(phi), -e * std::cos(phi), 0)), {o}});
        }
    }

    for (int c = 0; c < n; ++c)
        for (const auto& q0 : tops) {
            Poly q = q0;
            for (auto& w : q.v) w.x += c * D;
            for (auto& h : q.e) h.copy += c;
            P2 m{0, 0};
            for (const auto& w : q.v) m.x += w.x / double(q.v.size()), m.y += w.y / double(q.v.size());
            const double off = -2 * PI * std::floor(Uof(m.x) / (2 * PI));
            std::vector<int> vs;
            std::vector<gp_Pnt2d> uv;
            for (const auto& w : q.v) vs.push_back(vertexAt(onR(w.x, w.y))), uv.emplace_back(Uof(w.x) + off, Vof(w.y + z0));
            std::vector<TopoDS_Edge> edges;
            for (size_t i = 0; i < q.v.size(); ++i) {
                std::optional<TopoDS_Edge> ed;
                if (!cylEdge(q.v[i], q.v[(i + 1) % q.v.size()], q.e[i], off, locC, vs[i], vs[(i + 1) % q.v.size()], ed)) return no("top edge");
                edges.push_back(*ed);
            }
            KnurlOrigin o;
            o.kind = KnurlOrigin::Kind::Body, o.body = C, o.modified = true;
            all.push_back({makeFace(sC, locC, edges, uv, gp_Pnt2d(Uof(m.x) + off, Vof(m.y + z0)), gp_Vec(std::cos(m.x), std::sin(m.x), 0)), {o}});
        }
    if (cancelled(cancel)) return no("cancelled");

    const double zW = p.z1;
    auto section = [&](int s, int c) {
        const double phi = c * D + g.sig[s] * k * yW;
        const gp_Pnt V(g.rv * std::cos(phi), g.rv * std::sin(phi), zW), Sp(R * std::cos(phi + dR), R * std::sin(phi + dR), zW),
            Sm(R * std::cos(phi - dR), R * std::sin(phi - dR), zW);
        const gp_Circ circ(gp_Ax2(gp_Pnt(0, 0, zW), gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)), R);
        BRepBuilderAPI_MakeWire mw(BRepBuilderAPI_MakeEdge(Sm, V).Edge(), BRepBuilderAPI_MakeEdge(V, Sp).Edge(),
                                   BRepBuilderAPI_MakeEdge(circ, Sm, Sp).Edge());
        return BRepBuilderAPI_MakeFace(gp_Pln(gp_Pnt(0, 0, zW), gp_Dir(0, 0, 1)), mw.Wire(), true).Face();
    };
    auto capOrigin = [&](int s, int c) {
        KnurlOrigin o;
        o.kind = KnurlOrigin::Kind::Cap, o.system = s, o.copy = c;
        return o;
    };
    std::vector<std::pair<TopoDS_Face, std::vector<KnurlOrigin>>> caps;
    auto capFaces = [&](const TopoDS_Shape& sh, const std::vector<KnurlOrigin>& o) {
        for (TopExp_Explorer ex(sh, TopAbs_FACE); ex.More(); ex.Next()) caps.push_back({TopoDS::Face(ex.Current()), o});
    };
    if (S == 1) {
        capFaces(section(0, 0), {capOrigin(0, 0)});
    } else {
        auto crossing = [&](int s) {
            std::vector<int> cs;
            const double d0 = g.sig[s] * k * yW - g.sig[1 - s] * k * yW;
            for (int c = int(std::floor((d0 - 2 * dR) / D)) - 1; c <= int(std::ceil((d0 + 2 * dR) / D)) + 1; ++c)
                if (std::abs(d0 - c * D) < 2 * dR - 1e-12) cs.push_back(c);
            return cs;
        };
        for (int s = 0; s < 2; ++s) {
            const TopoDS_Face own = section(s, 0);
            const auto cs = crossing(s);
            if (cs.empty()) {
                capFaces(own, {capOrigin(s, 0)});
                continue;
            }
            std::vector<TopoDS_Face> other;
            NCollection_List<TopoDS_Shape> tools, args;
            for (int c : cs) other.push_back(section(1 - s, c)), tools.Append(other.back());
            args.Append(own);
            BRepAlgoAPI_Cut cut;
            cut.SetArguments(args), cut.SetTools(tools), cut.SetRunParallel(occtParallel());
            cut.Build();
            if (!cut.IsDone() || cut.HasErrors()) return no("cap");
            capFaces(cut.Shape(), {capOrigin(s, 0)});
            if (s == 0)
                for (size_t i = 0; i < cs.size(); ++i) {
                    BRepAlgoAPI_Common cm(own, other[i]);
                    if (!cm.IsDone() || cm.HasErrors()) return no("cap");
                    capFaces(cm.Shape(), {capOrigin(0, 0), capOrigin(1, cs[i])});
                }
        }
    }
    const Handle(Geom_Surface) capPlane = new Geom_Plane(gp_Pln(gp_Pnt(0, 0, zW), gp_Dir(0, 0, 1)));
    for (int c = 0; c < n; ++c) {
        if (cancelled(cancel)) return no("cancelled");
        const TopLoc_Location L = rotation(c * D);
        for (const auto& [cf, os] : caps) {
            TopoDS_Wire w;
            bb.MakeWire(w);
            double area = 0;
            std::vector<gp_Pnt> ring;
            const TopoDS_Wire ow = BRepTools::OuterWire(cf);
            for (BRepTools_WireExplorer we(ow, cf); we.More(); we.Next()) {
                const TopoDS_Edge& e0 = we.Current();
                TopLoc_Location el;
                double f, l;
                const Handle(Geom_Curve) c3 = BRep_Tool::Curve(e0, el, f, l);
                const bool rev = e0.Orientation() == TopAbs_REVERSED;
                const TopLoc_Location cl = L * el;
                gp_Pnt a = c3->Value(rev ? l : f), b = c3->Value(rev ? f : l), m = c3->Value((f + l) / 2);
                a.Transform(cl.Transformation()), b.Transform(cl.Transformation()), m.Transform(cl.Transformation());
                const int va = vertexAt(a), vb = vertexAt(b);
                EdgeSpec sp;
                sp.c3 = c3, sp.pf = rev ? l : f, sp.pt = rev ? f : l;
                double th = -1e300;
                if (hitV >= 0 && std::abs(hit.y - yW) < 1e-12) {
                    if (const Handle(Geom_Circle) circ = Handle(Geom_Circle)::DownCast(c3); !circ.IsNull()) {
                        const gp_Pnt hl = onR(hit.x, hit.y).Transformed(cl.Transformation().Inverted());
                        const double u = ElCLib::Parameter(circ->Circ(), hl);
                        const double lo = std::min(f, l), hi = std::max(f, l);
                        const double um = u + 2 * PI * std::floor((lo - u) / (2 * PI) + 1);
                        if (um > lo + 1e-9 && um < hi - 1e-9) th = um;
                    }
                }
                if (th > -1e299) {
                    EdgeSpec s1 = sp, s2 = sp;
                    s1.pt = s2.pf = th;
                    bb.Add(w, edgeOf(s1, cl, Handle(Geom_Surface)(), TopLoc_Location(), va, hitV));
                    bb.Add(w, edgeOf(s2, cl, Handle(Geom_Surface)(), TopLoc_Location(), hitV, vb));
                } else {
                    bb.Add(w, edgeOf(sp, cl, Handle(Geom_Surface)(), TopLoc_Location(), va, vb));
                }
                ring.push_back(a), ring.push_back(m);
            }
            for (size_t i = 0; i < ring.size(); ++i) area += ring[i].X() * ring[(i + 1) % ring.size()].Y() - ring[(i + 1) % ring.size()].X() * ring[i].Y();
            if (area < 0) w.Reverse();
            TopoDS_Face f;
            bb.MakeFace(f, capPlane, KNURL_TOL);
            bb.Add(f, w);
            f.Reverse();
            std::vector<KnurlOrigin> moved = os;
            for (auto& o : moved) o.copy = ((o.copy + c) % n + n) % n;
            all.push_back({f, moved});
        }
    }

    {
        struct Run {
            double x0, x1;
            int kind;
            int s = 0;
            double e = 0;
            double shift = 0;
        };
        std::vector<Run> runs;
        auto collect = [&](const Poly& q, int kind, int s, double e) {
            for (size_t i = 0; i < q.v.size(); ++i)
                if (q.e[i].lab == Lab::ZS) {
                    const P2& a = q.v[i];
                    const P2& b = q.v[(i + 1) % q.v.size()];
                    runs.push_back({std::min(a.x, b.x), std::max(a.x, b.x), kind, s, e, 0});
                }
        };
        for (const auto& pc : grooves) collect(pc.poly, 1, pc.s, pc.si == 0 ? 1 : -1);
        for (const auto& q : tops) collect(q, 0, 0, 0);
        for (const auto& q : tongues) collect(q, 0, 0, 0);
        std::vector<Run> ring;
        double w0 = 1e300;
        for (const auto& r : runs) w0 = std::min(w0, r.x0);
        for (int c = 0; c < n; ++c)
            for (const auto& r : runs) {
                const double m = 2 * PI * std::floor((r.x0 + c * D - w0 + 1e-9) / (2 * PI));
                ring.push_back({r.x0 + c * D - m, r.x1 + c * D - m, r.kind, r.s, r.e, c * D - m});
            }
        std::sort(ring.begin(), ring.end(), [](const Run& a, const Run& b) { return a.x0 < b.x0; });
        for (size_t i = 0; i + 1 < ring.size(); ++i)
            if (std::abs(ring[i].x1 - ring[i + 1].x0) > 1e-9) return no("end outline");
        if (std::abs(ring.back().x1 - ring.front().x0 - 2 * PI) > 1e-9) return no("end outline");
        auto pointAt = [&](const Run& r, double x) {
            if (r.kind == 0) return onR(x, ys);
            return rotZ(g.sidePoint(x - r.shift, ys, r.s, r.e), r.shift);
        };
        TopoDS_Wire w;
        bb.MakeWire(w);
        for (const auto& r : ring) {
            const gp_Pnt a = pointAt(r, r.x0), b = pointAt(r, r.x1);
            const int va = vertexAt(a), vb = vertexAt(b);
            EdgeSpec sp;
            if (const double t = r.kind == 0 ? hitOn(P2{r.x0, ys}, P2{r.x1, ys}) : -1; t > 0) {
                const double xh = r.x0 + t * (r.x1 - r.x0);
                sp.c3 = circleAt(zs), sp.pf = r.x0, sp.pt = xh;
                bb.Add(w, edgeOf(sp, TopLoc_Location(), Handle(Geom_Surface)(), TopLoc_Location(), va, hitV));
                sp.pf = xh, sp.pt = r.x1;
                bb.Add(w, edgeOf(sp, TopLoc_Location(), Handle(Geom_Surface)(), TopLoc_Location(), hitV, vb));
                continue;
            }
            if (r.kind == 0) {
                sp.c3 = circleAt(zs), sp.pf = r.x0, sp.pt = r.x1;
            } else {
                sp.c3 = line3d(a, 0, b, a.Distance(b)), sp.pf = 0, sp.pt = a.Distance(b);
            }
            bb.Add(w, edgeOf(sp, TopLoc_Location(), Handle(Geom_Surface)(), TopLoc_Location(), va, vb));
        }
        TopoDS_Face f;
        bb.MakeFace(f, new Geom_Plane(gp_Pln(gp_Pnt(0, 0, zs), gp_Dir(0, 0, 1))), KNURL_TOL);
        bb.Add(f, w);
        const TopoDS_Wire ow = BRepTools::OuterWire(E);
        for (TopExp_Explorer ex(E, TopAbs_WIRE); ex.More(); ex.Next()) {
            if (ex.Current().IsSame(ow)) continue;
            TopoDS_Wire hw = TopoDS::Wire(ex.Current());
            const bool eRev = E.Orientation() == TopAbs_REVERSED;
            const bool eDown = BRepAdaptor_Surface(E, false).Plane().Axis().Direction().Z() < 0;
            if (eRev != eDown) hw.Reverse();
            bb.Add(f, hw);
        }
        f.Reverse();
        KnurlOrigin o;
        o.kind = KnurlOrigin::Kind::Body, o.body = E, o.modified = true;
        all.push_back({f, {o}});
    }
    if (cancelled(cancel)) return no("cancelled");

    for (const auto& f : others) {
        KnurlOrigin o;
        o.kind = KnurlOrigin::Kind::Body, o.body = f;
        all.push_back({f, {o}});
    }
    TopoDS_Shell shell;
    bb.MakeShell(shell);
    for (const auto& [f, o] : all) bb.Add(shell, f);
    shell.Closed(true);
    TopoDS_Solid sol;
    bb.MakeSolid(sol);
    bb.Add(sol, shell);
    TopoDS_Shape out = sol;
    KnurlResult res;
    res.solid = out.Moved(toGlob);
    TopExp_Explorer exg(res.solid, TopAbs_FACE);
    for (const auto& [f, os] : all) {
        if (!exg.More()) return no("faces");
        std::vector<KnurlOrigin> o2 = os;
        for (auto& o : o2)
            if (o.kind == KnurlOrigin::Kind::Body) o.body = TopoDS::Face(o.body.Moved(toGlob));
        res.faces.push_back({TopoDS::Face(exg.Current()), o2});
        exg.Next();
    }
    return res;
}

}
