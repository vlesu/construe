// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel_occt/occt_section_blend.h"

#include "kernel_occt/occt_ops.h"

#include <BRepAdaptor_CompCurve.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <GProp_GProps.hxx>
#include <GeomAPI_ProjectPointOnSurf.hxx>
#include <Geom_Surface.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Mat.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace construe::kernel::occt {

namespace {

constexpr int SECTION_COUNT = 32;
constexpr double SECTION_ON_FACE_TOL = 1e-4;
constexpr int SECTION_NEWTON_STEPS = 40;
constexpr double SECTION_NEWTON_TOL = 1e-9;
constexpr int SECTION_LIMIT_STEPS = 14;
constexpr double SECTION_ZERO = 1e-6;

Error failed(const char* detail) {
    return Error("KERNEL_OPERATION_FAILED").with("name", std::string("edgeBlendTool")).with("detail", std::string(detail));
}

struct Surf {
    Handle(Geom_Surface) s;
    double sign = 1;
    TopoDS_Face face;
};

Surf surfOf(const TopoDS_Face& f) {
    return {BRep_Tool::Surface(f), f.Orientation() == TopAbs_REVERSED ? -1.0 : 1.0, f};
}

bool footNormal(const Surf& a, const gp_Pnt& p, gp_Pnt& foot, gp_Vec& n) {
    try {
        GeomAPI_ProjectPointOnSurf proj(p, a.s);
        if (!proj.IsDone() || proj.NbPoints() == 0) return false;
        double u = 0, v = 0;
        proj.LowerDistanceParameters(u, v);
        gp_Vec su, sv;
        a.s->D1(u, v, foot, su, sv);
        n = su.Crossed(sv) * a.sign;
        if (n.Magnitude() < 1e-12) return false;
        n.Normalize();
        return true;
    } catch (const Standard_Failure&) {
        return false;
    }
}

bool onFace(const TopoDS_Face& f, const gp_Pnt& p) {
    try {
        BRepExtrema_DistShapeShape d(BRepBuilderAPI_MakeVertex(p), f);
        return d.IsDone() && d.NbSolution() > 0 && d.Value() <= SECTION_ON_FACE_TOL;
    } catch (const Standard_Failure&) {
        return false;
    }
}

struct Spine {
    BRepAdaptor_CompCurve c;
    double length = 0;
    explicit Spine(const TopoDS_Wire& w) : c(w) { length = GCPnts_AbscissaPoint::Length(c); }
    bool at(double t, gp_Pnt& p, gp_Vec& tg) const {
        try {
            GCPnts_AbscissaPoint ap(c, std::clamp(t, 0.0, 1.0) * length, c.FirstParameter());
            if (!ap.IsDone()) return false;
            c.D1(ap.Parameter(), p, tg);
            if (tg.Magnitude() < 1e-12) return false;
            tg.Normalize();
            return true;
        } catch (const Standard_Failure&) {
            return false;
        }
    }
};

bool solve3(const std::array<gp_Vec, 3>& rows, const std::array<double, 3>& r, gp_Vec& x) {
    gp_Mat m(rows[0].XYZ(), rows[1].XYZ(), rows[2].XYZ());
    m.Transpose();
    if (std::abs(m.Determinant()) < 1e-14) return false;
    try {
        m.Invert();
    } catch (const Standard_Failure&) {
        return false;
    }
    x = gp_Vec(m.Value(1, 1) * r[0] + m.Value(1, 2) * r[1] + m.Value(1, 3) * r[2],
               m.Value(2, 1) * r[0] + m.Value(2, 2) * r[1] + m.Value(2, 3) * r[2],
               m.Value(3, 1) * r[0] + m.Value(3, 2) * r[1] + m.Value(3, 3) * r[2]);
    return true;
}

bool convexCorner(const Spine& sp, const Surf& a, const Surf& b) {
    gp_Pnt p, fa, fb;
    gp_Vec tg, na, nb;
    if (!sp.at(0.5, p, tg) || !footNormal(a, p, fa, na) || !footNormal(b, p, fb, nb)) return true;
    gp_Vec m = na.Crossed(tg);
    if (m.Magnitude() < 1e-12) return true;
    m.Normalize();
    const double eps = std::max(1e-3, 1e-4 * sp.length);
    if (!onFace(a.face, p.Translated(m * eps)) && onFace(a.face, p.Translated(-m * eps))) m.Reverse();
    return m.Dot(nb) < 0;
}

struct Ball {
    gp_Pnt c, ta, tb;
    double r = 0;
};

std::optional<Ball> ballAt(const Surf& a, const Surf& b, const gp_Pnt& p, const gp_Vec& tg, double r, bool convex) {
    gp_Pnt fa, fb;
    gp_Vec na, nb;
    if (!footNormal(a, p, fa, na) || !footNormal(b, p, fb, nb)) return std::nullopt;
    const double k = convex ? -1.0 : 1.0, c0 = na.Dot(nb);
    if (1 + c0 < 1e-9) return std::nullopt;
    gp_Pnt c = p.Translated((na + nb) * (k * r / (1 + c0)));
    for (int it = 0; it < SECTION_NEWTON_STEPS; ++it) {
        if (!footNormal(a, c, fa, na) || !footNormal(b, c, fb, nb)) return std::nullopt;
        const double sa = gp_Vec(fa, c).Dot(na), sb = gp_Vec(fb, c).Dot(nb), sp = gp_Vec(p, c).Dot(tg);
        const std::array<double, 3> res{k * r - sa, k * r - sb, -sp};
        if (std::max({std::abs(res[0]), std::abs(res[1]), std::abs(res[2])}) <= SECTION_NEWTON_TOL * std::max(1.0, r)) {
            if (gp_Vec(fa, c).Dot(na) * k < 0 || gp_Vec(fb, c).Dot(nb) * k < 0) return std::nullopt;
            return Ball{c, fa, fb, r};
        }
        gp_Vec d;
        if (!solve3({na, nb, tg}, res, d)) return std::nullopt;
        c.Translate(d);
    }
    return std::nullopt;
}

std::optional<std::pair<gp_Pnt, gp_Pnt>> chamferAt(const Surf& a, const Surf& b, const gp_Pnt& p, const gp_Vec& tg, double d,
                                                   bool convex) {
    std::array<gp_Pnt, 2> out;
    for (int i = 0; i < 2; ++i) {
        const Surf& s = i == 0 ? a : b;
        const Surf& o = i == 0 ? b : a;
        gp_Pnt fs, fo;
        gp_Vec ns, no;
        if (!footNormal(s, p, fs, ns) || !footNormal(o, p, fo, no)) return std::nullopt;
        gp_Vec m = ns.Crossed(tg);
        if (m.Magnitude() < 1e-12) return std::nullopt;
        m.Normalize();
        if ((m.Dot(no) < 0) != convex) m.Reverse();
        gp_Pnt x = p.Translated(m * d);
        for (int it = 0; it < 4; ++it) {
            gp_Pnt f;
            gp_Vec n;
            if (!footNormal(s, x, f, n)) return std::nullopt;
            gp_Vec v(p, f);
            if (v.Magnitude() < 1e-12) return std::nullopt;
            x = p.Translated(v.Normalized() * d);
        }
        gp_Vec n;
        if (!footNormal(s, x, out[size_t(i)], n)) return std::nullopt;
    }
    return std::pair{out[0], out[1]};
}

TopoDS_Edge line(const gp_Pnt& a, const gp_Pnt& b) { return BRepBuilderAPI_MakeEdge(a, b).Edge(); }

std::optional<TopoDS_Wire> sectionWire(const gp_Pnt& ta, const gp_Pnt& tb, const std::optional<gp_Pnt>& m, const gp_Pnt& A,
                                       const gp_Pnt& B, const gp_Pnt& D) {
    try {
        BRepBuilderAPI_MakeWire w;
        if (m) {
            GC_MakeArcOfCircle arc(ta, *m, tb);
            if (!arc.IsDone()) return std::nullopt;
            w.Add(BRepBuilderAPI_MakeEdge(arc.Value()).Edge());
        } else {
            w.Add(line(ta, tb));
        }
        w.Add(line(tb, B));
        w.Add(line(B, D));
        w.Add(line(D, A));
        w.Add(line(A, ta));
        if (!w.IsDone()) return std::nullopt;
        return w.Wire();
    } catch (const Standard_Failure&) {
        return std::nullopt;
    }
}

std::optional<TopoDS_Wire> sectorWire(const gp_Pnt& c, const gp_Pnt& ta, const gp_Pnt& m, const gp_Pnt& tb) {
    try {
        GC_MakeArcOfCircle arc(ta, m, tb);
        if (!arc.IsDone()) return std::nullopt;
        BRepBuilderAPI_MakeWire w;
        w.Add(line(c, ta));
        w.Add(BRepBuilderAPI_MakeEdge(arc.Value()).Edge());
        w.Add(line(tb, c));
        if (!w.IsDone()) return std::nullopt;
        return w.Wire();
    } catch (const Standard_Failure&) {
        return std::nullopt;
    }
}

struct Section {
    std::optional<TopoDS_Wire> wire;
    gp_Pnt point;
};

std::optional<SectionBlendSolid> loftOnce(const std::vector<Section>& secs, const gp_Pnt& start, const gp_Pnt& end, bool labels,
                                          bool ruled, const Cancel* cancel) {
    try {
        BRepOffsetAPI_ThruSections th(Standard_True, ruled ? Standard_True : Standard_False, 1e-6);
        th.CheckCompatibility(Standard_False);
        std::optional<TopoDS_Wire> first;
        for (size_t i = 0; i < secs.size(); ++i) {
            if (secs[i].wire) {
                th.AddWire(*secs[i].wire);
                if (!first) first = secs[i].wire;
            } else {
                if (i != 0 && i + 1 != secs.size()) return std::nullopt;
                th.AddVertex(BRepBuilderAPI_MakeVertex(secs[i].point).Vertex());
            }
        }
        if (!first) return std::nullopt;
        if (!buildCancellable(th, cancel) || !th.IsDone()) return std::nullopt;
        TopoDS_Shape s = th.Shape();
        GProp_GProps gp;
        BRepGProp::VolumeProperties(s, gp);
        if (std::abs(gp.Mass()) < 1e-12) return std::nullopt;
        if (gp.Mass() < 0) s.Reverse();
        SectionBlendSolid out;
        for (TopExp_Explorer ex(s, TopAbs_SOLID); ex.More(); ex.Next()) {
            out.solid = ex.Current();
            break;
        }
        if (out.solid.IsNull() || !BRepCheck_Analyzer(out.solid).IsValid()) return std::nullopt;
        if (!labels) return out;
        int k = 0;
        std::vector<TopoDS_Shape> known;
        for (TopExp_Explorer ex(*first, TopAbs_EDGE); ex.More(); ex.Next(), ++k) {
            const TopoDS_Shape f = th.GeneratedFace(ex.Current());
            if (f.IsNull()) continue;
            for (TopExp_Explorer fx(out.solid, TopAbs_FACE); fx.More(); fx.Next())
                if (fx.Current().IsSame(f)) {
                    out.labels.push_back({TopoDS::Face(fx.Current()), k == 0 ? std::string("round1") : "side" + std::to_string(k)});
                    known.push_back(fx.Current());
                }
        }
        for (TopExp_Explorer fx(out.solid, TopAbs_FACE); fx.More(); fx.Next()) {
            bool seen = false;
            for (const auto& x : known) seen = seen || x.IsSame(fx.Current());
            if (seen) continue;
            GProp_GProps sp;
            BRepGProp::SurfaceProperties(fx.Current(), sp);
            const gp_Pnt c = sp.CentreOfMass();
            out.labels.push_back({TopoDS::Face(fx.Current()), c.Distance(start) <= c.Distance(end) ? "capStart" : "capEnd"});
        }
        return out;
    } catch (const Standard_Failure&) {
        return std::nullopt;
    }
}

std::optional<SectionBlendSolid> loft(const std::vector<Section>& secs, const gp_Pnt& start, const gp_Pnt& end, bool labels,
                                      const Cancel* cancel) {
    if (auto s = loftOnce(secs, start, end, labels, false, cancel)) return s;
    if (cancelled(cancel)) return std::nullopt;
    return loftOnce(secs, start, end, labels, true, cancel);
}

std::optional<TopoDS_Shape> outsideBody(const TopoDS_Shape& tool, const TopoDS_Shape& body, const Cancel* cancel) {
    NCollection_List<TopoDS_Shape> args, tools;
    args.Append(tool);
    tools.Append(body);
    auto cut = makeBoolean(BoolKind::Subtract, args, tools, 0.0);
    if (!buildCancellable(*cut, cancel) || !cut->IsDone() || cut->HasErrors()) return std::nullopt;
    TopoDS_Shape best;
    double vmax = 0;
    for (TopExp_Explorer ex(cut->Shape(), TopAbs_SOLID); ex.More(); ex.Next()) {
        GProp_GProps gp;
        BRepGProp::VolumeProperties(ex.Current(), gp);
        if (gp.Mass() > vmax) vmax = gp.Mass(), best = ex.Current();
    }
    if (best.IsNull()) return std::nullopt;
    return best;
}

double lawAt(const std::vector<std::pair<double, double>>& law, double t) {
    if (law.empty()) return 0;
    if (t <= law.front().first) return law.front().second;
    for (size_t i = 1; i < law.size(); ++i)
        if (t <= law[i].first) {
            const double a = law[i - 1].first, b = law[i].first;
            const double w = b - a > 1e-12 ? (t - a) / (b - a) : 1;
            return law[i - 1].second + w * (law[i].second - law[i - 1].second);
        }
    return law.back().second;
}

}

Result<SectionBlendSolid> edgeSectionBlend(const TopoDS_Shape& body, const TopoDS_Wire& spine, const TopoDS_Face& fa,
                                           const TopoDS_Face& fb, const std::vector<std::pair<double, double>>& law,
                                           SectionKind kind, const Cancel* cancel) {
    try {
        const Spine sp(spine);
        if (!(sp.length > SECTION_ZERO)) return failed("spine");
        const Surf a = surfOf(fa), b = surfOf(fb);
        const bool convex = convexCorner(sp, a, b);
        std::vector<double> ts;
        for (int i = 0; i <= SECTION_COUNT; ++i) ts.push_back(double(i) / SECTION_COUNT);
        for (const auto& [t, r] : law)
            if (t > 0 && t < 1) ts.push_back(t);
        std::sort(ts.begin(), ts.end());
        ts.erase(std::unique(ts.begin(), ts.end(), [](double x, double y) { return std::abs(x - y) < 1e-6; }), ts.end());
        std::vector<Section> secs, sectors;
        gp_Pnt start, end;
        for (size_t i = 0; i < ts.size(); ++i) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            const double t = ts[i], r = lawAt(law, t);
            gp_Pnt p;
            gp_Vec tg;
            if (!sp.at(t, p, tg)) return failed("spine");
            if (i == 0) start = p;
            end = p;
            if (r < SECTION_ZERO) {
                if (i != 0 && i + 1 != ts.size()) return failed("zero inside");
                secs.push_back({std::nullopt, p});
                sectors.push_back({std::nullopt, p});
                continue;
            }
            const double h = r;
            if (kind == SectionKind::Fillet) {
                const auto ball = ballAt(a, b, p, tg, r, convex);
                if (!ball) return failed("ball");
                const gp_Vec ua = gp_Vec(ball->c, ball->ta) / r, ub = gp_Vec(ball->c, ball->tb) / r;
                gp_Vec dir = ua + ub;
                if (dir.Magnitude() < 1e-9) return failed("ball");
                dir.Normalize();
                const gp_Pnt m = ball->c.Translated(dir * r);
                const double far = std::max(gp_Vec(ball->c, p).Dot(dir), r) + h;
                const auto w = sectionWire(ball->ta, ball->tb, m, ball->ta.Translated(ua * h), ball->tb.Translated(ub * h),
                                           ball->c.Translated(dir * far));
                if (!w) return failed("section");
                secs.push_back({w, p});
                sectors.push_back({sectorWire(ball->c, ball->ta, m, ball->tb), p});
                if (!sectors.back().wire) return failed("section");
            } else {
                const auto tt = chamferAt(a, b, p, tg, r, convex);
                if (!tt) return failed("chamfer");
                gp_Pnt f;
                gp_Vec na, nb;
                if (!footNormal(a, tt->first, f, na) || !footNormal(b, tt->second, f, nb)) return failed("chamfer");
                const gp_Vec wa = convex ? na : -na, wb = convex ? nb : -nb;
                gp_Vec dir = wa + wb;
                if (dir.Magnitude() < 1e-9) return failed("chamfer");
                dir.Normalize();
                const auto w = sectionWire(tt->first, tt->second, std::nullopt, tt->first.Translated(wa * h),
                                           tt->second.Translated(wb * h), p.Translated(dir * (2 * h)));
                if (!w) return failed("section");
                secs.push_back({w, p});
            }
        }
        auto tool = loft(secs, start, end, true, cancel);
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        if (!tool) return failed("loft");
        tool->cut = convex;
        if (kind == SectionKind::Fillet)
            if (auto sector = loft(sectors, start, end, false, cancel)) tool->sector = sector->solid;
        if (!convex) {
            const auto out = outsideBody(tool->solid, body, cancel);
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            if (!out) return failed("trim");
            SectionBlendSolid trimmed;
            trimmed.solid = *out;
            trimmed.cut = false;
            trimmed.sector = tool->sector;
            for (TopExp_Explorer fx(*out, TopAbs_FACE); fx.More(); fx.Next()) {
                const TopoDS_Face f = TopoDS::Face(fx.Current());
                std::string label = "side1";
                const Handle(Geom_Surface) s = BRep_Tool::Surface(f);
                for (const auto& [g, l] : tool->labels)
                    if (BRep_Tool::Surface(g).get() == s.get()) label = l;
                trimmed.labels.push_back({f, label});
            }
            return trimmed;
        }
        return *tool;
    } catch (const Standard_Failure&) {
        return failed("occt");
    }
}

Result<std::vector<std::pair<double, double>>> edgeSectionLimits(const TopoDS_Shape&, const TopoDS_Wire& spine,
                                                                 const TopoDS_Face& fa, const TopoDS_Face& fb, double size,
                                                                 int samples, SectionKind kind, const Cancel* cancel) {
    try {
        const Spine sp(spine);
        if (!(sp.length > SECTION_ZERO) || samples < 1) return failed("spine");
        const Surf a = surfOf(fa), b = surfOf(fb);
        const bool convex = convexCorner(sp, a, b);
        std::vector<std::pair<double, double>> out;
        for (int i = 0; i <= samples; ++i) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            const double t = double(i) / samples;
            gp_Pnt p;
            gp_Vec tg;
            if (!sp.at(t, p, tg)) return failed("spine");
            auto fits = [&](double r) {
                if (kind == SectionKind::Fillet) {
                    const auto ball = ballAt(a, b, p, tg, r, convex);
                    return ball && onFace(fa, ball->ta) && onFace(fb, ball->tb);
                }
                const auto tt = chamferAt(a, b, p, tg, r, convex);
                return tt && onFace(fa, tt->first) && onFace(fb, tt->second);
            };
            double lo = 0, hi = size;
            if (fits(size)) {
                lo = size;
            } else {
                for (int s = 0; s < SECTION_LIMIT_STEPS; ++s) {
                    const double mid = 0.5 * (lo + hi);
                    (fits(mid) ? lo : hi) = mid;
                }
            }
            out.push_back({t, lo});
        }
        return out;
    } catch (const Standard_Failure&) {
        return failed("occt");
    }
}

Result<SectionBlendSolid> fullRoundSectionBlend(const TopoDS_Shape&, const TopoDS_Wire& spine, const TopoDS_Face& side1,
                                                const TopoDS_Face& side2, const TopoDS_Face& middle, const Cancel* cancel) {
    try {
        const Spine sp(spine);
        if (!(sp.length > SECTION_ZERO)) return failed("spine");
        const Surf s1 = surfOf(side1), s2 = surfOf(side2), sm = surfOf(middle);
        std::vector<Section> secs;
        gp_Pnt start, end;
        for (int i = 0; i <= SECTION_COUNT; ++i) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            const double t = double(i) / SECTION_COUNT;
            gp_Pnt p;
            gp_Vec tg;
            if (!sp.at(t, p, tg)) return failed("spine");
            if (i == 0) start = p;
            end = p;
            gp_Pnt f1, f2, fm;
            gp_Vec n1, n2, nm;
            if (!footNormal(s1, p, f1, n1) || !footNormal(s2, p, f2, n2) || !footNormal(sm, p, fm, nm)) return failed("round");
            double r = 0.5 * std::abs(gp_Vec(f2, p).Dot(n2));
            if (!(r > SECTION_ZERO)) return failed("round");
            gp_Pnt c = p.Translated(-(n1 + nm) * r);
            bool done = false;
            for (int it = 0; it < SECTION_NEWTON_STEPS && !done; ++it) {
                if (!footNormal(s1, c, f1, n1) || !footNormal(s2, c, f2, n2) || !footNormal(sm, c, fm, nm)) return failed("round");
                const double d1 = gp_Vec(f1, c).Dot(n1) + r, d2 = gp_Vec(f2, c).Dot(n2) + r, dm = gp_Vec(fm, c).Dot(nm) + r;
                const double dp = gp_Vec(p, c).Dot(tg);
                if (std::max({std::abs(d1), std::abs(d2), std::abs(dm), std::abs(dp)}) <= SECTION_NEWTON_TOL * std::max(1.0, r)) {
                    done = true;
                    break;
                }
                gp_Vec dc;
                if (!solve3({n1 - nm, n2 - nm, tg}, {-(d1 - dm), -(d2 - dm), -dp}, dc)) return failed("round");
                c.Translate(dc);
                r -= dm + nm.Dot(dc);
                if (!(r > SECTION_ZERO)) return failed("round");
            }
            if (!done) return failed("round");
            const gp_Vec u1 = gp_Vec(c, f1) / r, u2 = gp_Vec(c, f2) / r, um = gp_Vec(c, fm) / r;
            const double h = r;
            gp_Vec chord(f1, f2);
            gp_Vec over = gp_Vec(c, fm);
            if (chord.Magnitude() > 1e-9) over -= chord.Normalized() * over.Dot(chord.Normalized());
            over = over.Magnitude() > 1e-9 ? over.Normalized() : um;
            const auto w = sectionWire(f1, f2, fm, f1.Translated(u1 * h), f2.Translated(u2 * h), c.Translated(over * (r + 2 * h)));
            if (!w) return failed("section");
            secs.push_back({w, p});
        }
        auto tool = loft(secs, start, end, true, cancel);
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        if (!tool) return failed("loft");
        tool->cut = true;
        return *tool;
    } catch (const Standard_Failure&) {
        return failed("occt");
    }
}

}
