// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/view_refs.h"
#include "drawing_views/flat_view.h"
#include "drawing_views/frame_scheme.h"
#include "drawing_views/kinematic_pairs.h"
#include "drawing_views/render.h"
#include "drawing_views/standard.h"
#include "regen/sheet_part.h"
#include "regen/assembly_model.h"
#include "regen/explode_lines.h"
#include "regen/section_cuts.h"
#include "drawing_views/view_parts.h"
#include "drawing_views/view_conventions.h"
#include "kernel/kernel_boolean.h"
#include "base_geom/geom2.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_topology.h"
#include "kernel/tolerances.h"
#include "doc/model.h"
#include "drawing_views/thread_runout.h"
#include "drawing_views/spring_coils.h"
#include "drawing_views/section_ribs.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <iterator>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <numbers>
#include <mutex>
#include <utility>

namespace construe::drawing {

using detail::Cut;
using detail::Frame;

namespace {

constexpr double VIEW_ARROW_GAP_MM = 5.0;
constexpr double LOCAL_ZIGZAG_MIN_MM = 8.0;

bool clipSegmentToBox(Point2& a, Point2& b, const Eigen::AlignedBox2d& box) {
    double t0 = 0, t1 = 1;
    const Point2 d = b - a;
    for (int i = 0; i < 2; ++i) {
        for (const double sgn : {-1.0, 1.0}) {
            const double p = sgn * d[i], q = sgn > 0 ? box.max()[i] - a[i] : a[i] - box.min()[i];
            if (std::abs(p) < 1e-15) {
                if (q < 0) return false;
                continue;
            }
            const double r = q / p;
            if (p < 0) t0 = std::max(t0, r);
            else t1 = std::min(t1, r);
        }
    }
    if (t0 > t1) return false;
    const Point2 a0 = a;
    a = a0 + t0 * d;
    b = a0 + t1 * d;
    return true;
}
constexpr double MODEL_SECTION_PARALLEL_TOL = 1e-6;

std::optional<Frame> baseFrame(const std::string& o) {
    auto mk = [](Vec3 n, Vec3 u) { return Frame{n, u, u.cross(n)}; };
    if (o == "front") return mk(Vec3::UnitZ(), Vec3::UnitY());
    if (o == "back") return mk(-Vec3::UnitZ(), Vec3::UnitY());
    if (o == "top") return mk(Vec3::UnitY(), -Vec3::UnitZ());
    if (o == "bottom") return mk(-Vec3::UnitY(), Vec3::UnitZ());
    if (o == "left") return mk(-Vec3::UnitX(), Vec3::UnitY());
    if (o == "right") return mk(Vec3::UnitX(), Vec3::UnitY());
    if (o == "iso") return mk(Vec3(1, 1, 1).normalized(), Vec3(-1, 2, -1).normalized());
    return std::nullopt;
}

std::optional<Frame> projectedFrame(const Frame& p, const std::string& dir) {
    if (dir == "top") return Frame{p.u, -p.n, p.r};
    if (dir == "bottom") return Frame{-p.u, p.n, p.r};
    if (dir == "left") return Frame{-p.r, p.u, p.n};
    if (dir == "right") return Frame{p.r, p.u, -p.n};
    return std::nullopt;
}

struct SectionLine {
    Point2 p1, p2, d, s;
};
std::optional<SectionLine> sectionLine(const doc::DrawingView& v) {
    const Point2 p1(v.line()[0][0], v.line()[0][1]), p2(v.line()[1][0], v.line()[1][1]);
    const double L = (p2 - p1).norm();
    if (!(L >= DRAWING_MIN_LINE)) return std::nullopt;
    const Point2 d = (p2 - p1) / L;
    Point2 s(d.y(), -d.x());
    if (v.flip()) s = -s;
    return SectionLine{p1, p2, d, s};
}

std::optional<Point2> sectionBindPoint(const dimdetail::Ctx& c, const Json& p) {
    if (!p.is_object()) return std::nullopt;
    Result<dimdetail::RefGeom> g = Error("DRAWING_SECTION_BIND_LOST");
    if (p.contains("vertex")) g = dimdetail::refGeom(c, doc::DimensionRef{"vertex", p["vertex"].get<std::string>(), 0, {}});
    else if (p.contains("center")) g = dimdetail::refGeom(c, doc::DimensionRef{"center", p["center"].get<std::string>(), 0, {}});
    else if (p.contains("mid")) g = dimdetail::refGeom(c, doc::DimensionRef{"edge", p["mid"].get<std::string>(), 0, {}});
    else if (p.contains("edge")) g = dimdetail::refGeom(c, doc::DimensionRef{"edge", p["edge"].get<std::string>(), 0, {}});
    if (!g) return std::nullopt;
    if (g->kind == dimdetail::RefGeom::Kind::Point) return g->a;
    if (g->kind == dimdetail::RefGeom::Kind::Segment) {
        const double at = p.contains("mid") ? 0.5 : p.value("at", 0.5);
        return Point2(g->a + at * (g->b - g->a));
    }
    return std::nullopt;
}

std::optional<Point2> sectionBindTarget(const dimdetail::Ctx& c, const Json& p, const Point2& stored) {
    if (!p.contains("x") && !p.contains("y")) return sectionBindPoint(c, p);
    Point2 r = stored;
    for (int k = 0; k < 2; ++k) {
        const char* key = k == 0 ? "x" : "y";
        if (!p.contains(key)) continue;
        const auto q = sectionBindPoint(c, p[key]);
        if (!q) return std::nullopt;
        r[k] = (*q)[k];
    }
    return r;
}

Result<std::optional<std::array<Point2, 2>>> boundSectionLine(const doc::DrawingView& v, const doc::DrawingView& parentBase, const Frame& pf,
                                                              double parentScale, const ModelProvider& models) {
    using Line = std::optional<std::array<Point2, 2>>;
    const Json& b = *v.lineBind();
    auto st = viewModel(models, parentBase);
    if (!st) {
        if (st.error().code == VIEW_PENDING) return Line();
        return st.error();
    }
    if (!*st) return Line();
    ViewMapping m;
    m.base = &parentBase;
    m.n = pf.n, m.u = pf.u, m.r = pf.r;
    const dimdetail::Ctx c{m, **st, models.kernel()};
    const Error lost = Error("DRAWING_SECTION_BIND_LOST").with("id", v.id());
    const Point2 s1(v.line()[0][0], v.line()[0][1]), s2(v.line()[1][0], v.line()[1][1]);
    if (b.contains("axis")) {
        auto g = dimdetail::refGeom(c, doc::DimensionRef{"axis", b["axis"].get<std::string>(), 0, {}});
        if (!g || g->kind != dimdetail::RefGeom::Kind::Segment) return lost;
        const Point2 dir = (g->b - g->a).normalized();
        const double e = SECTION_BIND_OVERSHOOT_MM / parentScale;
        std::array<Point2, 2> l{Point2(g->a - e * dir), Point2(g->b + e * dir)};
        if ((l[1] - l[0]).dot(s2 - s1) < 0) std::swap(l[0], l[1]);
        return Line(l);
    }
    std::vector<std::pair<Point2, double>> pts;
    const Json points = b.value("points", Json::array());
    for (const auto& p : points) {
        const double t = p.value("t", 0.0);
        const auto X = sectionBindTarget(c, p, Point2(s1 + t * (s2 - s1)));
        if (!X) return lost;
        pts.push_back({*X, t});
    }
    if (pts.size() == 1) {
        const Point2 delta = pts[0].first - (s1 + pts[0].second * (s2 - s1));
        return Line(std::array<Point2, 2>{Point2(s1 + delta), Point2(s2 + delta)});
    }
    if (pts.size() != 2) return lost;
    const auto& [X1, t1] = pts[0];
    const auto& [X2, t2] = pts[1];
    if (std::abs(t2 - t1) < 1e-9 || (X2 - X1).norm() < DRAWING_MIN_LINE) return lost;
    auto P = [&](double t) { return Point2(X1 + (t - t1) / (t2 - t1) * (X2 - X1)); };
    return Line(std::array<Point2, 2>{P(0), P(1)});
}

Result<std::optional<Point2>> boundDetailCenter(const doc::DrawingView& v, const doc::DrawingView& parentBase, const Frame& pf,
                                                const ModelProvider& models) {
    auto st = viewModel(models, parentBase);
    if (!st) {
        if (st.error().code == VIEW_PENDING) return std::optional<Point2>();
        return st.error();
    }
    if (!*st) return std::optional<Point2>();
    ViewMapping m;
    m.base = &parentBase;
    m.n = pf.n, m.u = pf.u, m.r = pf.r;
    const dimdetail::Ctx c{m, **st, models.kernel()};
    const Error lost = Error("DRAWING_DETAIL_BIND_LOST").with("id", v.id());
    const Json& p = *v.centerBind();
    Result<dimdetail::RefGeom> g = lost;
    if (p.contains("vertex")) g = dimdetail::refGeom(c, doc::DimensionRef{"vertex", p["vertex"].get<std::string>(), 0, {}});
    else if (p.contains("center")) g = dimdetail::refGeom(c, doc::DimensionRef{"center", p["center"].get<std::string>(), 0, {}});
    else if (p.contains("mid")) g = dimdetail::refGeom(c, doc::DimensionRef{"edge", p["mid"].get<std::string>(), 0, {}});
    else if (p.contains("edge")) g = dimdetail::refGeom(c, doc::DimensionRef{"edge", p["edge"].get<std::string>(), 0, {}});
    if (!g) return lost;
    if (g->kind == dimdetail::RefGeom::Kind::Point) return std::optional<Point2>(g->a);
    if (g->kind == dimdetail::RefGeom::Kind::Segment) {
        const double at = p.contains("mid") ? 0.5 : p.value("at", 0.5);
        return std::optional<Point2>(Point2(g->a + at * (g->b - g->a)));
    }
    if (g->kind == dimdetail::RefGeom::Kind::Circle || g->kind == dimdetail::RefGeom::Kind::Arc)
        return std::optional<Point2>(g->center);
    return lost;
}

bool steppedPathOk(const std::vector<Point2>& path, const Point2& d) {
    if (path.size() < 3) return false;
    bool prevCutting = false;
    for (size_t i = 0; i + 1 < path.size(); ++i) {
        const Point2 e = path[i + 1] - path[i];
        const double len = e.norm();
        if (len < DRAWING_MIN_LINE) return false;
        const double c = e.dot(d) / len;
        const bool cutting = std::abs(c - 1) <= SECTION_STEP_TOL, transition = std::abs(c) <= SECTION_STEP_TOL;
        if (!cutting && !transition) return false;
        if (i == 0 ? !cutting : cutting == prevCutting) return false;
        prevCutting = cutting;
    }
    return prevCutting;
}

struct Resolved {
    const doc::DrawingView* base = nullptr;
    Frame frame;
    Point2 pos{0, 0};
    double scale = 1;
    std::optional<Cut> cut;
    std::optional<Point2> center;
    double radius = 0;
    std::optional<SectionLine> line;
    bool bindLost = false;
    std::optional<Point2> auxAt;
    Point2 auxDir{0, -1};
    double auxTurn = 0;
};

std::optional<std::pair<Point3, Point3>> edgeEnds(const regen::PartState& st, const kernel::Kernel& k, const std::string& name, bool& notLine) {
    notLine = false;
    struct Fr {
        Vec3 n, u, r;
    };
    const Fr frames[3] = {{Vec3::UnitZ(), Vec3::UnitY(), Vec3::UnitX()}, {Vec3::UnitX(), Vec3::UnitZ(), Vec3::UnitY()},
                          {Vec3::UnitY(), Vec3::UnitX(), Vec3::UnitZ()}};
    std::optional<Point3> A, B;
    std::array<std::optional<double>, 3> a, b;
    std::optional<Point3> point;
    for (const auto& fr : frames) {
        ViewMapping m;
        m.n = fr.n, m.u = fr.u, m.r = fr.r;
        const dimdetail::Ctx c{m, st, k};
        auto g = dimdetail::refGeom(c, doc::DimensionRef{"edge", name, 0, {}});
        if (!g) {
            if (g.error().code == "DRAWING_DIM_REF_LOST" || g.error().code == "DRAWING_DIM_REF_AMBIGUOUS") return std::nullopt;
            continue;
        }
        if (g->kind == dimdetail::RefGeom::Kind::Point) continue;
        if (g->kind != dimdetail::RefGeom::Kind::Segment) {
            notLine = true;
            return std::nullopt;
        }
        const int ir = fr.r.x() ? 0 : fr.r.y() ? 1 : 2, iu = fr.u.x() ? 0 : fr.u.y() ? 1 : 2;
        Point2 ga = g->a, gb = g->b;
        auto known = [&](int i, double va, double vb) {
            if (!a[size_t(i)] || !b[size_t(i)]) return 0;
            const double d1 = std::abs(*a[size_t(i)] - va) + std::abs(*b[size_t(i)] - vb), d2 = std::abs(*a[size_t(i)] - vb) + std::abs(*b[size_t(i)] - va);
            return d2 + 1e-9 < d1 ? -1 : 1;
        };
        int o = known(ir, ga.x(), gb.x());
        if (o == 0) o = known(iu, ga.y(), gb.y());
        if (o < 0) std::swap(ga, gb);
        a[size_t(ir)] = ga.x(), b[size_t(ir)] = gb.x();
        a[size_t(iu)] = ga.y(), b[size_t(iu)] = gb.y();
    }
    for (int i = 0; i < 3; ++i)
        if (!a[size_t(i)] || !b[size_t(i)]) return std::nullopt;
    A = Point3(*a[0], *a[1], *a[2]);
    B = Point3(*b[0], *b[1], *b[2]);
    if ((*B - *A).norm() < DRAWING_MIN_LINE) return std::nullopt;
    return std::make_pair(*A, *B);
}

Result<std::optional<std::vector<Point2>>> boundSectionPath(const doc::DrawingView& v, const doc::DrawingView& parentBase, const Frame& pf,
                                                            const ModelProvider& models) {
    using Path = std::optional<std::vector<Point2>>;
    auto st = viewModel(models, parentBase);
    if (!st) {
        if (st.error().code == VIEW_PENDING) return Path();
        return st.error();
    }
    if (!*st) return Path();
    ViewMapping m;
    m.base = &parentBase;
    m.n = pf.n, m.u = pf.u, m.r = pf.r;
    const dimdetail::Ctx c{m, **st, models.kernel()};
    const Error lost = Error("DRAWING_SECTION_BIND_LOST").with("id", v.id());
    const Json& pb = *v.pathBind();
    const size_t n = v.path().size();
    std::vector<Point2> P;
    for (const auto& q : v.path()) P.emplace_back(q[0], q[1]);
    std::vector<std::optional<Point2>> T(n);
    for (size_t i = 0; i < n && i < pb.size(); ++i) {
        if (pb[i].is_null()) continue;
        T[i] = sectionBindTarget(c, pb[i], P[i]);
        if (!T[i]) return lost;
    }
    const Point2 e1 = P[1] - P[0];
    if (!(e1.norm() >= DRAWING_MIN_LINE)) return Path(P);
    const Point2 d = e1.normalized();
    const Point2 e2 = P[2] - P[1];
    const bool along = e2.norm() > 0 && std::abs(e2.normalized().dot(d) - 1) <= SECTION_STEP_TOL;
    if (n == 3 && !along) {
        for (size_t i = 0; i < n; ++i)
            if (T[i]) P[i] = *T[i];
        return Path(P);
    }
    const Point2 sp(d.y(), -d.x());
    std::vector<size_t> tg(n, 0), og(n, 0);
    size_t tN = 1, oN = 1;
    for (size_t j = 0; j + 1 < n; ++j) {
        if (j % 2 == 0) tg[j + 1] = tN++, og[j + 1] = og[j];
        else tg[j + 1] = tg[j], og[j + 1] = oN++;
    }
    std::vector<double> tSum(tN, 0), oSum(oN, 0);
    std::vector<int> tCnt(tN, 0), oCnt(oN, 0);
    for (size_t i = 0; i < n; ++i) {
        if (!T[i]) continue;
        const Json& b = pb[i];
        const bool coords = b.contains("x") || b.contains("y");
        bool byT = !coords, byO = !coords;
        for (int k = 0; k < 2 && coords; ++k) {
            if (!b.contains(k == 0 ? "x" : "y")) continue;
            const Point2 e = k == 0 ? Point2(1, 0) : Point2(0, 1);
            if (std::abs(e.dot(d)) >= 1 - SECTION_STEP_TOL) byT = true;
            else if (std::abs(e.dot(sp)) >= 1 - SECTION_STEP_TOL) byO = true;
        }
        if (byT) tSum[tg[i]] += T[i]->dot(d), ++tCnt[tg[i]];
        if (byO) oSum[og[i]] += T[i]->dot(sp), ++oCnt[og[i]];
    }
    std::vector<double> tStored(tN, 0), oStored(oN, 0);
    std::vector<bool> tSeen(tN, false), oSeen(oN, false);
    for (size_t i = 0; i < n; ++i) {
        if (!tSeen[tg[i]]) tStored[tg[i]] = P[i].dot(d), tSeen[tg[i]] = true;
        if (!oSeen[og[i]]) oStored[og[i]] = P[i].dot(sp), oSeen[og[i]] = true;
    }
    auto shifts = [](const std::vector<double>& sum, const std::vector<int>& cnt, const std::vector<double>& stored) {
        const size_t m = sum.size();
        std::vector<double> own(m, 0.0), out(m, 0.0);
        for (size_t g = 0; g < m; ++g)
            if (cnt[g]) own[g] = sum[g] / cnt[g] - stored[g];
        for (size_t g = 0; g < m; ++g) {
            if (cnt[g]) {
                out[g] = own[g];
                continue;
            }
            bool found = false;
            for (size_t k = g; k-- > 0 && !found;)
                if (cnt[k]) out[g] = own[k], found = true;
            for (size_t k = g + 1; k < m && !found; ++k)
                if (cnt[k]) out[g] = own[k], found = true;
        }
        return out;
    };
    const auto tShift = shifts(tSum, tCnt, tStored), oShift = shifts(oSum, oCnt, oStored);
    std::vector<Point2> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = (tStored[tg[i]] + tShift[tg[i]]) * d + (oStored[og[i]] + oShift[og[i]]) * sp;
    return Path(out);
}

std::optional<SectionLine> effectiveSectionLine(const doc::DrawingView& v, const doc::DrawingView* parentBase, const Frame& pf,
                                                double parentScale, const ModelProvider* models, bool& lost) {
    lost = false;
    if (!v.lineBind() || !models || !parentBase || v.path().size() >= 3) return sectionLine(v);
    auto bl = boundSectionLine(v, *parentBase, pf, parentScale, *models);
    if (!bl) {
        lost = true;
        return sectionLine(v);
    }
    if (!*bl) return sectionLine(v);
    doc::DrawingView w = v;
    w.line() = {{{(**bl)[0].x(), (**bl)[0].y()}, {(**bl)[1].x(), (**bl)[1].y()}}};
    return sectionLine(w);
}

Result<Resolved> resolve(const doc::Sheet& sheet, const std::string& id, double sheetScale, std::vector<std::string>& chain,
                         const ModelProvider* models) {
    const int vi = sheet.viewIndex(id);
    if (vi < 0) return Error("DRAWING_VIEW_PARENT_NOT_FOUND").with("id", id);
    const doc::DrawingView& v = sheet.views()[size_t(vi)];
    if (const auto at = std::find(chain.begin(), chain.end(), id); at != chain.end())
        return Error("DRAWING_VIEW_CYCLE").with("ids", std::vector<std::string>(at, chain.end()));
    chain.push_back(id);
    const auto own = v.scale() ? doc::scaleValue(*v.scale()) : std::nullopt;
    if (v.kind() == "base") {
        auto f = baseFrame(v.orientation());
        if (v.orientation() == "plane" && v.normal() && v.up()) {
            const Vec3 n((*v.normal())[0], (*v.normal())[1], (*v.normal())[2]), u((*v.up())[0], (*v.up())[1], (*v.up())[2]);
            f = Frame{n, u, u.cross(n)};
        }
        if (!f) return Error("API_INVALID_DEFINITION").with("detail", std::string("orientation"));
        Resolved r;
        r.base = &v;
        r.frame = *f;
        r.pos = Point2(v.position()[0], v.position()[1]);
        r.scale = own.value_or(sheetScale);
        return r;
    }
    auto p = resolve(sheet, v.parent(), sheetScale, chain, models);
    if (!p) return p.error();
    Resolved r = *p;
    r.line.reset();
    r.bindLost = false;
    r.auxAt.reset();
    r.scale = own.value_or(p->scale);
    if (v.kind() == "projected") {
        const auto f = projectedFrame(p->frame, v.direction());
        if (!f) return Error("API_INVALID_DEFINITION").with("detail", std::string("direction"));
        r.frame = *f;
        const bool vertical = v.direction() == "top" || v.direction() == "bottom";
        r.pos = vertical ? Point2(p->pos.x(), v.position()[1]) : Point2(v.position()[0], p->pos.y());
        r.cut.reset();
        r.center.reset();
        return r;
    }
    r.pos = Point2(v.position()[0], v.position()[1]);
    if (v.kind() == "section") {
        doc::DrawingView eff;
        const doc::DrawingView* sv = &v;
        bool pathLost = false;
        if (v.path().size() >= 3 && v.pathBind() && models && p->base) {
            auto bp = boundSectionPath(v, *p->base, p->frame, *models);
            if (!bp) {
                pathLost = true;
            } else if (*bp) {
                eff = v;
                for (size_t i = 0; i < eff.path().size() && i < (*bp)->size(); ++i) eff.path()[i] = {(**bp)[i].x(), (**bp)[i].y()};
                eff.line() = {eff.path()[0], eff.path()[1]};
                sv = &eff;
            }
        }
        const auto sl = effectiveSectionLine(*sv, p->base, p->frame, p->scale, models, r.bindLost);
        r.bindLost = r.bindLost || pathLost;
        if (!sl) return Error("DRAWING_SECTION_LINE_DEGENERATE").with("id", v.id());
        r.line = sl;
        const Frame& pf = p->frame;
        const Vec3 D = sl->d.x() * pf.r + sl->d.y() * pf.u, S = sl->s.x() * pf.r + sl->s.y() * pf.u;
        Frame f;
        f.n = -S;
        if (std::abs(sl->d.x()) >= std::abs(sl->d.y())) {
            f.r = (sl->d.x() >= 0 ? 1.0 : -1.0) * D;
            f.u = f.n.cross(f.r);
        } else {
            f.u = (sl->d.y() >= 0 ? 1.0 : -1.0) * D;
            f.r = f.u.cross(f.n);
        }
        if ((v.noRotate() || v.superimposed()) && v.path().size() < 3) {
            const Vec3 E = D.cross(pf.n).dot(f.n) > 0 ? Vec3(pf.n) : Vec3(-pf.n);
            const Point2 d = sl->d.normalized();
            f.r = d.x() * D - d.y() * E;
            f.u = d.y() * D + d.x() * E;
        }
        r.frame = f;
        r.cut = Cut{Point3(sl->p1.x() * pf.r + sl->p1.y() * pf.u), f.n, v.sectionOnly() || v.superimposed()};
        r.cut->parent = pf;
        r.cut->d = sl->d;
        r.cut->s = sl->s;
        if (sv->path().size() >= 3) {
            for (const auto& q : sv->path()) r.cut->path.emplace_back(q[0], q[1]);
            const Point2 e1 = r.cut->path.size() == 3 ? Point2(r.cut->path[2] - r.cut->path[1]) : Point2(0, 0);
            const bool along = e1.norm() > 0 && std::abs(e1.normalized().dot(sl->d) - 1) <= SECTION_STEP_TOL;
            if (r.cut->path.size() == 3 && !along) {
                if (e1.norm() < DRAWING_MIN_LINE || e1.normalized().dot(sl->d) <= -1 + SECTION_STEP_TOL)
                    return Error("DRAWING_SECTION_PATH_BAD").with("id", v.id());
                r.cut->broken = true;
                r.cut->d1 = e1.normalized();
                const double side = sl->s.dot(Point2(sl->d.y(), -sl->d.x())) > 0 ? 1.0 : -1.0;
                r.cut->s1 = side * Point2(r.cut->d1.y(), -r.cut->d1.x());
            } else if (!steppedPathOk(r.cut->path, sl->d)) {
                return Error("DRAWING_SECTION_PATH_BAD").with("id", v.id());
            }
        } else {
            r.cut->path = {sl->p1, sl->p2};
        }
        r.center.reset();
        return r;
    }
    if (v.kind() == "auxiliary") {
        if (!models || !p->base) return Error(VIEW_PENDING);
        if (v.face().empty() == v.edge().empty())
            return Error("DRAWING_AUX_BAD_REF").with("id", v.id()).with("ref", v.face().empty() ? v.edge() : v.face());
        auto st = viewModel(*models, *p->base);
        if (!st) return st.error();
        if (!*st) return Error(VIEW_PENDING);
        Vec3 N;
        Point3 F;
        const std::string ref = v.face().empty() ? v.edge() : v.face();
        if (!v.face().empty()) {
            const auto af = detail::resolveAnnotationFace(models->kernel(), **st, v.face());
            if (!af) return Error("DRAWING_AUX_REF_LOST").with("id", v.id()).with("ref", ref);
            if (af->surface.kind != kernel::SurfaceInfo::Kind::Plane) return Error("DRAWING_AUX_BAD_REF").with("id", v.id()).with("ref", ref);
            N = af->normal.normalized();
            F = af->anchor;
        } else {
            bool notLine = false;
            const auto e = edgeEnds(**st, models->kernel(), v.edge(), notLine);
            if (!e) return Error(notLine ? "DRAWING_AUX_BAD_REF" : "DRAWING_AUX_REF_LOST").with("id", v.id()).with("ref", ref);
            N = -(e->second - e->first).normalized();
            F = (e->first + e->second) / 2;
        }
        const Frame& pf = p->frame;
        Point2 t(-N.dot(pf.r), -N.dot(pf.u));
        if (t.norm() < AUX_MIN_DIR) return Error("DRAWING_AUX_DIRECTION").with("id", v.id());
        t.normalize();
        const Eigen::Quaterniond R = Eigen::Quaterniond::FromTwoVectors(pf.n, N);
        Frame f{N, R * pf.u, R * pf.r};
        if (v.rotated()) {
            const double a = std::atan2(t.y(), t.x()), q = std::numbers::pi / 2;
            const double delta = a - std::round(a / q) * q;
            const Eigen::AngleAxisd rot(delta, f.n);
            f.u = rot * f.u;
            f.r = rot * f.r;
            r.auxTurn = delta;
        }
        r.frame = f;
        r.cut.reset();
        r.center.reset();
        r.auxAt = Point2(F.dot(pf.r), F.dot(pf.u));
        r.auxDir = t;
        if (!v.rotated() && !v.freePlace()) r.pos = p->pos + (r.pos - p->pos).dot(t) * t;
        return r;
    }
    if (v.kind() == "detail") {
        r.center = Point2(v.center()[0], v.center()[1]);
        if (v.centerBind() && models && p->base) {
            auto bc = boundDetailCenter(v, *p->base, p->frame, *models);
            if (!bc) r.bindLost = true;
            else if (*bc) r.center = **bc;
        }
        r.radius = v.radius();
        return r;
    }
    return Error("API_INVALID_DEFINITION").with("detail", std::string("kind"));
}

Result<Resolved> resolve(const doc::Sheet& sheet, const std::string& id, double sheetScale, const ModelProvider* models = nullptr) {
    std::vector<std::string> chain;
    return resolve(sheet, id, sheetScale, chain, models);
}

std::vector<Point2> curveSamples(const kernel::ViewCurve& c) {
    std::vector<Point2> out;
    switch (c.kind) {
        case kernel::ViewCurve::Kind::Line:
            for (int i = 0; i <= 4; ++i) out.push_back(c.p1 + (c.p2 - c.p1) * (i / 4.0));
            break;
        case kernel::ViewCurve::Kind::Circle:
            for (int i = 0; i < 4; ++i) out.push_back(c.center + c.radius * Point2(std::cos(i * std::numbers::pi / 2), std::sin(i * std::numbers::pi / 2)));
            break;
        case kernel::ViewCurve::Kind::Arc:
            for (int i = 0; i <= 4; ++i) {
                const double a = c.start + (c.end - c.start) * (i / 4.0);
                out.push_back(c.center + c.radius * Point2(std::cos(a), std::sin(a)));
            }
            break;
        case kernel::ViewCurve::Kind::Polyline:
            if (!c.points.empty())
                for (int i = 0; i <= 4; ++i) out.push_back(c.points[size_t(std::lround(i / 4.0 * double(c.points.size() - 1)))]);
            break;
    }
    return out;
}

double curveDistance(const kernel::ViewCurve& c, const Point2& p) {
    auto seg = [&](const Point2& a, const Point2& b) {
        const Point2 d = b - a;
        const double l2 = d.squaredNorm();
        const double t = l2 > 0 ? std::clamp((p - a).dot(d) / l2, 0.0, 1.0) : 0.0;
        return (a + t * d - p).norm();
    };
    switch (c.kind) {
        case kernel::ViewCurve::Kind::Line: return seg(c.p1, c.p2);
        case kernel::ViewCurve::Kind::Circle: return std::abs((p - c.center).norm() - c.radius);
        case kernel::ViewCurve::Kind::Arc: {
            double a = std::atan2(p.y() - c.center.y(), p.x() - c.center.x());
            while (a < c.start) a += 2 * std::numbers::pi;
            if (a <= c.end) return std::abs((p - c.center).norm() - c.radius);
            const Point2 e0 = c.center + c.radius * Point2(std::cos(c.start), std::sin(c.start));
            const Point2 e1 = c.center + c.radius * Point2(std::cos(c.end), std::sin(c.end));
            return std::min((p - e0).norm(), (p - e1).norm());
        }
        case kernel::ViewCurve::Kind::Polyline: {
            double best = 1e300;
            for (size_t i = 0; i + 1 < c.points.size(); ++i) best = std::min(best, seg(c.points[i], c.points[i + 1]));
            if (c.points.size() == 1) best = (c.points[0] - p).norm();
            return best;
        }
    }
    return 1e300;
}

bool curveOnProjection(const kernel::ViewCurve& c, const kernel::HlrProjection& pr, double tol) {
    for (const Point2& q : curveSamples(c)) {
        bool on = false;
        for (const auto* set : {&pr.visible, &pr.hidden, &pr.visibleSmooth, &pr.hiddenSmooth}) {
            for (const auto& o : *set)
                if (curveDistance(o, q) <= tol) {
                    on = true;
                    break;
                }
            if (on) break;
        }
        if (!on) return false;
    }
    return true;
}

Primitive curvePrimitive(const kernel::ViewCurve& c, const detail::ToSheet& toSheet, double k, LineType lt, Weight w, const std::string& role) {
    Primitive p;
    p.lineType = lt;
    p.weight = w;
    p.role = role;
    switch (c.kind) {
        case kernel::ViewCurve::Kind::Line:
            p.kind = PrimitiveKind::Line;
            p.points = {toSheet(c.p1), toSheet(c.p2)};
            break;
        case kernel::ViewCurve::Kind::Circle:
            p.kind = PrimitiveKind::Circle;
            p.center = toSheet(c.center);
            p.radius = k * c.radius;
            break;
        case kernel::ViewCurve::Kind::Arc:
            p.kind = PrimitiveKind::Arc;
            p.center = toSheet(c.center);
            p.radius = k * c.radius;
            p.start = c.start;
            p.end = c.end;
            break;
        case kernel::ViewCurve::Kind::Polyline:
            p.kind = PrimitiveKind::Polyline;
            for (const auto& q : c.points) p.points.push_back(toSheet(q));
            break;
    }
    return p;
}

void appendSectionEnd(const Point2& P, const Point2& o, const Point2& s, const Point2& d, const std::string& letter, const std::string& role,
                      std::vector<Primitive>& out) {
    const double h = DESIGNATION_TEXT_MM;
    const Point2 E = P + SECTION_STROKE_MM * o;
    out.push_back(makeLine(P, E, LineType::Solid, Weight::Thick, role));
    const Point2 B = E - SECTION_ARROW_OFFSET_MM * o, T = B + SECTION_ARROW_LEN_MM * s;
    out.push_back(makeLine(B, T, LineType::Solid, Weight::Thin, role));
    Primitive head;
    head.kind = PrimitiveKind::Polyline;
    head.closed = true;
    head.points = {T, T - VIEW_ARROW_HEAD_LEN_MM * s + VIEW_ARROW_HEAD_HALF_MM * d, T - VIEW_ARROW_HEAD_LEN_MM * s - VIEW_ARROW_HEAD_HALF_MM * d};
    head.filled = true;
    head.role = role;
    out.push_back(std::move(head));
    if (!letter.empty())
        out.push_back(makeText(B + (SECTION_ARROW_OFFSET_MM + 0.6 * h) * o + 0.5 * SECTION_ARROW_LEN_MM * s, letter, h, "center middle", role));
}

std::string angleText(double rad, char sep) {
    const double deg = std::round(rad * 180 / std::numbers::pi * 10) / 10;
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", deg);
    std::string t = buf;
    if (t.size() > 2 && t.compare(t.size() - 2, 2, ".0") == 0) t.resize(t.size() - 2);
    for (auto& ch : t)
        if (ch == '.') ch = sep;
    return t + "\xC2\xB0";
}

void appendSectionLine(const SectionLine& sl, const ViewPlacement& parent, const std::string& letter, const std::string& role,
                       std::vector<Primitive>& out) {
    appendSectionEnd(parent.toSheet(sl.p1), -sl.d, sl.s, sl.d, letter, role, out);
    appendSectionEnd(parent.toSheet(sl.p2), sl.d, sl.s, sl.d, letter, role, out);
}

void appendDetailMark(const doc::DrawingView& v, const Point2& center, const ViewPlacement& parent, const std::string& letter,
                      const std::string& role, std::vector<Primitive>& out) {
    const Point2 Cp = parent.toSheet(center);
    const double R = v.radius() * parent.scale, h = DESIGNATION_TEXT_MM;
    Primitive c;
    c.kind = PrimitiveKind::Circle;
    c.center = Cp;
    c.radius = R;
    c.role = role;
    out.push_back(std::move(c));
    const Point2 dir45(std::sqrt(0.5), std::sqrt(0.5));
    const Point2 Q0 = Cp + R * dir45, Q1 = Q0 + DETAIL_LEADER_MM * dir45;
    out.push_back(makeLine(Q0, Q1, LineType::Solid, Weight::Thin, role));
    const double wd = textWidthOrEstimate(letter, h);
    out.push_back(makeLine(Q1, Q1 + Point2(wd + 2, 0), LineType::Solid, Weight::Thin, role));
    out.push_back(makeText(Q1 + Point2(1, 1), letter, h, "left bottom", role));
}

}

const doc::Document* viewModelDocument(const doc::Document& d, const doc::DrawingView& base, const ModelProvider* models) {
    if (base.refFile().empty()) return &d;
    return models ? models->linkedDocument(base.refFile()) : nullptr;
}

std::vector<std::string> contract::contextViews(const doc::Sheet& sheet, const std::vector<std::string>& selectedViews, const std::string& object) {
    std::vector<std::string> out;
    for (const auto& v : selectedViews)
        if (sheet.viewIndex(v) >= 0 && std::find(out.begin(), out.end(), v) == out.end()) out.push_back(v);
    if (!out.empty() || object.empty()) return out;
    std::string view;
    for (const auto& x : sheet.dimensions())
        if (x.id == object) view = x.view;
    for (const auto& x : sheet.marks())
        if (x.id == object) view = x.view;
    for (const auto& x : sheet.constructions())
        if (x.id == object) view = x.view;
    if (!view.empty() && sheet.viewIndex(view) >= 0) out.push_back(view);
    return out;
}

const doc::Element* contract::viewModelElement(const doc::Document& d, const doc::DrawingView& base, const ModelProvider* models) {
    const doc::Document* D = viewModelDocument(d, base, models);
    const int ei = D ? D->elementIndex(base.refElement()) : -1;
    return ei < 0 ? nullptr : &D->elements()[size_t(ei)];
}

Result<std::vector<kernel::PlacedShape>> ModelProvider::modelBodies(const std::string& file, const std::string& element) const {
    auto st = model(file, element);
    if (!st) return st.error();
    std::vector<kernel::PlacedShape> out;
    if (*st)
        for (const auto& b : (*st)->bodies) out.push_back({b.shape, {}});
    return out;
}

Result<std::shared_ptr<const kernel::HlrProjection>> ModelProvider::projection(const std::vector<kernel::PlacedShape>& bodies,
                                                                              const kernel::ViewDirection& view,
                                                                              const kernel::HlrParams& params) const {
    auto r = kernel::projection(kernel()).hiddenLineProjection(bodies, view, params);
    if (!r) return r.error();
    return std::make_shared<const kernel::HlrProjection>(std::move(*r));
}

Result<regen::StatePtr> viewModel(const ModelProvider& models, const doc::DrawingView& base) {
    auto st = models.model(base.refFile(), regen::viewModelKeyElement(base));
    if (!st || !base.flat()) return st;
    regen::StatePtr flat = regen::flatState(models.kernel(), *st);
    if (!flat) {
        Error e("DRAWING_VIEW_NOT_SHEET_METAL");
        e.with("element", base.refElement());
        if (!base.refFile().empty()) e.with("file", base.refFile());
        return e;
    }
    return flat;
}

Result<std::vector<kernel::PlacedShape>> viewModelBodies(const ModelProvider& models, const doc::DrawingView& base,
                                                         const std::optional<std::vector<std::string>>& sections) {
    if (!base.flat()) {
        const std::string element = regen::viewModelKeyElement(base);
        auto cut = models.modelBodies(base.refFile(), regen::drawingSectionsElement(element, sections));
        return cut ? cut : models.modelBodies(base.refFile(), element);
    }
    auto st = viewModel(models, base);
    if (!st) return st.error();
    std::vector<kernel::PlacedShape> out;
    for (const auto& b : (*st)->bodies) out.push_back({b.shape, {}});
    return out;
}

bool viewShows(const doc::DrawingView& base, ViewObject what) {
    switch (what) {
    case ViewObject::Balloon: return true;
    case ViewObject::Annotation: return !base.flat();
    case ViewObject::Weld:
    case ViewObject::ModelDimension: return !base.flat() && !base.exploded();
    }
    return false;
}

Result<regen::StatePtr> viewModelState(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider& models) {
    const auto t = viewTriad(sheet, viewId);
    if (!t) return t.error();
    if (!t->base->flat()) {
        const std::string element = regen::viewModelKeyElement(*t->base);
        auto cut = models.model(t->base->refFile(), regen::drawingSectionsElement(element, doc::viewSectionsList(sheet, viewId)));
        if (cut && *cut) return cut;
    }
    return viewModel(models, *t->base);
}

Result<std::vector<kernel::PlacedShape>> wholeModelBodies(const ModelProvider& models, const doc::DrawingView& base) {
    if (!base.flat()) return models.modelBodies(base.refFile(), regen::viewModelKeyElement(base));
    return viewModelBodies(models, base, std::nullopt);
}

std::optional<Point2> contract::effectiveViewPosition(const doc::Sheet& sheet, const std::string& viewId) {
    if (sheet.viewIndex(viewId) < 0) return std::nullopt;
    auto r = resolve(sheet, viewId, 1.0);
    if (!r) return std::nullopt;
    return r->pos;
}

std::optional<Point2> detailViewCenter(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider& models) {
    if (sheet.viewIndex(viewId) < 0) return std::nullopt;
    auto r = resolve(sheet, viewId, doc::scaleValue(sheet.scale()).value_or(1.0), &models);
    if (!r || !r->center) return std::nullopt;
    return r->center;
}

std::optional<ViewPose> contract::viewPose(const doc::Sheet& sheet, const std::string& viewId) {
    if (sheet.viewIndex(viewId) < 0) return std::nullopt;
    auto r = resolve(sheet, viewId, doc::scaleValue(sheet.scale()).value_or(1.0));
    if (!r) return std::nullopt;
    return ViewPose{r->pos, r->scale, r->center};
}

namespace {

bool simplePolygon(const std::vector<Point2>& pts) {
    const size_t n = pts.size();
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j) {
            if (j == i + 1 || (i == 0 && j == n - 1)) continue;
            if (geom2::segmentsCross(pts[i], pts[(i + 1) % n], pts[j], pts[(j + 1) % n])) return false;
        }
    return true;
}

void clipToBand(const Primitive& p, int axis, double from, double to, std::vector<Primitive>& out) {
    auto inside = [&](double c) { return c > from + 1e-12 && c < to - 1e-12; };
    auto segPieces = [&](const Point2& a, const Point2& b) {
        std::vector<std::pair<Point2, Point2>> r;
        const double ca = a[axis], cb = b[axis];
        std::vector<double> ts{0.0, 1.0};
        for (double c : {from, to})
            if ((ca - c) * (cb - c) < 0) ts.push_back((c - ca) / (cb - ca));
        std::sort(ts.begin(), ts.end());
        for (size_t i = 0; i + 1 < ts.size(); ++i) {
            if (ts[i + 1] - ts[i] <= 1e-12) continue;
            const Point2 m = a + 0.5 * (ts[i] + ts[i + 1]) * (b - a);
            if (inside(m[axis])) continue;
            r.emplace_back(Point2(a + ts[i] * (b - a)), Point2(a + ts[i + 1] * (b - a)));
        }
        return r;
    };
    switch (p.kind) {
        case PrimitiveKind::Line: {
            for (const auto& [a, b] : segPieces(p.points[0], p.points[1])) {
                Primitive q = p;
                q.points = {a, b};
                out.push_back(std::move(q));
            }
            return;
        }
        case PrimitiveKind::Polyline: {
            const size_t n = p.points.size();
            if (n < 2) return;
            bool cut = false;
            for (const auto& q : p.points) cut = cut || inside(q[axis]) || false;
            const size_t segs = p.closed ? n : n - 1;
            for (size_t i = 0; i < segs && !cut; ++i) {
                const auto pc = segPieces(p.points[i], p.points[(i + 1) % n]);
                cut = pc.size() != 1 || (pc[0].first - p.points[i]).norm() > 1e-12 || (pc[0].second - p.points[(i + 1) % n]).norm() > 1e-12;
            }
            if (!cut) {
                out.push_back(p);
                return;
            }
            Primitive cur = p;
            cur.closed = false;
            cur.points.clear();
            auto flush = [&] {
                if (cur.points.size() >= 2) out.push_back(cur);
                cur.points.clear();
            };
            for (size_t i = 0; i < segs; ++i)
                for (const auto& [a, b] : segPieces(p.points[i], p.points[(i + 1) % n])) {
                    if (cur.points.empty() || (cur.points.back() - a).norm() > 1e-9) {
                        flush();
                        cur.points.push_back(a);
                    }
                    cur.points.push_back(b);
                }
            flush();
            return;
        }
        case PrimitiveKind::Circle:
        case PrimitiveKind::Arc: {
            const bool circle = p.kind == PrimitiveKind::Circle;
            const double s0 = circle ? 0.0 : p.start;
            double e0 = circle ? 2 * std::numbers::pi : p.end;
            while (e0 <= s0) e0 += 2 * std::numbers::pi;
            auto coord = [&](double t) { return p.center[axis] + p.radius * (axis == 0 ? std::cos(t) : std::sin(t)); };
            std::vector<double> ts{s0, e0};
            for (double c : {from, to}) {
                const double v = (c - p.center[axis]) / p.radius;
                if (std::abs(v) >= 1) continue;
                const double base = axis == 0 ? std::acos(v) : std::asin(v);
                for (double t0 : {base, (axis == 0 ? -base : std::numbers::pi - base)})
                    for (int w = -2; w <= 3; ++w) {
                        const double t = t0 + 2 * std::numbers::pi * w;
                        if (t > s0 && t < e0) ts.push_back(t);
                    }
            }
            std::sort(ts.begin(), ts.end());
            if (ts.size() == 2 && !inside(coord(0.5 * (s0 + e0)))) {
                out.push_back(p);
                return;
            }
            for (size_t i = 0; i + 1 < ts.size(); ++i) {
                if (ts[i + 1] - ts[i] <= 1e-12 || inside(coord(0.5 * (ts[i] + ts[i + 1])))) continue;
                Primitive q = p;
                q.kind = PrimitiveKind::Arc;
                q.start = ts[i];
                q.end = ts[i + 1];
                out.push_back(std::move(q));
            }
            return;
        }
        case PrimitiveKind::Text:
            if (!inside(p.position[axis])) out.push_back(p);
            return;
        default: out.push_back(p); return;
    }
}

Point2 pieceSample(const Primitive& p) {
    switch (p.kind) {
        case PrimitiveKind::Line: return (p.points[0] + p.points[1]) / 2;
        case PrimitiveKind::Polyline: return p.points.size() >= 2 ? Point2((p.points[0] + p.points[1]) / 2) : p.points.front();
        case PrimitiveKind::Arc: return p.center + p.radius * Point2(std::cos(0.5 * (p.start + p.end)), std::sin(0.5 * (p.start + p.end)));
        case PrimitiveKind::Circle: return p.center + Point2(p.radius, 0);
        case PrimitiveKind::Text: return p.position;
        default: return p.points.empty() ? p.position : p.points.front();
    }
}

void translatePrimitive(Primitive& p, const Point2& d) {
    for (auto& q : p.points) q += d;
    p.center += d;
    p.position += d;
}

std::vector<Primitive> breakPrimitives(std::vector<Primitive> prims, const std::vector<SheetBreak>& breaks, const std::string& role) {
    for (const auto& b : breaks) {
        std::vector<Primitive> next;
        for (const auto& p : prims) {
            std::vector<Primitive> pieces;
            clipToBand(p, b.axis, b.from, b.to, pieces);
            for (auto& q : pieces) {
                if (pieceSample(q)[b.axis] >= b.to - 1e-9) {
                    Point2 d(0, 0);
                    d[b.axis] = -b.shift;
                    translatePrimitive(q, d);
                }
                next.push_back(std::move(q));
            }
        }
        prims = std::move(next);
    }
    if (prims.empty()) return prims;
    const auto box = detail::primitivesBox(prims);
    for (size_t i = 0; i < breaks.size(); ++i) {
        const auto& b = breaks[i];
        Point2 e(0, 0);
        e[b.axis] = b.from;
        const double c = applyBreaks(breaks, e)[b.axis];
        const int o = 1 - b.axis;
        const bool zigzag = b.zigzag;
        const double over = zigzag ? BREAK_OVERSHOOT_MM : 0.0;
        const double lo = box.min()[o] - over, hi = box.max()[o] + over;
        for (double x : {c, c + BREAK_GAP_MM}) {
            Point2 P, Q;
            P[b.axis] = Q[b.axis] = x;
            P[o] = lo;
            Q[o] = hi;
            if (!zigzag) {
                prims.push_back(makeLine(P, Q, LineType::Wavy, Weight::Thin, role));
                continue;
            }
            const Point2 t = (Q - P).normalized(), nu(-t.y(), t.x()), M = (P + Q) / 2;
            Primitive z;
            z.kind = PrimitiveKind::Polyline;
            z.points = {P, M - 2 * t, M - t + 2.5 * nu, M + t - 2.5 * nu, M + 2 * t, Q};
            z.role = role;
            prims.push_back(std::move(z));
        }
    }
    return prims;
}

void clipToPolygon(const Primitive& p0, const std::vector<Point2>& poly, std::vector<Primitive>& out) {
    Primitive p = p0;
    if (p.kind == PrimitiveKind::Arc || p.kind == PrimitiveKind::Circle) {
        const bool circle = p.kind == PrimitiveKind::Circle;
        const double s0 = circle ? 0.0 : p.start;
        double e0 = circle ? 2 * std::numbers::pi : p.end;
        while (e0 <= s0) e0 += 2 * std::numbers::pi;
        const double step = p.radius > DRAWING_CURVE_TOL ? 2 * std::acos(1 - DRAWING_CURVE_TOL / p.radius) : std::numbers::pi / 8;
        const int n = std::max(2, int(std::ceil((e0 - s0) / std::max(step, 1e-3))));
        p.kind = PrimitiveKind::Polyline;
        p.closed = false;
        p.points.clear();
        for (int i = 0; i <= n; ++i) {
            const double a = s0 + (e0 - s0) * i / n;
            p.points.push_back(p0.center + p0.radius * Point2(std::cos(a), std::sin(a)));
        }
    }
    auto inside = [&](const Point2& q) {
        for (size_t i = 0; i < poly.size(); ++i)
            if (geom2::distToSegment(q, poly[i], poly[(i + 1) % poly.size()]) < 1e-9) return true;
        return geom2::pointInPolygon(poly, q);
    };
    auto pieces = [&](const Point2& a, const Point2& b) {
        std::vector<double> ts{0.0, 1.0};
        for (size_t i = 0; i < poly.size(); ++i) {
            const Point2 c = poly[i], d = poly[(i + 1) % poly.size()];
            const Point2 r = b - a, q = d - c;
            const double den = geom2::cross2(r, q);
            if (std::abs(den) < 1e-15) continue;
            const double t = geom2::cross2(c - a, q) / den, u = geom2::cross2(c - a, r) / den;
            if (t > 0 && t < 1 && u >= -1e-12 && u <= 1 + 1e-12) ts.push_back(t);
        }
        std::sort(ts.begin(), ts.end());
        std::vector<std::pair<Point2, Point2>> out2;
        for (size_t i = 0; i + 1 < ts.size(); ++i) {
            if (ts[i + 1] - ts[i] <= 1e-12 || !inside(a + 0.5 * (ts[i] + ts[i + 1]) * (b - a))) continue;
            out2.emplace_back(Point2(a + ts[i] * (b - a)), Point2(a + ts[i + 1] * (b - a)));
        }
        return out2;
    };
    switch (p.kind) {
        case PrimitiveKind::Line:
            for (const auto& [a, b] : pieces(p.points[0], p.points[1])) {
                Primitive q = p;
                q.points = {a, b};
                out.push_back(std::move(q));
            }
            return;
        case PrimitiveKind::Polyline: {
            const size_t n = p.points.size();
            if (n < 2) return;
            const size_t segs = p.closed ? n : n - 1;
            bool whole = true;
            for (size_t i = 0; i < segs && whole; ++i) {
                const auto pc = pieces(p.points[i], p.points[(i + 1) % n]);
                whole = pc.size() == 1 && (pc[0].first - p.points[i]).norm() <= 1e-12 && (pc[0].second - p.points[(i + 1) % n]).norm() <= 1e-12;
            }
            if (whole) {
                if (p0.kind == PrimitiveKind::Arc || p0.kind == PrimitiveKind::Circle) out.push_back(p0);
                else out.push_back(p);
                return;
            }
            Primitive cur = p;
            cur.closed = false;
            cur.points.clear();
            auto flush = [&] {
                if (cur.points.size() >= 2) out.push_back(cur);
                cur.points.clear();
            };
            for (size_t i = 0; i < segs; ++i)
                for (const auto& [a, b] : pieces(p.points[i], p.points[(i + 1) % n])) {
                    if (cur.points.empty() || (cur.points.back() - a).norm() > 1e-9) {
                        flush();
                        cur.points.push_back(a);
                    }
                    cur.points.push_back(b);
                }
            flush();
            return;
        }
        case PrimitiveKind::Text:
            if (inside(p.position)) out.push_back(p);
            return;
        default: out.push_back(p); return;
    }
}

std::vector<Point2> smoothClosed(const std::vector<Point2>& p) {
    const size_t n = p.size();
    std::vector<Point2> out;
    for (size_t i = 0; i < n; ++i) {
        const Point2 &P0 = p[(i + n - 1) % n], &P1 = p[i], &P2 = p[(i + 1) % n], &P3 = p[(i + 2) % n];
        auto knot = [](const Point2& a, const Point2& b) { return std::sqrt((b - a).norm()); };
        const double t0 = 0, t1 = t0 + knot(P0, P1), t2 = t1 + knot(P1, P2), t3 = t2 + knot(P2, P3);
        if (t1 - t0 < 1e-12 || t2 - t1 < 1e-12 || t3 - t2 < 1e-12) {
            out.push_back(P1);
            continue;
        }
        for (int k = 0; k < LOCAL_SMOOTH_SEGMENTS; ++k) {
            const double t = t1 + (t2 - t1) * k / LOCAL_SMOOTH_SEGMENTS;
            const Point2 A1 = (t1 - t) / (t1 - t0) * P0 + (t - t0) / (t1 - t0) * P1;
            const Point2 A2 = (t2 - t) / (t2 - t1) * P1 + (t - t1) / (t2 - t1) * P2;
            const Point2 A3 = (t3 - t) / (t3 - t2) * P2 + (t - t2) / (t3 - t2) * P3;
            const Point2 B1 = (t2 - t) / (t2 - t0) * A1 + (t - t0) / (t2 - t0) * A2;
            const Point2 B2 = (t3 - t) / (t3 - t1) * A2 + (t - t1) / (t3 - t1) * A3;
            out.push_back((t2 - t) / (t2 - t1) * B1 + (t - t1) / (t2 - t1) * B2);
        }
    }
    return out;
}

std::vector<doc::LocalSection> effectiveLocalSections(const doc::Sheet& sheet, const doc::DrawingView& v) {
    std::vector<doc::LocalSection> out = v.localSections();
    const doc::DrawingView* w = &v;
    for (size_t guard = 0; w->kind() == "detail" && guard < sheet.views().size(); ++guard) {
        const int pi = sheet.viewIndex(w->parent());
        if (pi < 0) break;
        w = &sheet.views()[size_t(pi)];
        out.insert(out.begin(), w->localSections().begin(), w->localSections().end());
    }
    return out;
}

std::optional<CutPrism> sectionPrism(const Cut& c, const Point3& C, double L) {
    std::vector<Point2> poly;
    poly.push_back(c.path.front() - L * c.d);
    for (const auto& q : c.path) poly.push_back(q);
    poly.push_back(c.path.back() + L * c.d);
    poly.push_back(c.path.back() + L * c.d - L * c.s);
    poly.push_back(c.path.front() - L * c.d - L * c.s);
    if (!simplePolygon(poly)) return std::nullopt;
    CutPrism t;
    t.plane.origin = Point3(C.dot(c.parent.n) * c.parent.n);
    t.plane.x = c.parent.r;
    t.plane.y = c.parent.u;
    t.plane.normal = c.parent.n;
    t.polygon = std::move(poly);
    t.symmetric = true;
    t.depth = 2 * L;
    return t;
}

CutPrism parentPrism(const Cut& c, const Point3& C, double L, std::vector<Point2> poly, bool cap) {
    CutPrism t;
    t.plane.origin = Point3(C.dot(c.parent.n) * c.parent.n);
    t.plane.x = c.parent.r;
    t.plane.y = c.parent.u;
    t.plane.normal = c.parent.n;
    t.polygon = std::move(poly);
    t.symmetric = true;
    t.depth = 2 * L;
    t.cap = cap;
    return t;
}

std::optional<std::vector<CutGroup>> brokenGroups(const Cut& c, const Point3& C, double L) {
    const Point2 P0 = c.path[0], P1 = c.path[1], P2 = c.path[2];
    Point2 b = c.s + c.s1;
    b = b.norm() > 1e-9 ? Point2(b.normalized()) : c.s;
    const std::vector<Point2> poly = {P0 - L * c.d, P0, P1, P2, P2 + L * c.d1, P2 + L * c.d1 - L * c.s1, P1 - 2 * L * b, P0 - L * c.d - L * c.s};
    if (!simplePolygon(poly)) return std::nullopt;
    const CutPrism main = parentPrism(c, C, L, poly, true);
    auto half = [&](const Point2& dir) {
        const Point2 nu(-dir.y(), dir.x());
        return parentPrism(c, C, L, {P1 - 4 * L * nu, P1 + 4 * L * dir - 4 * L * nu, P1 + 4 * L * dir + 4 * L * nu, P1 + 4 * L * nu}, false);
    };
    CutGroup A, B;
    A.tools = {main, half(c.d)};
    B.tools = {main, half(-c.d1)};
    const double phi = std::atan2(c.d1.x() * c.d.y() - c.d1.y() * c.d.x(), c.d1.dot(c.d));
    const Eigen::Matrix3d R = Eigen::AngleAxisd(phi, c.parent.n).toRotationMatrix();
    const Point3 W = P1.x() * c.parent.r + P1.y() * c.parent.u + C.dot(c.parent.n) * c.parent.n;
    const Vec3 t = W - R * W;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) B.motion.r[size_t(3 * i + j)] = R(i, j);
    B.motion.t = t;
    return std::vector<CutGroup>{A, B};
}

std::vector<std::pair<Point2, double>> bendLines(const Cut& c, const Frame& f) {
    const Vec3 D = c.d.x() * c.parent.r + c.d.y() * c.parent.u;
    const Point2 nu(D.dot(f.r), D.dot(f.u));
    if (nu.norm() < 1e-12) return {};
    const Vec3 T = c.path[1].x() * c.parent.r + c.path[1].y() * c.parent.u;
    return {{nu.normalized(), T.dot(D) / nu.norm()}};
}

std::vector<std::pair<Point2, double>> transitionLines(const Cut& c, const Frame& f) {
    std::vector<std::pair<Point2, double>> out;
    const Vec3 D = c.d.x() * c.parent.r + c.d.y() * c.parent.u;
    const Point2 nu(D.dot(f.r), D.dot(f.u));
    if (nu.norm() < 1e-12) return out;
    for (size_t i = 0; i + 1 < c.path.size(); ++i) {
        const Point2 e = c.path[i + 1] - c.path[i];
        if (std::abs(e.normalized().dot(c.d)) > SECTION_STEP_TOL) continue;
        const Vec3 T = c.path[i].x() * c.parent.r + c.path[i].y() * c.parent.u;
        out.emplace_back(nu.normalized(), T.dot(D) / nu.norm());
    }
    return out;
}

const std::vector<Point2>* curvePointsOf(const kernel::ViewCurve& c, std::vector<Point2>& tmp) {
    if (c.kind == kernel::ViewCurve::Kind::Line) {
        tmp.clear();
        for (int i = 0; i <= 8; ++i) tmp.push_back(c.p1 + (c.p2 - c.p1) * (i / 8.0));
        return &tmp;
    }
    if (c.kind == kernel::ViewCurve::Kind::Polyline) return &c.points;
    return nullptr;
}

std::shared_ptr<const kernel::HlrProjection> withoutCurves(const std::shared_ptr<const kernel::HlrProjection>& pr,
                                                          const std::function<bool(const Point2&)>& on) {
    auto keep = [&](const std::vector<kernel::ViewCurve>& in) {
        std::vector<kernel::ViewCurve> o;
        std::vector<Point2> tmp;
        for (const auto& c : in) {
            const auto* pts = curvePointsOf(c, tmp);
            if (pts && !pts->empty() && std::all_of(pts->begin(), pts->end(), on)) continue;
            o.push_back(c);
        }
        return o;
    };
    auto out = std::make_shared<kernel::HlrProjection>(*pr);
    out->visible = keep(pr->visible);
    out->hidden = keep(pr->hidden);
    out->visibleSmooth = keep(pr->visibleSmooth);
    return out;
}

std::shared_ptr<const kernel::HlrProjection> withoutCurvesOnLines(const std::shared_ptr<const kernel::HlrProjection>& pr,
                                                                 const std::vector<std::pair<Point2, double>>& lines) {
    if (lines.empty()) return pr;
    return withoutCurves(pr, [&](const Point2& q) {
        return std::any_of(lines.begin(), lines.end(), [&](const auto& l) { return std::abs(q.dot(l.first) - l.second) <= SECTION_ON_LINE_TOL; });
    });
}

std::shared_ptr<const kernel::HlrProjection> withoutCurvesOnSegments(const std::shared_ptr<const kernel::HlrProjection>& pr,
                                                                    const std::vector<std::pair<Point2, Point2>>& segs) {
    return withoutCurves(pr, [&](const Point2& q) {
        return std::any_of(segs.begin(), segs.end(), [&](const auto& sg) { return geom2::distToSegment(q, sg.first, sg.second) <= SECTION_ON_LINE_TOL; });
    });
}

void appendView(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const doc::DrawingView& v,
                const ModelProvider& models, const std::map<std::string, std::string>& letters, bool linesOnly, SheetGraphics& out,
                const ViewItemNumber& itemNumber = {}) {
    const double sheetScale = doc::scaleValue(sheet.scale()).value_or(1.0);
    auto letterOf = [&](const std::string& id) {
        const auto it = letters.find(id);
        return it == letters.end() ? std::string() : it->second;
    };
    auto rv = resolve(sheet, v.id(), sheetScale, &models);
    if (!rv) {
        if (rv.error().code == VIEW_PENDING) out.pending.push_back(v.id());
        else out.errors.push_back({v.id(), rv.error()});
        return;
    }
    if (v.kind() == "section" && rv->bindLost) out.warnings.push_back({v.id(), Error("DRAWING_SECTION_BIND_LOST").with("id", v.id())});
    if (v.kind() == "detail" && rv->bindLost) out.warnings.push_back({v.id(), Error("DRAWING_DETAIL_BIND_LOST").with("id", v.id())});
    const doc::DrawingView& base = *rv->base;
    const auto sectionsList = doc::viewSectionsList(sheet, v.id());
    std::string drawn = regen::drawingModelElement(base.refElement(), base.exploded());
    std::vector<kernel::PlacedShape> skippedAxes;
    if (const int shown = detail::viewPatternShown(sheet, v.id()); shown > 0 && !base.flat()) {
        const std::string ie = regen::drawingInstancesElement(drawn, shown);
        if (auto st = models.model(base.refFile(), ie); st && *st) {
            std::vector<kernel::PlacedShape> skipped;
            const doc::Element* me = contract::viewModelElement(d, base, &models);
            auto full = models.model(base.refFile(), drawn);
            if (me && me->isAssembly()) {
                if (auto wb = models.modelBodies(base.refFile(), drawn))
                    for (size_t i : detail::skippedPatternBodies(*me, models.modelBodyInstances(base.refFile(), drawn), shown))
                        if (i < wb->size()) skipped.push_back((*wb)[i]);
            } else if (me && full && *full) {
                skipped = detail::skippedPatternTools(*me, **full, shown);
            }
            bool cuts = false;
            if (rv->cut)
                for (const auto& t : skipped) cuts = cuts || detail::planeCrossesBox(models.kernel(), t, rv->cut->origin, rv->cut->normal);
            if (!cuts) drawn = ie, skippedAxes = std::move(skipped);
        }
    }
    auto bodies = drawn == regen::drawingModelElement(base.refElement(), base.exploded()) ? viewModelBodies(models, base, sectionsList)
                                                                                     : models.modelBodies(base.refFile(), regen::drawingSectionsElement(drawn, sectionsList));
    if (!bodies && drawn != regen::drawingModelElement(base.refElement(), base.exploded())) bodies = models.modelBodies(base.refFile(), drawn);
    if (!bodies) {
        if (bodies.error().code == VIEW_PENDING) out.pending.push_back(v.id());
        else out.errors.push_back({v.id(), bodies.error()});
        return;
    }
    if (v.kind() == "base" && v.kinematicScheme()) bodies->clear();
    auto whole = wholeModelBodies(models, base);
    const bool cutByModel = !(v.kind() == "base" && v.kinematicScheme()) && whole && (whole->size() != bodies->size() ||
                                      !std::equal(whole->begin(), whole->end(), bodies->begin(),
                                                  [](const kernel::PlacedShape& a, const kernel::PlacedShape& b) { return a.shape == b.shape; }));
    regen::StatePtr modelState;
    if (auto st = viewModel(models, base); st && *st) modelState = *st;
    const std::vector<regen::ThreadEntry> threads = modelState ? detail::viewThreads(*modelState) : std::vector<regen::ThreadEntry>{};
    const std::vector<double> runouts =
        modelState && !threads.empty() ? detail::drawnRunouts(drawing, detail::viewThreadRunouts(d, base, *modelState, models, threads))
                                       : std::vector<double>{};
    const std::vector<regen::GearEntry> rims = modelState ? detail::conventionalRims(*modelState) : std::vector<regen::GearEntry>{};
    if (!rims.empty()) *bodies = detail::gearConventionalBodies(models.kernel(), *bodies, rims);
    const std::vector<regen::SpringEntry> springs = modelState ? detail::viewSprings(*modelState) : std::vector<regen::SpringEntry>{};
    const std::vector<detail::SpringPhase> springPhases =
        springs.empty() ? std::vector<detail::SpringPhase>{} : detail::springPhases(models.kernel(), *bodies, springs, rv->frame);
    if (!springs.empty()) *bodies = detail::springConventionalBodies(models.kernel(), *bodies, detail::springsAsBodies(springs, springPhases));
    const bool scheme = v.kind() == "base" && v.kinematicScheme();
    const std::vector<kernel::PlacedShape>& boxBodies = (cutByModel || scheme) && whole ? *whole : *bodies;
    BBox3 box;
    for (const auto& b : boxBodies) {
        regen::extendPlaced(box, kernel::measure(models.kernel()).bbox(b.shape), b.motion);
    }
    if (box.isEmpty()) return;
    const Point3 C = box.center();
    if (std::any_of(springPhases.begin(), springPhases.end(), [](const detail::SpringPhase& p) { return p.ok; }))
        *bodies = detail::springCoilsRemoved(models.kernel(), *bodies, springs, springPhases);
    const Frame& f = rv->frame;
    const double k = rv->scale;
    const double chordTol = std::clamp(DRAWING_CURVE_TOL / k, kernel::KERNEL_MIN_CHORD, kernel::KERNEL_MAX_CHORD);
    const kernel::ViewDirection dir{f.n, f.u};
    std::optional<detail::ContourFaces> contour;
    if (!v.contourOf().empty() && v.kind() != "detail" && modelState) {
        auto cf = detail::contourFaces(models.kernel(), *modelState, v.contourOf(), f, chordTol);
        for (const auto& name : cf.lost) out.warnings.push_back({v.id(), Error("DRAWING_CONTOUR_FACE_LOST").with("id", v.id()).with("face", name)});
        if (!cf.faces.empty()) contour = std::move(cf);
    }
    const double contourTol = CONTOUR_ON_TOL / k;
    const std::optional<double> contourDepth = rv->cut ? std::optional<double>(rv->cut->origin.dot(f.n)) : std::nullopt;
    auto onContour = [&](const std::vector<Point2>& pts) {
        return detail::pointsOnContour(models.kernel(), pts, *contour, f, contourTol, contourDepth);
    };
    const std::vector<kernel::PlacedShape>* drawBodies = &*bodies;
    std::shared_ptr<const kernel::SectionCut> sc;
    std::vector<int> bearingItems;
    std::optional<kernel::Shape> turnedHole;
    const double regionL = 2 * box.diagonal().norm() + 10;
    std::vector<CutPrism> tools;
    std::vector<CutGroup> brokenParts;
    std::vector<CutPrism> localTools;
    std::vector<std::vector<Point2>> localContours;
    std::vector<std::string> localStyles;
    const auto locals = effectiveLocalSections(sheet, v);
    if (rv->cut && rv->cut->broken) {
        auto g = brokenGroups(*rv->cut, C, regionL);
        if (!g) {
            out.errors.push_back({v.id(), Error("DRAWING_SECTION_PATH_BAD").with("id", v.id())});
            return;
        }
        brokenParts = std::move(*g);
    } else if (rv->cut && (rv->cut->path.size() >= 3 || !locals.empty())) {
        auto t = sectionPrism(*rv->cut, C, regionL);
        if (!t) {
            out.errors.push_back({v.id(), Error("DRAWING_SECTION_PATH_BAD").with("id", v.id())});
            return;
        }
        tools.push_back(std::move(*t));
    }
    for (size_t i = 0; i < locals.size(); ++i) {
        std::vector<Point2> c;
        for (const auto& q : locals[i].contour()) c.emplace_back(q[0], q[1]);
        if (locals[i].smooth() && c.size() >= 3) c = smoothClosed(c);
        if (c.size() < 3 || std::abs(geom2::signedArea(c)) < DRAWING_MIN_LINE * DRAWING_MIN_LINE || !simplePolygon(c)) {
            out.warnings.push_back({v.id(), Error("DRAWING_LOCAL_SECTION_BAD").with("id", v.id()).with("index", double(i))});
            continue;
        }
        CutPrism t;
        t.plane.origin = Point3((C.dot(f.n) + locals[i].offset()) * f.n);
        t.plane.x = f.r;
        t.plane.y = f.u;
        t.plane.normal = f.n;
        t.polygon = c;
        t.depth = regionL;
        localTools.push_back(t);
        tools.push_back(std::move(t));
        localContours.push_back(std::move(c));
        localStyles.push_back(locals[i].style());
    }
    std::optional<Point2> quarterAxes;
    if (!v.quarters().empty() && v.half().empty() && (v.kind() == "base" || v.kind() == "projected" || v.kind() == "auxiliary") && !bodies->empty()) {
        auto plain = models.projection(*bodies, dir, {chordTol});
        if (!plain) {
            if (plain.error().code == VIEW_PENDING) out.pending.push_back(v.id());
            else out.errors.push_back({v.id(), plain.error()});
            return;
        }
        const Eigen::AlignedBox2d vis = detail::curvesBox((*plain)->visible);
        if (!vis.isEmpty()) {
            quarterAxes = vis.center();
            Eigen::AlignedBox2d modelBox;
            for (int c = 0; c < 8; ++c) {
                const Point3 P = box.corner(BBox3::CornerType(c));
                modelBox.extend(Point2(P.dot(f.r), P.dot(f.u)));
            }
            for (auto& q : detail::quarterCuts(v.quarters(), *quarterAxes, modelBox, regionL)) {
                CutPrism t;
                t.plane.origin = Point3((C.dot(f.n) + q.offset) * f.n);
                t.plane.x = f.r;
                t.plane.y = f.u;
                t.plane.normal = f.n;
                t.polygon = q.contour;
                t.depth = regionL;
                localTools.push_back(t);
                tools.push_back(std::move(t));
                localContours.push_back(std::move(q.contour));
                localStyles.push_back("quarter");
            }
        }
    }
    detail::WholeOnPrisms prismWhole;
    if (rv->cut && base.refFile().empty() && (!brokenParts.empty() || !tools.empty())) {
        const std::string element = regen::viewModelKeyElement(base);
        std::vector<std::string> keys = models.modelPartKeys(base.refFile(), regen::drawingSectionsElement(drawn, sectionsList));
        if (keys.empty()) keys = models.modelPartKeys(base.refFile(), drawn);
        prismWhole = detail::wholeOnPrismSection(d, models.kernel(), keys, *bodies, *rv->cut, C);
    }
    auto prismCut = [&](const std::vector<CutGroup>& groups) -> bool {
        std::vector<int> whole = prismWhole.first;
        whole.insert(whole.end(), prismWhole.second.begin(), prismWhole.second.end());
        std::vector<kernel::PlacedShape> cutBodies;
        std::vector<int> cutIndex;
        for (size_t i = 0; i < bodies->size(); ++i)
            if (std::find(whole.begin(), whole.end(), int(i)) == whole.end()) cutBodies.push_back((*bodies)[i]), cutIndex.push_back(int(i));
        auto r = models.toolCut(whole.empty() ? *bodies : cutBodies, dir, groups, {chordTol});
        if (!r) {
            if (r.error().code == VIEW_PENDING) out.pending.push_back(v.id());
            else out.errors.push_back({v.id(), r.error()});
            return false;
        }
        sc = *r;
        if (!whole.empty()) {
            auto merged = std::make_shared<kernel::SectionCut>(**r);
            for (auto& reg : merged->regions) reg.item = cutIndex.at(size_t(reg.item));
            for (auto& bi : merged->bodyItems) bi = bi >= 0 && size_t(bi) < cutIndex.size() ? cutIndex[size_t(bi)] : bi;
            const bool items = merged->bodyItems.size() == merged->bodies.size();
            auto add = [&](int i, const kernel::Motion* turn) {
                kernel::PlacedShape b = (*bodies)[size_t(i)];
                if (turn) {
                    const auto& R = turn->r;
                    const auto& M = b.motion.r;
                    kernel::Motion m;
                    for (int a = 0; a < 3; ++a)
                        for (int col = 0; col < 3; ++col)
                            m.r[size_t(3 * a + col)] = R[size_t(3 * a)] * M[size_t(col)] + R[size_t(3 * a + 1)] * M[size_t(3 + col)] + R[size_t(3 * a + 2)] * M[size_t(6 + col)];
                    const Vec3& t = b.motion.t;
                    m.t = Vec3(R[0] * t.x() + R[1] * t.y() + R[2] * t.z(), R[3] * t.x() + R[4] * t.y() + R[5] * t.z(),
                               R[6] * t.x() + R[7] * t.y() + R[8] * t.z()) + turn->t;
                    b.motion = m;
                }
                merged->bodies.push_back(std::move(b));
                if (items) merged->bodyItems.push_back(i);
            };
            std::vector<int> plain = prismWhole.first;
            if (!localTools.empty() && !plain.empty()) {
                std::vector<kernel::PlacedShape> wb;
                for (int i : plain) wb.push_back((*bodies)[size_t(i)]);
                auto lr = models.toolCut(wb, dir, {CutGroup{localTools, {}}}, {chordTol});
                if (!lr) {
                    if (lr.error().code == VIEW_PENDING) out.pending.push_back(v.id());
                    else out.errors.push_back({v.id(), lr.error()});
                    return false;
                }
                const kernel::SectionCut& lc = **lr;
                const bool litems = lc.bodyItems.size() == lc.bodies.size();
                for (size_t j = 0; j < lc.bodies.size(); ++j) {
                    merged->bodies.push_back(lc.bodies[j]);
                    if (items) merged->bodyItems.push_back(litems && lc.bodyItems[j] >= 0 ? plain.at(size_t(lc.bodyItems[j])) : -1);
                }
                for (auto reg : lc.regions) {
                    reg.item = plain.at(size_t(reg.item));
                    merged->regions.push_back(std::move(reg));
                }
                plain.clear();
            }
            for (int i : plain) add(i, nullptr);
            for (int i : prismWhole.second) add(i, groups.size() > 1 ? &groups[1].motion : nullptr);
            sc = merged;
        }
        drawBodies = &sc->bodies;
        if (v.kind() == "section" && sc->regions.empty()) out.warnings.push_back({v.id(), Error("DRAWING_SECTION_MISSES").with("id", v.id())});
        return true;
    };
    if (!brokenParts.empty()) {
        brokenParts[0].tools.insert(brokenParts[0].tools.end(), tools.begin(), tools.end());
        if (!prismCut(brokenParts)) return;
    } else if (!tools.empty()) {
        if (!prismCut({CutGroup{tools, {}}})) return;
    } else if (rv->cut) {
        const std::string element = regen::viewModelKeyElement(base);
        std::vector<std::string> keys = models.modelPartKeys(base.refFile(), regen::drawingSectionsElement(drawn, sectionsList));
        if (keys.empty()) keys = models.modelPartKeys(base.refFile(), drawn);
        std::vector<int> whole =
            base.refFile().empty() ? detail::wholeOnSection(d, models.kernel(), keys, *bodies, rv->cut->origin, rv->cut->normal) : std::vector<int>{};
        if (base.refFile().empty() && !drawing.cutSubassemblies()) {
            std::vector<std::string> insts = models.modelBodyInstances(base.refFile(), regen::drawingSectionsElement(drawn, sectionsList));
            if (insts.empty()) insts = models.modelBodyInstances(base.refFile(), drawn);
            if (insts.size() == bodies->size())
                for (int i : detail::uncutSubassemblyBodies(d, base.refElement(), insts))
                    if (std::find(whole.begin(), whole.end(), i) == whole.end()) whole.push_back(i);
            std::sort(whole.begin(), whole.end());
        }
        std::vector<kernel::PlacedShape> source = *bodies;
        if (base.refFile().empty() && drawingStandard(drawing) == font::DrawingStandard::Gost && !drawing.bearingsFull())
            for (const auto& b : detail::simplifiedBearings(d, models.kernel(), keys, *bodies, rv->cut->origin, rv->cut->normal)) {
                if (std::find(whole.begin(), whole.end(), b.body) != whole.end()) continue;
                source[size_t(b.body)].shape = b.ring;
                bearingItems.push_back(b.body);
            }
        if (v.kind() == "section" && v.rotateHoles() && !v.superimposed() && modelState)
            if (const doc::Element* me = contract::viewModelElement(d, base, &models); me && !me->isAssembly()) {
                std::vector<std::string> offAxis;
                turnedHole = detail::turnedFlangeHole(models.kernel(), *me, *modelState, rv->cut->origin, rv->cut->normal, offAxis);
                for (const auto& fid : offAxis)
                    out.warnings.push_back({v.id(), Error("DRAWING_ROTATE_HOLES_OFF_AXIS").with("id", v.id()).with("feature", fid)});
                if (turnedHole)
                    for (size_t i = 0; i < source.size(); ++i) {
                        if (std::find(whole.begin(), whole.end(), int(i)) != whole.end() || !source[i].motion.t.isZero()) continue;
                        if (auto cut = kernel::booleans(models.kernel()).boolean(kernel::BoolKind::Subtract, source[i].shape, *turnedHole))
                            source[i].shape = cut->shape;
                    }
            }
        std::vector<kernel::PlacedShape> cutBodies;
        std::vector<int> cutIndex;
        for (size_t i = 0; i < source.size(); ++i)
            if (std::find(whole.begin(), whole.end(), int(i)) == whole.end()) cutBodies.push_back(source[i]), cutIndex.push_back(int(i));
        auto r = models.sectionCut(whole.empty() ? source : cutBodies, dir, rv->cut->origin, {chordTol});
        if (!r) {
            if (r.error().code == VIEW_PENDING) out.pending.push_back(v.id());
            else out.errors.push_back({v.id(), r.error()});
            return;
        }
        sc = *r;
        if (!whole.empty()) {
            auto merged = std::make_shared<kernel::SectionCut>(**r);
            for (auto& reg : merged->regions) reg.item = cutIndex.at(size_t(reg.item));
            for (auto& bi : merged->bodyItems) bi = bi >= 0 && size_t(bi) < cutIndex.size() ? cutIndex[size_t(bi)] : bi;
            const bool items = merged->bodyItems.size() == merged->bodies.size();
            for (int i : whole) {
                merged->bodies.push_back((*bodies)[size_t(i)]);
                if (items) merged->bodyItems.push_back(i);
            }
            sc = merged;
        }
        drawBodies = &sc->bodies;
        if (v.kind() == "section" && sc->regions.empty()) out.warnings.push_back({v.id(), Error("DRAWING_SECTION_MISSES").with("id", v.id())});
    }
    const bool sectionOnly = rv->cut && rv->cut->sectionOnly;
    std::shared_ptr<const kernel::HlrProjection> pr;
    if (!sectionOnly) {
        if (drawBodies->empty()) {
            pr = std::make_shared<const kernel::HlrProjection>();
        } else {
            auto r = models.projection(*drawBodies, dir, {chordTol});
            if (!r) {
                if (r.error().code == VIEW_PENDING) out.pending.push_back(v.id());
                else out.errors.push_back({v.id(), r.error()});
                return;
            }
            pr = *r;
        }
        for (const auto& w : pr->warnings) out.warnings.push_back({v.id(), w});
        {
            auto copy = std::make_shared<kernel::HlrProjection>(*pr);
            detail::dropIndistinctSlopes(models.kernel(), *drawBodies, f, k, chordTol, *copy);
            pr = std::move(copy);
        }
        if (contour) {
            auto copy = std::make_shared<kernel::HlrProjection>(*pr);
            for (auto* list : {&copy->visible, &copy->hidden, &copy->visibleSmooth, &copy->hiddenSmooth})
                std::erase_if(*list, [&](const kernel::ViewCurve& c) { return !onContour(detail::curveSamples(c)); });
            pr = std::move(copy);
        }
        if (rv->cut && rv->cut->broken) pr = withoutCurvesOnLines(pr, bendLines(*rv->cut, f));
        else if (rv->cut && rv->cut->path.size() >= 3) pr = withoutCurvesOnLines(pr, transitionLines(*rv->cut, f));
        if (!localContours.empty()) {
            std::vector<std::pair<Point2, Point2>> segs;
            for (const auto& c : localContours)
                for (size_t i = 0; i < c.size(); ++i) segs.emplace_back(c[i], c[(i + 1) % c.size()]);
            pr = withoutCurvesOnSegments(pr, segs);
        }
    }
    if (pr && !threads.empty()) {
        auto copy = std::make_shared<kernel::HlrProjection>(*pr);
        detail::dropThreadChamferCircles(threads, f, copy->visible);
        detail::dropThreadChamferCircles(threads, f, copy->hidden);
        detail::dropNominalThreadOutline(threads, f, copy->hidden);
        pr = std::move(copy);
    }
    const Point2 anchor = rv->center ? *rv->center : Point2(C.dot(f.r), C.dot(f.u));
    Point2 pos = rv->pos;
    if (v.kind() == "section" && v.superimposed() && rv->line && rv->cut && rv->cut->path.size() < 3)
        if (const auto rp = resolve(sheet, v.parent(), sheetScale)) {
            const Frame& pf = rp->frame;
            const Point2 m2 = (rv->line->p1 + rv->line->p2) / 2;
            const Point3 M(m2.x() * pf.r + m2.y() * pf.u + C.dot(pf.n) * pf.n);
            const Point2 pa = rp->center ? *rp->center : Point2(C.dot(pf.r), C.dot(pf.u));
            const Point2 onParent = rp->pos + rp->scale * (m2 - pa);
            pos = onParent - k * (Point2(M.dot(f.r), M.dot(f.u)) - anchor);
        }
    const detail::ToSheet toSheet = [pos, k, anchor](const Point2& p) { return Point2(pos + k * (p - anchor)); };
    std::vector<SheetBreak> breaks;
    if (v.kind() != "detail") breaks = sheetBreaks(sheet, v.id(), Point2(pos - k * anchor), k, &out.warnings);
    out.placements.push_back({v.id(), Point2(pos - k * anchor), k, breaks});
    const std::string prefix = "view:" + v.id() + ":";
    std::vector<Primitive> prims;
    auto emit = [&](const std::vector<kernel::ViewCurve>& curves, LineType lt, Weight w, const char* cls) {
        for (const auto& c : curves) prims.push_back(curvePrimitive(c, toSheet, k, lt, w, prefix + cls));
    };
    std::vector<detail::HatchKind> hatchKinds;
    if (!base.flat() && drawingStandard(drawing) == font::DrawingStandard::Gost) {
        const std::string element = regen::viewModelKeyElement(base);
        auto hs = models.modelHatches(base.refFile(), regen::drawingSectionsElement(drawn, sectionsList));
        if (hs.empty()) hs = models.modelHatches(base.refFile(), drawn);
        if (hs.size() == bodies->size())
            for (const auto& h : hs) hatchKinds.push_back(detail::hatchKind(h));
    } else if (base.flat() && drawingStandard(drawing) == font::DrawingStandard::Gost) {
        const auto hs = models.modelHatches(base.refFile(), base.refElement());
        if (!hs.empty()) hatchKinds.assign(bodies->size(), detail::hatchKind(hs.front()));
    }
    std::vector<detail::HatchStyle> hatchStyles;
    if (sc || cutByModel) {
        std::vector<std::string> drawnKeys, modelKeys;
        if (base.flat()) {
            if (modelState)
                for (const auto& b : modelState->bodies) drawnKeys.push_back("body:" + b.id);
            modelKeys = drawnKeys;
        } else {
            const std::string element = regen::viewModelKeyElement(base);
            const std::string drawnElement = regen::drawingSectionsElement(drawn, sectionsList);
            modelKeys = models.modelPartKeys(base.refFile(), element);
            drawnKeys = models.modelPartKeys(base.refFile(), drawnElement);
            std::vector<std::string> drawnInsts = models.modelBodyInstances(base.refFile(), drawnElement);
            if (drawnKeys.empty()) drawnKeys = models.modelPartKeys(base.refFile(), drawn), drawnInsts = models.modelBodyInstances(base.refFile(), drawn);
            if (base.refFile().empty() && !drawing.weldedSeparate()) {
                modelKeys = detail::weldedHatchKeys(d, base.refElement(), modelKeys, models.modelBodyInstances(base.refFile(), element));
                drawnKeys = detail::weldedHatchKeys(d, base.refElement(), drawnKeys, drawnInsts);
            }
        }
        static const std::vector<kernel::PlacedShape> noBodies;
        hatchStyles = detail::partHatchStyles(models.kernel(), drawnKeys, *bodies, modelKeys, whole ? *whole : noBodies, k);
    }
    const bool render = !linesOnly && !sectionOnly && v.display() == "render" &&
                        (v.kind() == "base" || v.kind() == "projected" || v.kind() == "section" || v.kind() == "detail") && breaks.empty();
    std::vector<Primitive> centerPrims;
    if (v.centerLines()) detail::appendCenterLines(models.kernel(), *drawBodies, f, toSheet, k, rv->cut, prefix + "center", centerPrims);
    if (v.centerLines() && sectionOnly && sc) detail::appendSymmetryAxes(sc->regions, toSheet, prefix + "center", centerPrims);
    if (v.centerLines() && !skippedAxes.empty()) detail::appendCenterLines(models.kernel(), skippedAxes, f, toSheet, k, rv->cut, prefix + "center", centerPrims);
    if (contour)
        std::erase_if(centerPrims, [&](const Primitive& p) { return !detail::centerOnContourAxes(p, *contour, toSheet, CONTOUR_ON_TOL); });
    std::vector<std::pair<Point2, Point2>> axes;
    for (const auto& p : centerPrims)
        if (p.kind == PrimitiveKind::Line && p.points.size() == 2) axes.emplace_back(p.points[0], p.points[1]);
    const size_t hatchFrom = prims.size();
    if (sc && !linesOnly && !contour) {
        auto regions = sc->regions;
        std::erase_if(regions, [&](const kernel::SectionRegion& r) {
            return std::find(bearingItems.begin(), bearingItems.end(), r.item) != bearingItems.end();
        });
        detail::addNominalThreadBands(threads, f, rv->cut, regions);
        detail::addSpringSections(springs, springPhases, f, rv->cut, regions);
        if (rv->cut && modelState)
            if (const doc::Element* mel = viewModelElement(d, base, &models)) {
                const auto figs = detail::ribFigures(models.kernel(), *mel, *modelState, *bodies, detail::sectionPlanes(*rv->cut, C), f);
                detail::excludeFromHatch(regions, figs);
                for (const auto& fig : figs)
                    for (size_t i = 0; i < fig.loops[0].size(); ++i)
                        prims.push_back(makeLine(toSheet(fig.loops[0][i]), toSheet(fig.loops[0][(i + 1) % fig.loops[0].size()]), LineType::Solid,
                                                 Weight::Thick, prefix + "visible"));
            }
        detail::appendHatch(regions, toSheet, pos, prefix + "hatch", prims, hatchKinds, hatchStyles, axes, !drawing.hatchNarrow(), drawing.hatchEdges());
        detail::appendBearingCrosses(sc->regions, bearingItems, toSheet, prefix + "bearing", prims);
    }
    if (sc && !linesOnly && !rims.empty()) detail::clipHatchByZones(prims, hatchFrom, detail::gearToothZones(rims, f, toSheet, rv->cut));
    if (cutByModel && !rv->cut && !linesOnly) {
        const std::string element = regen::viewModelKeyElement(base);
        std::vector<kernel::SectionRegion> regions;
        std::vector<std::pair<Point3, Vec3>> planes;
        for (const auto& cf : models.modelCutFaces(base.refFile(), regen::drawingSectionsElement(drawn, sectionsList))) {
            if (cf.normal.dot(f.n) <= CUT_FACE_MIN_COS) continue;
            kernel::SectionRegion r;
            r.item = cf.body;
            for (const auto& l : cf.loops) {
                std::vector<Point2> q;
                for (const auto& P : l) q.emplace_back(P.dot(f.r), P.dot(f.u));
                r.loops.push_back(std::move(q));
            }
            planes.emplace_back(cf.loops.front().front(), cf.normal);
            regions.push_back(std::move(r));
        }
        const size_t cutHatchFrom = prims.size();
        detail::addNominalThreadBands(threads, f, rv->cut, regions);
        detail::appendHatch(regions, toSheet, pos, prefix + "hatch", prims, hatchKinds, hatchStyles, axes, !drawing.hatchNarrow(), drawing.hatchEdges());
        detail::clipHatchByOcclusion(models.kernel(), *drawBodies, regions, planes, f, k, anchor, pos, prims, cutHatchFrom);
    }
    std::vector<Primitive> hatchOver;
    if (render) {
        hatchOver.assign(std::make_move_iterator(prims.begin() + std::ptrdiff_t(hatchFrom)), std::make_move_iterator(prims.end()));
        prims.erase(prims.begin() + std::ptrdiff_t(hatchFrom), prims.end());
    }
    if (render) {
        std::vector<std::string> colors;
        if (!base.flat()) {
            const std::string element = regen::viewModelKeyElement(base);
            colors = models.modelColors(base.refFile(), regen::drawingSectionsElement(drawn, sectionsList));
            if (colors.empty()) colors = models.modelColors(base.refFile(), drawn);
        }
        if (sc && colors.size() == bodies->size() && sc->bodyItems.size() == sc->bodies.size()) {
            std::vector<std::string> cut;
            for (const int i : sc->bodyItems) cut.push_back(i >= 0 && size_t(i) < colors.size() ? colors[size_t(i)] : std::string());
            colors = std::move(cut);
        }
        std::shared_ptr<const appearance::Looks> looks;
        if (v.textures() && !base.flat()) {
            const std::string element = regen::viewModelKeyElement(base);
            looks = models.modelAppearances(base.refFile(), regen::drawingSectionsElement(drawn, sectionsList));
            if (!looks) looks = models.modelAppearances(base.refFile(), drawn);
            if (looks && sc && sc->bodyItems.size() == sc->bodies.size()) {
                auto cut = std::make_shared<appearance::Looks>();
                cut->images = looks->images;
                for (const int i : sc->bodyItems) {
                    appearance::BodyLook bl;
                    if (i >= 0 && size_t(i) < looks->bodies.size()) bl = looks->bodies[size_t(i)];
                    bl.faces.clear(), bl.faceNames.clear();
                    cut->bodies.push_back(std::move(bl));
                }
                looks = cut;
            }
            if (looks && looks->bodies.size() != drawBodies->size()) looks = nullptr;
        }
        if (colors.size() != drawBodies->size()) colors.clear();
        std::optional<detail::ShadeClip> clip;
        if (rv->center) clip = detail::ShadeClip{k * *rv->center, k * rv->radius};
        detail::appendShading(models.kernel(), *drawBodies, colors, f, toSheet, k, prefix + "shade", prims, clip, looks);
        prims.insert(prims.end(), std::make_move_iterator(hatchOver.begin()), std::make_move_iterator(hatchOver.end()));
    }
    const size_t penFrom = prims.size();
    if (pr && v.hiddenLines()) emit(pr->hidden, LineType::Dashed, Weight::Thin, "hidden");
    if (pr && v.tangentEdges()) emit(pr->visibleSmooth, LineType::Solid, Weight::Thin, "tangent");
    if (render)
        for (size_t i = penFrom; i < prims.size(); ++i) prims[i].penOnly = true;
    prims.insert(prims.end(), centerPrims.begin(), centerPrims.end());
    if (base.exploded() && !base.flat() && v.kind() != "detail")
        if (const doc::Element* me = viewModelElement(d, base, &models); me && me->isAssembly()) {
            int vi = me->explodedViewIndex(base.explodedView());
            if (vi < 0 && !base.explodedView().empty() && v.kind() == "base")
                out.warnings.push_back({v.id(), Error("DRAWING_EXPLODED_VIEW_MISSING").with("id", v.id())});
            if (vi < 0) vi = 0;
            const regen::AssemblyPtr as = models.modelAssembly(base.refFile(), regen::viewModelKeyElement(base));
            if (as && size_t(vi) < me->explodedViews().size()) {
                auto onSheet = [&](const Point3& p) { return toSheet(Point2(p.dot(f.r), p.dot(f.u))); };
                for (const auto& l : regen::explodeLines(models.kernel(), *as, me->explodedViews()[size_t(vi)]))
                    for (size_t i = 1; i < l.points.size(); ++i)
                        prims.push_back(makeLine(onSheet(l.points[i - 1]), onSheet(l.points[i]), LineType::DashDot, Weight::Thin, prefix + "explodeLine"));
            }
        }
    if (!threads.empty() && !contour) {
        const bool runout = std::any_of(runouts.begin(), runouts.end(), [](double r) { return r > 0; });
        detail::appendThreads(runout ? detail::fullProfileThreads(threads, runouts, f) : threads, f, toSheet, k, rv->cut, v.hiddenLines(),
                              pr ? &pr->visible : nullptr, prefix + "thread", prims);
        if (runout) detail::appendThreadRunouts(threads, runouts, f, toSheet, k, rv->cut, v.hiddenLines(), prefix + "thread", prims);
    }
    if (!base.flat()) detail::appendOmittedAxes(models.modelOmittedAxes(base.refFile(), regen::drawingModelElement(base)), f, toSheet, k, prefix + "rivetAxis", prims);
    if (pr && !threads.empty()) {
        auto copy = std::make_shared<kernel::HlrProjection>(*pr);
        detail::dropNominalThreadOutline(threads, f, copy->visible);
        pr = std::move(copy);
    }
    if (!springs.empty() && !contour) {
        detail::appendSprings(springs, f, toSheet, rv->cut, prefix + "spring", prims);
        detail::appendSpringCoils(springs, springPhases, f, toSheet, k, rv->cut, v.hiddenLines(), prefix, prims);
    }
    if (modelState && !modelState->gears.empty() && !contour) detail::appendGears(modelState->gears, f, toSheet, k, rv->cut, drawingStandard(drawing) != font::DrawingStandard::Gost, prefix + "gear", prims);
    if (modelState && !modelState->drives.empty())
        detail::appendDrives(modelState->drives, f, toSheet, k, false, prefix + "drive", prims);
    if (modelState && !modelState->sprockets.empty() && !contour)
        detail::appendGears(detail::sprocketRims(modelState->sprockets), f, toSheet, k, rv->cut, drawingStandard(drawing) != font::DrawingStandard::Gost,
                            prefix + "sprocket", prims);
    if (base.flat() && !rv->cut)
        appendFlatBends(flatBends(models, base), f.n, [&f](const Point3& P) { return Point2(P.dot(f.r), P.dot(f.u)); }, toSheet,
                        drawingStandard(drawing) == font::DrawingStandard::Gost, v.kind() != "detail", prefix, prims);
    if (v.kind() == "base" && v.parent().empty() && !base.flat() && !base.flatOverlay().empty() && !rv->cut) {
        const FlatOverlay fo = flatOverlay(models, base, f.n);
        if (fo.status == FlatOverlay::Status::Lost)
            out.warnings.push_back({v.id(), Error("DRAWING_FLAT_OVERLAY_LOST").with("id", v.id()).with("ref", base.flatOverlay())});
        else if (fo.status == FlatOverlay::Status::View)
            out.warnings.push_back({v.id(), Error("DRAWING_FLAT_OVERLAY_VIEW").with("id", v.id())});
        for (const auto& loop : fo.loops) {
            std::vector<Point2> pts;
            for (const auto& P : loop) pts.push_back(toSheet(Point2(P.dot(f.r), P.dot(f.u))));
            for (size_t i = 0; i < pts.size(); ++i)
                prims.push_back(makeLine(pts[i], pts[(i + 1) % pts.size()], LineType::DashDotDot, Weight::Thin, prefix + "flatOverlay"));
        }
    }
    if (pr) emit(pr->visible, LineType::Solid, Weight::Thick, "visible");
    if (pr && !rv->cut && (v.kind() == "base" || v.kind() == "projected")) {
        const regen::DrawingViewVariants vv = regen::drawingViewVariants(base);
        const std::string modelElement = regen::drawingModelElement(base.refElement(), base.exploded());
        auto overlay = [&](const std::optional<regen::DrawingVariant>& var, LineType lt, const char* cls) {
            if (!var) return;
            auto ob = models.modelBodies(base.refFile(), regen::drawingVariantElement(modelElement, *var));
            if (!ob) {
                if (ob.error().code == VIEW_PENDING) out.pending.push_back(v.id());
                return;
            }
            if (ob->empty()) return;
            auto r = models.projection(*ob, dir, {chordTol});
            if (!r) {
                if (r.error().code == VIEW_PENDING) out.pending.push_back(v.id());
                return;
            }
            const double tol = 2 * chordTol + 1e-6;
            for (const auto& c : (*r)->visible)
                if (!curveOnProjection(c, *pr, tol)) prims.push_back(curvePrimitive(c, toSheet, k, lt, Weight::Thin, prefix + cls));
        };
        overlay(vv.environment, LineType::Solid, "environment");
        overlay(vv.extreme, LineType::DashDotDot, "extreme");
    }
    Eigen::AlignedBox2d imageBox;
    for (const auto& p : prims)
        if (p.kind != PrimitiveKind::Image && p.role == prefix + "visible") {
            std::vector<Primitive> one{p};
            imageBox.extend(detail::primitivesBox(one));
        }
    for (size_t ci = 0; ci < localContours.size(); ++ci) {
        const auto& c = localContours[ci];
        const std::string& style = ci < localStyles.size() ? localStyles[ci] : std::string();
        if (style == "quarter") continue;
        if (style == "axis") {
            for (size_t i = 0; i < c.size(); ++i) {
                Point2 a = toSheet(c[i]), b = toSheet(c[(i + 1) % c.size()]);
                if (imageBox.isEmpty() || !clipSegmentToBox(a, b, imageBox)) continue;
                const Point2 t = (b - a).normalized();
                prims.push_back(makeLine(a - CENTERLINE_OVERSHOOT_MM * t, b + CENTERLINE_OVERSHOOT_MM * t, LineType::DashDot, Weight::Thin,
                                         prefix + "localBoundary"));
            }
            continue;
        }
        Primitive p;
        p.kind = PrimitiveKind::Polyline;
        p.closed = true;
        p.weight = Weight::Thin;
        p.role = prefix + "localBoundary";
        if (style == "zigzag") {
            p.lineType = LineType::Solid;
            for (size_t i = 0; i < c.size(); ++i) {
                const Point2 a = toSheet(c[i]), b = toSheet(c[(i + 1) % c.size()]);
                p.points.push_back(a);
                if ((b - a).norm() <= LOCAL_ZIGZAG_MIN_MM) continue;
                const Point2 t = (b - a).normalized(), nu(-t.y(), t.x()), M = (a + b) / 2;
                for (const Point2& q : {Point2(M - 2 * t), Point2(M - t + 2.5 * nu), Point2(M + t - 2.5 * nu), Point2(M + 2 * t)}) p.points.push_back(q);
            }
        } else {
            p.lineType = LineType::Wavy;
            for (const auto& q : c) p.points.push_back(toSheet(q));
        }
        prims.push_back(std::move(p));
    }
    if (quarterAxes && !imageBox.isEmpty()) {
        const Point2 S = toSheet(*quarterAxes);
        const double o = CENTERLINE_OVERSHOOT_MM;
        prims.push_back(makeLine(Point2(S.x(), imageBox.min().y() - o), Point2(S.x(), imageBox.max().y() + o), LineType::DashDot, Weight::Thin,
                                 prefix + "quarterAxis"));
        prims.push_back(makeLine(Point2(imageBox.min().x() - o, S.y()), Point2(imageBox.max().x() + o, S.y()), LineType::DashDot, Weight::Thin,
                                 prefix + "quarterAxis"));
    }
    if (sectionOnly)
        for (const auto& r : sc->regions)
            for (const auto& l : r.loops) {
                if (contour && !onContour(l)) continue;
                Primitive p;
                p.kind = PrimitiveKind::Polyline;
                p.closed = true;
                for (const auto& q : l) p.points.push_back(toSheet(q));
                p.lineType = LineType::Solid;
                p.weight = v.superimposed() ? Weight::Thin : Weight::Thick;
                p.role = prefix + "visible";
                prims.push_back(std::move(p));
            }
    if (sectionOnly && sc && !sc->bodies.empty()) {
        const auto fps = detail::holeFootprints(models.kernel(), *bodies, rv->cut->origin, rv->cut->normal, f);
        if (!fps.empty()) {
            auto r = models.projection(sc->bodies, dir, {chordTol});
            if (!r) {
                if (r.error().code == VIEW_PENDING) out.pending.push_back(v.id());
                else out.errors.push_back({v.id(), r.error()});
                return;
            }
            std::vector<std::pair<Point2, Point2>> outline;
            for (const auto& reg : sc->regions)
                for (const auto& l : reg.loops)
                    for (size_t i = 0; i < l.size(); ++i) outline.emplace_back(l[i], l[(i + 1) % l.size()]);
            const auto onOutline = withoutCurvesOnSegments(std::make_shared<const kernel::HlrProjection>(**r), outline);
            std::vector<kernel::ViewCurve> keep;
            for (const auto& c : onOutline->visible)
                if (detail::curveInFootprints(c, fps)) keep.push_back(c);
            emit(keep, LineType::Solid, Weight::Thick, "visible");
        }
    }
    if (v.kind() == "section" && v.overlay() && rv->cut && !sectionOnly && !v.superimposed() && !rv->cut->broken && rv->cut->path.size() < 3 && sc) {
        auto front = models.sectionCut(*bodies, kernel::ViewDirection{-f.n, f.u}, rv->cut->origin, {chordTol});
        if (!front) {
            if (front.error().code == VIEW_PENDING) out.pending.push_back(v.id());
            else out.errors.push_back({v.id(), front.error()});
            return;
        }
        if (!(*front)->bodies.empty()) {
            auto r = models.projection((*front)->bodies, dir, {chordTol});
            if (!r) {
                if (r.error().code == VIEW_PENDING) out.pending.push_back(v.id());
                else out.errors.push_back({v.id(), r.error()});
                return;
            }
            std::vector<std::pair<Point2, Point2>> outline;
            for (const auto& reg : sc->regions)
                for (const auto& l : reg.loops)
                    for (size_t i = 0; i < l.size(); ++i) outline.emplace_back(l[i], l[(i + 1) % l.size()]);
            const auto kept = withoutCurvesOnSegments(*r, outline);
            emit(kept->visible, LineType::DashDotThick, Weight::Thick, "overlay");
        }
    }
    if (!v.flatMarks().empty() && !sectionOnly && v.kind() != "detail" && modelState) {
        const kernel::Kernel& K = models.kernel();
        for (const auto& name : v.flatMarks()) {
            const auto af = detail::resolveAnnotationFace(K, *modelState, name);
            if (!af) {
                out.warnings.push_back({v.id(), Error("DRAWING_FLAT_MARK_LOST").with("id", v.id()).with("face", name)});
                continue;
            }
            std::vector<Point2> corners;
            if (af->surface.kind == kernel::SurfaceInfo::Kind::Plane && af->normal.dot(f.n) >= FLAT_MARK_FACING) {
                const auto& fe = modelState->names.faces.at(size_t(af->entry));
                const kernel::Shape& shape = modelState->bodies.at(size_t(fe.body)).shape;
                std::vector<Point2> pts;
                for (int e : kernel::topology(K).faceEdges(shape, fe.face)) {
                    const auto [v0, v1] = kernel::topology(K).edgeVertices(shape, e);
                    for (int vi : {v0, v1})
                        if (vi >= 0) {
                            const Point3 P = kernel::measure(K).vertexPoint(shape, vi);
                            pts.push_back(toSheet(Point2(P.dot(f.r), P.dot(f.u))));
                        }
                }
                corners = detail::flatMarkCorners(pts);
            }
            if (corners.size() != 4) {
                out.warnings.push_back({v.id(), Error("DRAWING_FLAT_MARK_BAD").with("id", v.id()).with("face", name)});
                continue;
            }
            prims.push_back(makeLine(corners[0], corners[2], LineType::Solid, Weight::Thin, prefix + "flatMark"));
            prims.push_back(makeLine(corners[1], corners[3], LineType::Solid, Weight::Thin, prefix + "flatMark"));
        }
    }
    if (v.kind() == "base" && v.frameScheme()) {
        prims.clear();
        if (modelState) appendFrameScheme(*modelState, f.r, f.u, toSheet, prefix, prims);
    }
    if (v.kind() == "base" && v.kinematicScheme()) {
        prims.clear();
        if (const regen::AssemblyPtr as = models.modelAssembly(base.refFile(), regen::viewModelKeyElement(base))) {
            std::vector<KinematicDrive> drives;
            if (const doc::Element* el = viewModelElement(d, base, &models))
                for (const auto& ms : el->motions())
                    for (const auto& dv : ms.def().value("drives", Json::array())) {
                        if (!dv.contains("mate")) continue;
                        const std::string mid = dv["mate"].get<std::string>();
                        std::string coord = dv.value("coord", std::string());
                        if (coord.empty()) {
                            coord = "angle";
                            for (const auto& m : el->mates())
                                if (m.id() == mid) {
                                    const auto cs = doc::mateCoordinates(m.type(), m.kind());
                                    if (!cs.empty()) coord = cs.front();
                                }
                        }
                        drives.push_back({mid, coord.rfind("angle", 0) == 0 || coord == "value"});
                    }
            appendKinematicPairs(*as, drives, f.r, f.u, toSheet, prefix, prims);
        }
        if (modelState) {
            detail::appendDrives(modelState->drives, f, toSheet, k, true, prefix + "scheme", prims);
            const doc::Document* md = viewModelDocument(d, base, &models);
            detail::appendSchemeParts(md ? *md : d, *modelState, f, toSheet, k, prefix + "scheme", prims);
        }
    }
    if (!breaks.empty()) prims = breakPrimitives(std::move(prims), breaks, prefix + "break");
    if (!v.clip().empty() && v.kind() != "detail") {
        std::vector<Point2> poly;
        for (const auto& q : v.clip()) poly.push_back(applyBreaks(breaks, toSheet(Point2(q[0], q[1]))));
        if (poly.size() < 3 || std::abs(geom2::signedArea(poly)) < 1e-9 || !simplePolygon(poly)) {
            out.warnings.push_back({v.id(), Error("DRAWING_CLIP_BAD").with("id", v.id())});
        } else {
            std::vector<Primitive> clipped;
            for (const auto& p : prims) clipToPolygon(p, poly, clipped);
            prims = std::move(clipped);
            Primitive b;
            b.kind = PrimitiveKind::Polyline;
            b.closed = true;
            b.points = poly;
            b.lineType = LineType::Wavy;
            b.weight = Weight::Thin;
            b.role = prefix + "clipBoundary";
            prims.push_back(std::move(b));
        }
    }
    if (!v.half().empty() && v.kind() != "detail") {
        Eigen::AlignedBox2d vb;
        for (const auto& p : prims)
            if (p.kind != PrimitiveKind::Image && p.role == prefix + "visible") {
                std::vector<Primitive> one{p};
                vb.extend(detail::primitivesBox(one));
            }
        if (!vb.isEmpty()) {
            const int ax = v.half() == "left" || v.half() == "right" ? 0 : 1;
            const double sgn = v.half() == "left" || v.half() == "bottom" ? 1.0 : -1.0;
            const double s0 = (vb.min()[ax] + vb.max()[ax]) / 2, g = s0 + sgn * std::max(0.0, v.halfExtra());
            Point2 lo = vb.min() - Point2(HALF_MARGIN_MM, HALF_MARGIN_MM), hi = vb.max() + Point2(HALF_MARGIN_MM, HALF_MARGIN_MM);
            (sgn > 0 ? hi : lo)[ax] = g;
            const std::vector<Point2> poly{lo, Point2(hi.x(), lo.y()), hi, Point2(lo.x(), hi.y())};
            std::vector<Primitive> clipped;
            for (const auto& p : prims) clipToPolygon(p, poly, clipped);
            prims = std::move(clipped);
            auto at = [ax](double across, double along) {
                Point2 q;
                q[ax] = across;
                q[1 - ax] = along;
                return q;
            };
            prims.push_back(makeLine(at(s0, vb.min()[1 - ax] - CENTERLINE_OVERSHOOT_MM), at(s0, vb.max()[1 - ax] + CENTERLINE_OVERSHOOT_MM),
                                     LineType::DashDot, Weight::Thin, prefix + "halfAxis"));
            if (v.halfExtra() > 0)
                prims.push_back(makeLine(at(g, vb.min()[1 - ax]), at(g, vb.max()[1 - ax]), LineType::Wavy, Weight::Thin, prefix + "halfBreak"));
        }
    }
    if (rv->center) {
        const double R = rv->radius * k;
        std::vector<Primitive> clipped;
        for (const auto& p : prims) detail::clipToCircle(p, pos, R, clipped);
        prims = std::move(clipped);
        Primitive b;
        b.kind = PrimitiveKind::Circle;
        b.center = pos;
        b.radius = R;
        b.lineType = LineType::Wavy;
        b.role = prefix + "boundary";
        prims.push_back(std::move(b));
    }
    const bool auxScaleOnly = v.kind() == "auxiliary" && !detail::auxiliaryDesignated(v);
    if ((v.kind() == "section" && !v.noDesignation() && !v.noLetters() && !v.superimposed()) || v.kind() == "detail" || v.kind() == "auxiliary") {
        const std::string L = letterOf(v.id());
        std::string label;
        if (v.kind() == "auxiliary") {
            label = L;
            if (v.rotated()) label += " \xE2\x9F\xB3";
            if (v.rotated() && v.showAngle() && rv) label += " " + angleText(std::abs(rv->auxTurn), drawingDecimalSeparator(drawing));
            if (v.scale())
                if (const auto sv = doc::scaleValue(*v.scale()); sv && *sv != sheetScale)
                    label += (auxScaleOnly ? "(" : " (") + detail::scaleText(*v.scale()) + ")";
        } else if (v.kind() == "section") {
            label = L + "\xE2\x80\x93" + L;
            if (rv && rv->line && !v.noRotate() && std::min(std::abs(rv->line->d.x()), std::abs(rv->line->d.y())) > SECTION_ROTATED_TOL)
                label += " \xE2\x9F\xB3";
            if (v.scale())
                if (const auto sv = doc::scaleValue(*v.scale()); sv && *sv != sheetScale) label += " (" + detail::scaleText(*v.scale()) + ")";
        } else {
            label = L + " (" + detail::scaleText(v.scale().value_or(sheet.scale())) + ")";
        }
        std::vector<Primitive> lines;
        for (const auto& p : prims)
            if (p.kind != PrimitiveKind::Image) lines.push_back(p);
        const auto bb = detail::primitivesBox(lines);
        const Point2 at = bb.isEmpty() ? pos : Point2(bb.center().x(), bb.max().y() + LABEL_GAP_MM);
        if (!label.empty()) prims.push_back(makeText(at, label, DESIGNATION_TEXT_MM, "center bottom", prefix + "label"));
    } else if (v.kind() == "base") {
        const bool sign = v.flat() && drawingStandard(drawing) == font::DrawingStandard::Gost;
        std::string scaleLabel;
        if (v.scale())
            if (const auto sv = doc::scaleValue(*v.scale()); sv && std::abs(*sv - sheetScale) > 1e-12)
                scaleLabel = "(" + detail::scaleText(*v.scale()) + ")";
        if (std::string L = letterOf(v.id()); !L.empty()) {
            if (detail::modelSectionMark(d, sheet, v, models)) L += "\xE2\x80\x93" + letterOf(v.id());
            scaleLabel = scaleLabel.empty() ? L : L + " " + scaleLabel;
        }
        if (v.posLabel()) {
            if (const auto n = itemNumber ? itemNumber(v.refElement()) : std::nullopt) {
                const std::string P = "\xD0\x9F\xD0\xBE\xD0\xB7. " + *n;
                scaleLabel = scaleLabel.empty() ? P : P + " " + scaleLabel;
            } else {
                out.warnings.push_back({v.id(), Error("DRAWING_POS_LABEL_LOST").with("id", v.id())});
            }
        }
        if (sign || !scaleLabel.empty()) {
            std::vector<Primitive> lines;
            for (const auto& p : prims)
                if (p.kind != PrimitiveKind::Image) lines.push_back(p);
            const auto bb = detail::primitivesBox(lines);
            const Point2 at = bb.isEmpty() ? pos : Point2(bb.center().x(), bb.max().y() + LABEL_GAP_MM);
            const double D = FLAT_SIGN_DIAMETER_MM, R = D / 2;
            const double signW = sign ? 1.5 * D : 0;
            const double textW = scaleLabel.empty() ? 0 : textWidthOrEstimate(scaleLabel, DESIGNATION_TEXT_MM);
            const double gap = sign && !scaleLabel.empty() ? FLAT_SIGN_GAP_MM : 0;
            const double left = at.x() - (signW + gap + textW) / 2;
            const std::string role = prefix + "label";
            if (sign) {
                const Point2 c(left + R, at.y() + R);
                Primitive circle;
                circle.kind = PrimitiveKind::Circle;
                circle.center = c;
                circle.radius = R;
                circle.role = role;
                prims.push_back(std::move(circle));
                const Point2 a(c.x(), c.y() - R), tip(c.x() + D, c.y() - R);
                prims.push_back(makeLine(a, tip, LineType::Solid, Weight::Thin, role));
                const double al = FLAT_SIGN_ARROW_MM;
                prims.push_back(makeLine(tip, tip + Point2(-al, 0.5 * al), LineType::Solid, Weight::Thin, role));
                prims.push_back(makeLine(tip, tip + Point2(-al, -0.5 * al), LineType::Solid, Weight::Thin, role));
            }
            if (!scaleLabel.empty())
                prims.push_back(makeText(Point2(left + signW + gap, at.y()), scaleLabel, DESIGNATION_TEXT_MM, "left bottom", role));
        }
    } else if (v.kind() == "projected") {
        if (const std::string L = letterOf(v.id()); !L.empty()) {
            std::vector<Primitive> lines;
            for (const auto& p : prims)
                if (p.kind != PrimitiveKind::Image) lines.push_back(p);
            const auto bb = detail::primitivesBox(lines);
            const Point2 at = bb.isEmpty() ? pos : Point2(bb.center().x(), bb.max().y() + LABEL_GAP_MM);
            prims.push_back(makeText(at, L, DESIGNATION_TEXT_MM, "center bottom", prefix + "label"));
        }
    }
    for (auto& p : prims) out.primitives.push_back(std::move(p));
}

}

bool contract::sectionMissesModelBox(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider& models) {
    const int vi = sheet.viewIndex(viewId);
    if (vi < 0 || sheet.views()[size_t(vi)].kind() != "section") return false;
    auto rv = resolve(sheet, viewId, doc::scaleValue(sheet.scale()).value_or(1.0), &models);
    if (!rv || !rv->cut || rv->cut->path.size() > 2 || rv->cut->broken) return false;
    auto bodies = viewModelBodies(models, *rv->base, doc::viewSectionsList(sheet, viewId));
    if (!bodies) return false;
    BBox3 box;
    for (const auto& b : *bodies) regen::extendPlaced(box, kernel::measure(models.kernel()).bbox(b.shape), b.motion);
    if (box.isEmpty()) return false;
    const double tol = 1e-9 * std::max(1.0, box.diagonal().norm());
    bool above = false, below = false;
    for (int c = 0; c < 8; ++c) {
        const Point3 p((c & 1) ? box.max().x() : box.min().x(), (c & 2) ? box.max().y() : box.min().y(), (c & 4) ? box.max().z() : box.min().z());
        const double sd = (p - rv->cut->origin).dot(rv->cut->normal);
        above = above || sd > -tol;
        below = below || sd < tol;
    }
    return !(above && below);
}

namespace detail {

std::optional<RelationTarget> relationTarget(const doc::Element& drawing, const doc::Sheet& sheet, const doc::DrawingView& v) {
    const double sheetScale = doc::scaleValue(sheet.scale()).value_or(1.0);
    const doc::Sheet* tSheet = nullptr;
    const doc::DrawingView* target = nullptr;
    if (v.kind() == "projected") {
        const auto self = resolve(sheet, v.id(), sheetScale);
        const auto p = resolve(sheet, v.parent(), sheetScale);
        if (!self || !p) return std::nullopt;
        const bool first = projectionMethod(drawing) == ProjectionMethod::First;
        const bool vertical = v.direction() == "top" || v.direction() == "bottom";
        double side = 0;
        if (v.direction() == "top") side = first ? -1 : 1;
        else if (v.direction() == "bottom") side = first ? 1 : -1;
        else if (v.direction() == "left") side = first ? 1 : -1;
        else if (v.direction() == "right") side = first ? -1 : 1;
        const double delta = vertical ? self->pos.y() - p->pos.y() : self->pos.x() - p->pos.x();
        if (side == 0 || delta * side >= 0) return std::nullopt;
        const int pi = sheet.viewIndex(v.parent());
        if (pi < 0) return std::nullopt;
        tSheet = &sheet;
        target = &sheet.views()[size_t(pi)];
    } else if (v.kind() == "base" && !v.flat() && !v.exploded() && !v.frameScheme() && !v.kinematicScheme() &&
               (v.orientation() == "top" || v.orientation() == "bottom" || v.orientation() == "left" || v.orientation() == "right" ||
                v.orientation() == "back")) {
        auto find = [&](const doc::Sheet& sh) {
            for (const auto& w : sh.views())
                if (w.kind() == "base" && w.orientation() == "front" && !w.flat() && !w.exploded() && !w.frameScheme() && !w.kinematicScheme() && w.id() != v.id() &&
                    w.refFile() == v.refFile() && w.refElement() == v.refElement()) {
                    tSheet = &sh;
                    target = &w;
                    return true;
                }
            return false;
        };
        if (!find(sheet))
            for (const auto& sh : drawing.sheets())
                if (sh.id() != sheet.id() && find(sh)) break;
        if (!target) return std::nullopt;
    } else {
        return std::nullopt;
    }
    const auto self = resolve(sheet, v.id(), sheetScale);
    const auto tr = resolve(*tSheet, target->id(), doc::scaleValue(tSheet->scale()).value_or(1.0));
    if (!self || !tr) return std::nullopt;
    const Vec3& n = self->frame.n;
    const Point2 t(-n.dot(tr->frame.r), -n.dot(tr->frame.u));
    if (t.norm() < AUX_MIN_DIR) return std::nullopt;
    return RelationTarget{tSheet->id(), target->id(), Point2(t.normalized())};
}

std::optional<ModelSectionMark> modelSectionMark(const doc::Document& d, const doc::Sheet& sheet, const doc::DrawingView& v,
                                                 const ModelProvider& models) {
    if (v.kind() != "base" || v.noDesignation() || !v.refFile().empty() || v.flat() || v.exploded() || v.frameScheme() || v.kinematicScheme() || v.orientation() == "iso") return std::nullopt;
    const int mi = d.elementIndex(v.refElement());
    if (mi < 0) return std::nullopt;
    const doc::Element& model = d.elements()[size_t(mi)];
    const auto ids = doc::effectiveViewSections(model, doc::viewSectionsList(sheet, v.id()));
    if (ids.empty()) return std::nullopt;
    const double sheetScale = doc::scaleValue(sheet.scale()).value_or(1.0);
    const auto self = resolve(sheet, v.id(), sheetScale);
    if (!self) return std::nullopt;
    auto st = models.model(v.refFile(), v.refElement());
    if (!st || !*st) return std::nullopt;
    const regen::AssemblyPtr as = models.modelAssembly(v.refFile(), v.refElement());
    const regen::SectionModel sm = as ? regen::SectionModel::ofAssembly(*as, st->get()) : regen::SectionModel::ofPart(**st);
    for (const auto& id : ids) {
        const auto it = std::find_if(model.sections().begin(), model.sections().end(), [&](const doc::Section& x) { return x.id == id; });
        if (it == model.sections().end() || !it->plane) continue;
        const auto pl = regen::sectionPlaneFromRef(models.kernel(), sm, d, *it);
        if (!pl) continue;
        const Vec3 N = pl->normal.normalized();
        if (std::abs(std::abs(N.dot(self->frame.n)) - 1) > MODEL_SECTION_PARALLEL_TOL) continue;
        for (const auto& w : sheet.views()) {
            if (w.id() == v.id() || (w.kind() != "base" && w.kind() != "projected")) continue;
            const auto rw = resolve(sheet, w.id(), sheetScale);
            if (!rw || !rw->base || rw->base->refFile() != v.refFile() || rw->base->refElement() != v.refElement()) continue;
            if (std::abs(N.dot(rw->frame.n)) > MODEL_SECTION_PARALLEL_TOL) continue;
            return ModelSectionMark{w.id(), pl->origin, N};
        }
        return std::nullopt;
    }
    return std::nullopt;
}

}

std::optional<std::vector<Primitive>> viewDrawnLines(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                     const std::string& viewId, const ModelProvider& models) {
    const int vi = sheet.viewIndex(viewId);
    if (vi < 0) return std::nullopt;
    SheetGraphics g;
    appendView(d, drawing, sheet, sheet.views()[size_t(vi)], models, {}, true, g);
    if (!g.pending.empty() || !g.errors.empty()) return std::nullopt;
    const std::string prefix = "view:" + viewId + ":";
    std::vector<Primitive> out;
    for (auto& p : g.primitives) {
        if (p.role.rfind(prefix, 0) != 0) continue;
        const std::string cls = p.role.substr(prefix.size());
        if (cls == "visible" || cls == "hidden" || cls == "tangent") out.push_back(std::move(p));
    }
    return out;
}

void appendViews(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models, SheetGraphics& out,
                 const ViewItemNumber& itemNumber) {
    const double sheetScale = doc::scaleValue(sheet.scale()).value_or(1.0);
    const auto letters = viewLetters(d, drawing, &models);
    auto letterOf = [&](const std::string& id) {
        const auto it = letters.find(id);
        return it == letters.end() ? std::string() : it->second;
    };
    for (const auto& v : sheet.views()) appendView(d, drawing, sheet, v, models, letters, false, out, itemNumber);
    for (const auto& v : sheet.views()) {
        const std::string L = letterOf(v.id());
        if (L.empty() || v.kind() != "base") continue;
        const auto mk = detail::modelSectionMark(d, sheet, v, models);
        if (!mk) continue;
        const auto pl = std::find_if(out.placements.begin(), out.placements.end(), [&](const ViewPlacement& p) { return p.view == mk->neighbor; });
        const auto rw = resolve(sheet, mk->neighbor, sheetScale);
        const auto rv = resolve(sheet, v.id(), sheetScale);
        if (pl == out.placements.end() || !rw || !rv) continue;
        const std::string prefix = "view:" + mk->neighbor + ":";
        std::vector<Primitive> lines;
        for (const auto& p : out.primitives)
            if (p.role.rfind(prefix, 0) == 0 && p.kind != PrimitiveKind::Image && p.role != prefix + "viewArrow" && p.role != prefix + "label" &&
                p.role != prefix + "sectionLine")
                lines.push_back(p);
        const auto bb = detail::primitivesBox(lines);
        if (bb.isEmpty()) continue;
        const Frame& fw = rw->frame;
        const Point2 Nw(mk->normal.dot(fw.r), mk->normal.dot(fw.u));
        if (Nw.norm() < AUX_MIN_DIR) continue;
        const Point2 dd = Point2(-Nw.y(), Nw.x()).normalized();
        const Point2 c = pl->toSheet(Point2(mk->origin.dot(fw.r), mk->origin.dot(fw.u)));
        double t0 = -1e300, t1 = 1e300;
        bool hit = true;
        for (int a = 0; a < 2 && hit; ++a) {
            if (std::abs(dd[a]) < 1e-12) {
                hit = c[a] >= bb.min()[a] && c[a] <= bb.max()[a];
                continue;
            }
            double lo = (bb.min()[a] - c[a]) / dd[a], hi = (bb.max()[a] - c[a]) / dd[a];
            if (lo > hi) std::swap(lo, hi);
            t0 = std::max(t0, lo), t1 = std::min(t1, hi);
        }
        if (!hit || !(t1 > t0)) continue;
        Point2 s(-rv->frame.n.dot(fw.r), -rv->frame.n.dot(fw.u));
        if (s.norm() < AUX_MIN_DIR) s = -Nw;
        s.normalize();
        const std::string role = prefix + "sectionLine";
        appendSectionEnd(c + t0 * dd, -dd, s, dd, L, role, out.primitives);
        appendSectionEnd(c + t1 * dd, dd, s, dd, L, role, out.primitives);
    }
    for (const auto& sh : drawing.sheets())
        for (const auto& w : sh.views()) {
            if (w.kind() != "base" && w.kind() != "projected") continue;
            const std::string L = letterOf(w.id());
            if (L.empty()) continue;
            const auto rt = detail::relationTarget(drawing, sh, w);
            if (!rt || rt->sheet != sheet.id()) continue;
            const std::string prefix = "view:" + rt->view + ":";
            std::vector<Primitive> lines;
            for (const auto& p : out.primitives)
                if (p.role.rfind(prefix, 0) == 0 && p.kind != PrimitiveKind::Image && p.role != prefix + "viewArrow" && p.role != prefix + "label")
                    lines.push_back(p);
            const auto bb = detail::primitivesBox(lines);
            if (bb.isEmpty()) continue;
            const Point2 t = rt->t, nu(-t.y(), t.x()), c = bb.center();
            const double reach = std::abs(t.x()) * bb.sizes().x() / 2 + std::abs(t.y()) * bb.sizes().y() / 2;
            const Point2 T = c - (reach + VIEW_ARROW_GAP_MM) * t, B = T - SECTION_ARROW_LEN_MM * t;
            const std::string role = prefix + "viewArrow";
            out.primitives.push_back(makeLine(B, T, LineType::Solid, Weight::Thin, role));
            Primitive head;
            head.kind = PrimitiveKind::Polyline;
            head.closed = true;
            head.points = {T, T - VIEW_ARROW_HEAD_LEN_MM * t + VIEW_ARROW_HEAD_HALF_MM * nu, T - VIEW_ARROW_HEAD_LEN_MM * t - VIEW_ARROW_HEAD_HALF_MM * nu};
            head.filled = true;
            head.role = role;
            out.primitives.push_back(std::move(head));
            out.primitives.push_back(makeText(B - 0.8 * DESIGNATION_TEXT_MM * t, L, DESIGNATION_TEXT_MM, "center middle", role));
        }
    for (const auto& v : sheet.views()) {
        if (v.kind() == "auxiliary") {
            if (!detail::auxiliaryDesignated(v)) continue;
            const auto pl = std::find_if(out.placements.begin(), out.placements.end(), [&](const ViewPlacement& p) { return p.view == v.parent(); });
            const auto rv = resolve(sheet, v.id(), sheetScale, &models);
            if (pl == out.placements.end() || !rv || !rv->auxAt) continue;
            const std::string role = "view:" + v.parent() + ":auxArrow";
            const Point2 t = rv->auxDir, nu(-t.y(), t.x());
            const Point2 T = pl->toSheet(*rv->auxAt) - AUX_ARROW_GAP_MM * t, B = T - SECTION_ARROW_LEN_MM * t;
            out.primitives.push_back(makeLine(B, T, LineType::Solid, Weight::Thin, role));
            Primitive head;
            head.kind = PrimitiveKind::Polyline;
            head.closed = true;
            head.points = {T, T - VIEW_ARROW_HEAD_LEN_MM * t + VIEW_ARROW_HEAD_HALF_MM * nu, T - VIEW_ARROW_HEAD_LEN_MM * t - VIEW_ARROW_HEAD_HALF_MM * nu};
            head.filled = true;
            head.role = role;
            out.primitives.push_back(std::move(head));
            out.primitives.push_back(makeText(B - 0.8 * DESIGNATION_TEXT_MM * t, letterOf(v.id()), DESIGNATION_TEXT_MM, "center middle", role));
            continue;
        }
        if (v.kind() != "section" && v.kind() != "detail") continue;
        const auto pl = std::find_if(out.placements.begin(), out.placements.end(), [&](const ViewPlacement& p) { return p.view == v.parent(); });
        if (pl == out.placements.end()) continue;
        if (v.kind() == "section" && v.noDesignation()) continue;
        if (v.kind() == "section") {
            const auto rv = resolve(sheet, v.id(), sheetScale, &models);
            auto sl = rv && rv->line ? rv->line : sectionLine(v);
            if (sl && rv && rv->cut && rv->cut->broken) {
                const std::string role = "view:" + v.parent() + ":sectionLine";
                const auto& c = *rv->cut;
                appendSectionEnd(pl->toSheet(c.path[0]), -c.d, c.s, c.d, letterOf(v.id()), role, out.primitives);
                appendSectionEnd(pl->toSheet(c.path[2]), c.d1, c.s1, c.d1, letterOf(v.id()), role, out.primitives);
                const Point2 Ps = pl->toSheet(c.path[1]);
                for (const Point2& Q : {c.path[0], c.path[2]})
                    out.primitives.push_back(makeLine(Ps, Ps + SECTION_STEP_STROKE_MM * (Q - c.path[1]).normalized(), LineType::Solid, Weight::Thick, role));
                continue;
            }
            std::vector<Point2> pth;
            if (rv && rv->cut && rv->cut->path.size() >= 3) pth = rv->cut->path;
            else
                for (const auto& q : v.path()) pth.emplace_back(q[0], q[1]);
            if (sl && pth.size() >= 3) {
                sl->p2 = pth.back();
                const std::string role = "view:" + v.parent() + ":sectionLine";
                for (size_t i = 1; i + 1 < pth.size(); ++i) {
                    const Point2 P = pth[i], A = pth[i - 1], B = pth[i + 1];
                    const Point2 Ps = pl->toSheet(P);
                    for (const Point2& Q : {A, B})
                        if ((Q - P).norm() > 0)
                            out.primitives.push_back(makeLine(Ps, Ps + SECTION_STEP_STROKE_MM * (Q - P).normalized(), LineType::Solid, Weight::Thick, role));
                }
            }
            if (sl) appendSectionLine(*sl, *pl, letterOf(v.id()), "view:" + v.parent() + ":sectionLine", out.primitives);
        } else if (v.radius() > 0) {
            const auto rv = resolve(sheet, v.id(), sheetScale, &models);
            const Point2 center = rv && rv->center ? *rv->center : Point2(v.center()[0], v.center()[1]);
            appendDetailMark(v, center, *pl, letterOf(v.id()), "view:" + v.parent() + ":detailMark", out.primitives);
        }
    }
}

Result<ViewTriad> contract::viewTriad(const doc::Sheet& sheet, const std::string& viewId) {
    if (sheet.viewIndex(viewId) < 0) return Error("DRAWING_VIEW_PARENT_NOT_FOUND").with("id", viewId);
    auto rv = resolve(sheet, viewId, 1.0);
    if (!rv) return rv.error();
    ViewTriad t;
    t.base = rv->base;
    t.n = rv->frame.n;
    t.u = rv->frame.u;
    t.r = rv->frame.r;
    if (rv->cut) {
        t.cutOrigin = rv->cut->origin;
        t.sectionOnly = rv->cut->sectionOnly;
    }
    return t;
}

std::vector<std::pair<Point2, double>> detailCircles(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider* models) {
    std::vector<std::pair<Point2, double>> out;
    std::string id = viewId;
    for (int guard = 0; guard < 64 && !id.empty(); ++guard) {
        const int vi = sheet.viewIndex(id);
        if (vi < 0) break;
        const doc::DrawingView& v = sheet.views()[size_t(vi)];
        if (v.kind() != "detail") break;
        const auto rv = resolve(sheet, id, 1.0, models);
        out.emplace_back(rv && rv->center ? *rv->center : Point2(v.center()[0], v.center()[1]), v.radius());
        id = v.parent();
    }
    return out;
}

bool insideDetailCircles(const doc::Sheet& sheet, const std::string& viewId, const Point2& q, const ModelProvider* models) {
    for (const auto& [c, r] : detailCircles(sheet, viewId, models))
        if ((q - c).norm() > r + DETAIL_CIRCLE_EPS_MM) return false;
    return true;
}

Result<ViewMapping> viewMapping(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider& models) {
    if (sheet.viewIndex(viewId) < 0) return Error("DRAWING_VIEW_PARENT_NOT_FOUND").with("id", viewId);
    auto rv = resolve(sheet, viewId, doc::scaleValue(sheet.scale()).value_or(1.0), &models);
    if (!rv) return rv.error();
    auto bodies = wholeModelBodies(models, *rv->base);
    if (!bodies) return bodies.error();
    ViewMapping m;
    m.base = rv->base;
    m.n = rv->frame.n;
    m.u = rv->frame.u;
    m.r = rv->frame.r;
    m.scale = rv->scale;
    if (rv->cut) m.cutOrigin = rv->cut->origin;
    Point2 anchor(0, 0);
    if (rv->center) {
        anchor = *rv->center;
    } else {
        BBox3 box;
        for (const auto& b : *bodies) {
            regen::extendPlaced(box, kernel::measure(models.kernel()).bbox(b.shape), b.motion);
        }
        if (!box.isEmpty()) anchor = m.toView(box.center());
    }
    m.offset = rv->pos - m.scale * anchor;
    m.breaks = sheetBreaks(sheet, viewId, m.offset, m.scale);
    return m;
}

Point2 contract::applyBreaks(const std::vector<SheetBreak>& breaks, Point2 p) {
    for (const auto& b : breaks) {
        double& c = p[b.axis];
        if (c >= b.to) c -= b.shift;
        else if (c > b.from) c = b.from;
    }
    return p;
}

Point2 contract::unapplyBreaks(const std::vector<SheetBreak>& breaks, Point2 p) {
    for (auto it = breaks.rbegin(); it != breaks.rend(); ++it) {
        double& c = p[it->axis];
        if (c >= it->to - it->shift) c += it->shift;
        else if (c > it->from) c = it->from;
    }
    return p;
}

std::vector<doc::ViewBreak> viewBreaks(const doc::Sheet& sheet, const std::string& viewId) {
    const int vi = sheet.viewIndex(viewId);
    if (vi < 0) return {};
    const doc::DrawingView& v = sheet.views()[size_t(vi)];
    if (v.kind() == "detail") return {};
    std::vector<doc::ViewBreak> out;
    if (v.kind() == "projected") {
        const std::string shared = v.direction() == "top" || v.direction() == "bottom" ? "x" : "y";
        std::vector<std::string> chain{viewId};
        const doc::DrawingView* w = &v;
        while (w->kind() == "projected") {
            const int pi = sheet.viewIndex(w->parent());
            if (pi < 0 || std::find(chain.begin(), chain.end(), w->parent()) != chain.end()) break;
            chain.push_back(w->parent());
            w = &sheet.views()[size_t(pi)];
            if (w->kind() != "detail")
                for (const auto& b : viewBreaks(sheet, w->id()))
                    if (b.dir() == shared) out.push_back(b);
            break;
        }
    }
    out.insert(out.end(), v.breaks().begin(), v.breaks().end());
    return out;
}

std::vector<SheetBreak> sheetBreaks(const doc::Sheet& sheet, const std::string& viewId, const Point2& offset, double scale,
                                    std::vector<ViewError>* warnings) {
    const auto bs = viewBreaks(sheet, viewId);
    std::vector<SheetBreak> out;
    for (int axis = 0; axis < 2; ++axis) {
        std::vector<std::pair<const doc::ViewBreak*, size_t>> list;
        for (size_t i = 0; i < bs.size(); ++i)
            if ((bs[i].dir() == "y") == (axis == 1)) list.emplace_back(&bs[i], i);
        std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first->from() < b.first->from(); });
        std::vector<SheetBreak> ax;
        double prevTo = -std::numeric_limits<double>::infinity();
        for (const auto& [b, i] : list) {
            if (!(b->to() - b->from() >= DRAWING_MIN_LINE) || b->from() < prevTo) {
                if (warnings) warnings->push_back({viewId, Error("DRAWING_BREAK_BAD").with("id", viewId).with("index", double(i))});
                continue;
            }
            prevTo = b->to();
            SheetBreak s;
            s.axis = axis;
            s.from = offset[axis] + scale * b->from();
            s.to = offset[axis] + scale * b->to();
            s.shift = (s.to - s.from) - BREAK_GAP_MM;
            s.zigzag = b->style() == "zigzag";
            ax.push_back(s);
        }
        out.insert(out.end(), ax.rbegin(), ax.rend());
    }
    return out;
}

std::optional<double> contract::localSectionOffset(const doc::Sheet& sheet, const std::string& viewId, const std::string& otherId,
                                         const Point2& sheetPoint, const ModelProvider& models) {
    const auto t = viewTriad(sheet, viewId);
    const auto m = viewMapping(sheet, otherId, models);
    if (!t || !m || t->base != m->base || !t->base) return std::nullopt;
    if (std::abs(t->n.dot(m->n)) > 1e-6) return std::nullopt;
    auto bodies = wholeModelBodies(models, *t->base);
    if (!bodies) return std::nullopt;
    BBox3 box;
    for (const auto& b : *bodies) regen::extendPlaced(box, kernel::measure(models.kernel()).bbox(b.shape), b.motion);
    if (box.isEmpty()) return std::nullopt;
    const Point2 q = (sheetPoint - m->offset) / m->scale;
    const double xn = q.x() * m->r.dot(t->n) + q.y() * m->u.dot(t->n);
    return xn - box.center().dot(t->n);
}

}
