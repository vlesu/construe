// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_picker.h"
#include "app_sketch/drag_equal.h"
#include "app_widgets/text_box_api.h"

#include <limits>

#include "app_sketch/snap.h"
#include "app_widgets/theme.h"
#include "base_geom/geom2.h"
#include "api_sketch/sketch_ops.h"
#include "api_geometry/geometry.h"
#include "regen/part_model.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <functional>
#include <numbers>

namespace construe::app {

namespace {

bool isProjectedPoint(const SketchGeometry& g, const sketch::Entity& e) {
    if (e.type != sketch::EntityType::Projected) return false;
    const auto& pr = g.base().projections;
    const auto it = pr.find(e.id);
    return it != pr.end() && it->second.kind == sketch::Projection::Kind::Point;
}
template <class Collect>
void alignOnCurve(const SketchGeometry& g, Snap& out, const Point2& cursor, const QPointF& s, const Collect& collect) {
    Snap cand;
    collect(cursor, cand);
    if (!cand.alignX && !cand.alignY) return;
    const QPointF cs = g.toScreen(cursor);
    auto offset = [&](const Point2& target, int axis) {
        const QPointF ts = g.toScreen(target);
        return axis == 0 ? std::abs(ts.x() - cs.x()) : std::abs(ts.y() - cs.y());
    };
    std::vector<int> axes;
    if (cand.alignX) axes.push_back(0);
    if (cand.alignY) axes.push_back(1);
    if (axes.size() == 2 && offset(*cand.alignY, 1) < offset(*cand.alignX, 0)) std::swap(axes[0], axes[1]);
    for (int axis : axes) {
        const Point2 target = axis == 0 ? *cand.alignX : *cand.alignY;
        const auto q = curveAxisPoint(g, out.target, axis, target[axis], cursor);
        if (!q) continue;
        const QPointF qs = g.toScreen(*q);
        if (std::hypot(qs.x() - s.x(), qs.y() - s.y()) > SNAP_CURVE_PX) continue;
        out.at = *q;
        if (axis == 0) out.alignX = cand.alignX, out.alignXId = cand.alignXId, out.alignXSource = cand.alignXSource;
        else out.alignY = cand.alignY, out.alignYId = cand.alignYId, out.alignYSource = cand.alignYSource;
        return;
    }
}

}

std::optional<Point2> curveAxisPoint(const SketchGeometry& g, const std::string& curve, int axis, double value, const Point2& near) {
    const auto* e = g.data()->findEntity(curve);
    if (!e) return std::nullopt;
    std::optional<std::pair<Point2, Point2>> seg, arcEnds;
    std::optional<std::pair<Point2, double>> circ;
    if (e->type == sketch::EntityType::Line) seg = {{g.pointPos(e->p1), g.pointPos(e->p2)}};
    else if (e->type == sketch::EntityType::Circle) circ = {{g.pointPos(e->center), g.radius(*e)}};
    else if (e->type == sketch::EntityType::Arc) {
        const Point2 c = g.pointPos(e->center);
        circ = {{c, (g.pointPos(e->start) - c).norm()}};
        arcEnds = {{g.pointPos(e->start), g.pointPos(e->end)}};
    } else if (e->type == sketch::EntityType::Projected) {
        const auto it = g.base().projections.find(e->id);
        if (it == g.base().projections.end()) return std::nullopt;
        const auto& p = it->second;
        if (p.kind == sketch::Projection::Kind::Line) seg = {{Point2(p.x1, p.y1), Point2(p.x2, p.y2)}};
        else if (p.kind == sketch::Projection::Kind::Circle) circ = {{Point2(p.cx, p.cy), p.r}};
        else if (p.kind == sketch::Projection::Kind::Arc) {
            circ = {{Point2(p.cx, p.cy), (Point2(p.sx, p.sy) - Point2(p.cx, p.cy)).norm()}};
            arcEnds = {{Point2(p.sx, p.sy), Point2(p.ex, p.ey)}};
        } else return std::nullopt;
    } else return std::nullopt;
    const int o = 1 - axis;
    std::vector<Point2> pts;
    if (seg) {
        const Point2 a = seg->first, b = seg->second, dv = b - a;
        if (std::abs(dv[axis]) < 1e-12) return std::nullopt;
        const double t = (value - a[axis]) / dv[axis];
        if (t < 0 || t > 1) return std::nullopt;
        pts.push_back(a + t * dv);
    } else {
        const Point2 c = circ->first;
        const double r = circ->second, dd = value - c[axis];
        if (std::abs(dd) > r) return std::nullopt;
        const double h = std::sqrt(r * r - dd * dd);
        for (double sg : {-1.0, 1.0}) {
            Point2 q;
            q[axis] = value;
            q[o] = c[o] + sg * h;
            if (arcEnds) {
                const auto n = snap::nearestOnArc(c, arcEnds->first, arcEnds->second, q);
                if (!n || (*n - q).norm() > 1e-9 * std::max(1.0, r)) continue;
            }
            pts.push_back(q);
        }
    }
    std::optional<Point2> best;
    for (const auto& q : pts)
        if (!best || (q - near).norm() < (*best - near).norm()) best = q;
    return best;
}

bool alignMidAllowed(const Point2& a, const Point2& b) {
    const Point2 v = b - a;
    const double l = v.norm();
    if (l <= 0) return false;
    const double s = std::sin(ALIGN_MID_AXIS_TOL_DEG * std::numbers::pi / 180);
    return std::abs(v.x()) <= s * l || std::abs(v.y()) <= s * l;
}

namespace {

struct Nearest {
    double limit;
    double best = 0;
    int rank = 0;
    bool any = false;
    explicit Nearest(double l) : limit(l), best(l) {}
    bool better(double dd, int r) const {
        if (dd > limit) return false;
        if (!any || r == rank) return dd <= best;
        return r < rank ? dd <= best + SNAP_TIE_PX : dd < best - SNAP_TIE_PX;
    }
    void take(double dd, int r) { any = true, best = dd, rank = r; }
};

int bodyRank(size_t b, size_t nShown, size_t i) { return b < nShown ? 0 : 1 + int(b - nShown) * 1000000 + int(i); }

}

std::optional<Point2> curveMidpoint(const SketchGeometry& g, const std::string& curve) {
    const auto* d = g.data();
    const auto* e = d ? d->findEntity(curve) : nullptr;
    if (!e) return std::nullopt;
    if (e->type == sketch::EntityType::Line) return (g.pointPos(e->p1) + g.pointPos(e->p2)) / 2;
    if (e->type != sketch::EntityType::Arc) return std::nullopt;
    const Point2 c = g.pointPos(e->center), a = g.pointPos(e->start) - c, b = g.pointPos(e->end) - c;
    double sweep = geom2::ccwAngle(a, b);
    if (sweep <= 0) sweep += 2 * std::numbers::pi;
    const double r = a.norm(), t = std::atan2(a.y(), a.x()) + sweep / 2;
    return c + r * Point2(std::cos(t), std::sin(t));
}

DragSnap dragSnapAt(const SketchGeometry& g, const std::vector<DragSnapPoint>& points, const Point2& grab, const Point2& cursor,
                    const std::function<Snap(const QPointF&)>& snapAtScreen) {
    DragSnap out;
    out.target = cursor;
    int bestRank = 3;
    double bestDist = 0;
    for (const auto& dp : points) {
        const Point2 q = dp.start + (cursor - grab);
        const QPointF qs = g.toScreen(q);
        const Snap sn = snapAtScreen(qs);
        int rank = 3;
        if (sn.kind != Snap::Kind::None) rank = 0;
        else if (sn.alignX || sn.alignY || !sn.extLine.empty()) rank = 1;
        else if ((sn.at - q).norm() > 1e-12) rank = 2;
        if (rank == 3) continue;
        const QPointF ss = g.toScreen(sn.at);
        const double dist = std::hypot(ss.x() - qs.x(), ss.y() - qs.y());
        if (rank < bestRank || (rank == bestRank && dist < bestDist)) {
            bestRank = rank;
            bestDist = dist;
            out.snap = sn;
            out.point = dp.id;
            out.target = cursor + (sn.at - q);
        }
    }
    return out;
}

std::set<std::string> dragSnapExclude(const sketch::SketchData& d, const std::vector<std::string>& points) {
    std::set<std::string> pts(points.begin(), points.end());
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& c : d.constraints)
            if (c.type == "coincident" && c.refs.size() == 2 && pts.count(c.refs[0]) != pts.count(c.refs[1])) {
                pts.insert(c.refs[0]);
                pts.insert(c.refs[1]);
                grew = true;
            }
    }
    std::set<std::string> out = pts;
    for (const auto& e : d.entities)
        if (e.type != sketch::EntityType::Point)
            for (const auto& p : api::sketchops::curvePoints(e))
                if (pts.count(p)) {
                    out.insert(e.id);
                    break;
                }
    return out;
}

std::optional<DragEqual> dragEqualAt(const sketch::SketchData& d, const sketch::SolvedState& st, const std::vector<std::string>& points,
                                     const Point2& target, double absTol, double dirTolRad,
                                     const std::function<bool(const std::string&)>& skip) {
    std::set<std::string> pts;
    for (const auto& p : points) pts.insert(p);
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& c : d.constraints)
            if (c.type == "coincident" && c.refs.size() == 2 && pts.count(c.refs[0]) != pts.count(c.refs[1])) {
                pts.insert(c.refs[0]);
                pts.insert(c.refs[1]);
                grew = true;
            }
    }
    auto pos = [&](const std::string& id) -> std::optional<Point2> {
        const auto it = st.points.find(id);
        if (it == st.points.end()) return std::nullopt;
        return it->second;
    };
    std::optional<DragEqual> best;
    double bestGap = 0;
    auto offer = [&](const std::string& curve, bool radius, const Point2& fixed) {
        const Point2 v = target - fixed;
        const double len = v.norm();
        if (len <= 0) return;
        const auto m = api::sketchops::equalTarget(d, st, radius, len, absTol, {curve}, radius ? std::nullopt : std::optional<Point2>(v), dirTolRad);
        if (!m || (skip && skip(m->id))) return;
        const double gap = std::abs(len - m->value);
        if (best && gap >= bestGap) return;
        best = DragEqual{curve, m->id, radius, m->value, fixed + v / len * m->value};
        bestGap = gap;
    };
    for (const auto& e : d.entities) {
        if (e.type == sketch::EntityType::Line && pts.count(e.p1) != pts.count(e.p2)) {
            if (const auto fixed = pos(pts.count(e.p1) ? e.p2 : e.p1)) offer(e.id, false, *fixed);
        } else if (e.type == sketch::EntityType::Arc && (pts.count(e.start) || pts.count(e.end)) && !pts.count(e.center)) {
            if (const auto c = pos(e.center)) offer(e.id, true, *c);
        }
    }
    return best;
}

Snap snapAt(const SketchGeometry& g, const std::vector<DrawBody>& bodies, const QPointF& s, bool suppress,
            const std::set<std::string>& exclude, const std::vector<DrawBody>* extra, SelectionFilter filter,
            const std::set<std::string>& dismissed) {
    auto off = [&](const char* kind, const std::string& id, const std::string& source) {
        return !dismissed.empty() && dismissed.count(kind + snapTargetKey(id, source)) > 0;
    };
    static const std::vector<exchange::VertexPos> noVertices;
    static const std::vector<exchange::EdgePolylines> noEdges;
    const bool vertexOk = selectionFilterPasses(filter, PickTarget::Kind::Vertex);
    const bool edgeOk = selectionFilterPasses(filter, PickTarget::Kind::Edge);
    auto V = [&](const DrawBody& b) -> const std::vector<exchange::VertexPos>& { return vertexOk ? b.mesh.vertices : noVertices; };
    auto E = [&](const DrawBody& b) -> const std::vector<exchange::EdgePolylines>& { return edgeOk ? b.mesh.edges : noEdges; };
    std::vector<std::reference_wrapper<const DrawBody>> all(bodies.begin(), bodies.end());
    if (extra) all.insert(all.end(), extra->begin(), extra->end());
    const size_t nShown = bodies.size();
    const double planeTol = SNAP_PLANE_TOL;
    Snap out;
    const auto* d = g.data();
    if (!g.valid()) return out;
    if (const auto lp = g.toLocal(s)) out.at = *lp;
    if (suppress) return out;
    auto dist = [&](const Point2& q) {
        const QPointF ps = g.toScreen(q);
        return std::hypot(ps.x() - s.x(), ps.y() - s.y());
    };
    double best = SNAP_POINT_PX;
    const std::set<std::string> innerFormula = sketch::formulaPoles(*d, true);
    auto tryPoint = [&](const std::string& id) {
        if (exclude.count(id) || innerFormula.count(id) || off("point:", id, {})) return;
        const double dd = dist(g.pointPos(id));
        if (dd <= best) {
            best = dd;
            out.kind = Snap::Kind::Point;
            out.target = id;
            out.at = g.pointPos(id);
        }
    };
    tryPoint("origin");
    for (const auto& e : d->entities)
        if (e.type == sketch::EntityType::Point) tryPoint(e.id);
    best = out.kind == Snap::Kind::None ? SNAP_POINT_PX : best - 1e-9;
    for (const auto& e : d->entities)
        if (isProjectedPoint(g, e)) tryPoint(e.id);
    if (out.kind != Snap::Kind::None) return out;
    const Plane& pl = g.base().frame;
    auto local = [&](const float* p) { return pl.toLocal(Point3(p[0], p[1], p[2])); };
    {
        Nearest nv(SNAP_POINT_PX);
        for (size_t bi = 0; bi < all.size(); ++bi) {
            const DrawBody& b = all[bi];
            for (size_t i = 0; i < V(b).size(); ++i) {
                const auto& v = V(b)[i];
                if (!snap::pointInPlane(pl, Point3(v.position[0], v.position[1], v.position[2]), planeTol)) continue;
                if (off("point:", {}, v.name)) continue;
                const Point2 q = local(v.position.data());
                const double dd = dist(q);
                const int r = bodyRank(bi, nShown, i);
                if (nv.better(dd, r)) {
                    nv.take(dd, r);
                    out.kind = Snap::Kind::Point;
                    out.source = v.name;
                    out.at = q;
                }
            }
        }
    }
    if (out.kind != Snap::Kind::None) return out;
    {
        struct Cand {
            snap::Curve c;
            std::string id, source;
            bool curved = false;
        };
        std::vector<Cand> near;
        const Point2 lp0 = out.at;
        auto addIfNear = [&](const snap::Curve& c, const std::string& id, const std::string& source) {
            std::optional<Point2> q;
            if (c.kind == snap::Curve::Kind::Segment) q = snap::nearestOnSegment(c.a, c.b, lp0);
            else if (c.kind == snap::Curve::Kind::Circle) q = snap::nearestOnCircle(c.c, c.r, lp0);
            else q = snap::nearestOnArc(c.c, c.start, c.end, lp0);
            if (q && dist(*q) <= SNAP_POINT_PX) near.push_back({c, id, source});
        };
        auto addCurvedIfNear = [&](const sketch::Entity& e) {
            const auto* pj = g.curvedProjection(e.id);
            const bool spl = pj ? pj->kind == sketch::Projection::Kind::Spline : sketch::isSplineType(e.type);
            const auto poly = spl ? g.splineEntityPolyline(e) : g.ellipseEntityPolyline(e, 256);
            std::optional<Point2> q;
            for (size_t i = 1; i < poly.size(); ++i)
                if (const Point2 c = snap::nearestOnSegment(poly[i - 1], poly[i], lp0); !q || (c - lp0).norm() < (*q - lp0).norm()) q = c;
            if (q && dist(*q) <= SNAP_POINT_PX) near.push_back({{}, e.id, {}, true});
        };
        for (const auto& e : d->entities) {
            if (exclude.count(e.id)) continue;
            if (sketch::isEllipseType(e.type) || sketch::isSplineType(e.type) || g.curvedProjection(e.id)) {
                addCurvedIfNear(e);
                continue;
            }
            snap::Curve c;
            if (e.type == sketch::EntityType::Line) {
                if (exclude.count(e.p1) || exclude.count(e.p2)) continue;
                c.kind = snap::Curve::Kind::Segment, c.a = g.pointPos(e.p1), c.b = g.pointPos(e.p2);
            } else if (e.type == sketch::EntityType::Circle) {
                c.kind = snap::Curve::Kind::Circle, c.c = g.pointPos(e.center), c.r = g.radius(e);
            } else if (e.type == sketch::EntityType::Arc) {
                c.kind = snap::Curve::Kind::Arc, c.c = g.pointPos(e.center), c.start = g.pointPos(e.start), c.end = g.pointPos(e.end);
                c.r = (c.start - c.c).norm();
            } else if (e.type == sketch::EntityType::Projected) {
                const auto it = g.base().projections.find(e.id);
                if (it == g.base().projections.end()) continue;
                const auto& pg = it->second;
                if (pg.kind == sketch::Projection::Kind::Line) c.kind = snap::Curve::Kind::Segment, c.a = Point2(pg.x1, pg.y1), c.b = Point2(pg.x2, pg.y2);
                else if (pg.kind == sketch::Projection::Kind::Circle) c.kind = snap::Curve::Kind::Circle, c.c = Point2(pg.cx, pg.cy), c.r = pg.r;
                else if (pg.kind == sketch::Projection::Kind::Arc) {
                    c.kind = snap::Curve::Kind::Arc, c.c = Point2(pg.cx, pg.cy), c.start = Point2(pg.sx, pg.sy), c.end = Point2(pg.ex, pg.ey);
                    c.r = (c.start - c.c).norm();
                } else continue;
            } else continue;
            addIfNear(c, e.id, {});
        }
        for (const DrawBody& b : all)
            for (const auto& ed : E(b)) {
                if (ed.polylines.size() != 1 || ed.polylines[0].size() != 6) continue;
                const float* p = ed.polylines[0].data();
                if (!snap::pointInPlane(pl, Point3(p[0], p[1], p[2]), planeTol) ||
                    !snap::pointInPlane(pl, Point3(p[3], p[4], p[5]), planeTol))
                    continue;
                bool projected = false;
                for (const auto& e : d->entities) projected = projected || (e.type == sketch::EntityType::Projected && e.source == ed.name);
                if (projected) continue;
                snap::Curve c;
                c.a = local(p), c.b = local(p + 3);
                addIfNear(c, {}, ed.name);
            }
        std::optional<sketch::SketchData> full;
        auto curvedIntersections = [&](const Cand& a, const Cand& b) {
            if (!full) {
                full = *d;
                full->projections = g.base().projections;
            }
            auto idOf = [&](const Cand& c, int k) {
                if (!c.id.empty()) return c.id;
                const std::string id = "~snap" + std::to_string(k);
                if (!full->findEntity(id)) {
                    sketch::Entity pe;
                    pe.id = id, pe.type = sketch::EntityType::Projected, pe.source = c.source, pe.construction = true;
                    full->entities.push_back(pe);
                }
                sketch::Projection pr;
                pr.kind = sketch::Projection::Kind::Line;
                pr.x1 = c.c.a.x(), pr.y1 = c.c.a.y(), pr.x2 = c.c.b.x(), pr.y2 = c.c.b.y();
                full->projections[id] = pr;
                return id;
            };
            const std::string ia = idOf(a, 1), ib = idOf(b, 2);
            return api::sketchops::curveIntersections(*full, g.active().result.state, ia, ib);
        };
        best = SNAP_POINT_PX;
        for (size_t i = 0; i < near.size(); ++i)
            for (size_t j = i + 1; j < near.size(); ++j) {
                if (!dismissed.empty() && dismissed.count("isect:" + snapTargetKey(near[i].id, near[i].source) + "|" +
                                                          snapTargetKey(near[j].id, near[j].source)))
                    continue;
                for (const auto& q : near[i].curved || near[j].curved ? curvedIntersections(near[i], near[j])
                                                                      : snap::intersect(near[i].c, near[j].c)) {
                    const double dd = dist(q);
                    if (dd > best) continue;
                    best = dd;
                    out.kind = Snap::Kind::Intersection;
                    out.target = near[i].id, out.source = near[i].source;
                    out.target2 = near[j].id, out.source2 = near[j].source;
                    out.at = q;
                }
            }
        if (out.kind != Snap::Kind::None) return out;
    }
    Nearest nc(SNAP_POINT_PX);
    for (const auto& e : d->entities) {
        if (e.type != sketch::EntityType::Projected || exclude.count(e.id)) continue;
        const auto it = g.base().projections.find(e.id);
        if (it == g.base().projections.end()) continue;
        const auto& pg = it->second;
        if (pg.kind != sketch::Projection::Kind::Circle && pg.kind != sketch::Projection::Kind::Arc) continue;
        if (off("center:", e.id, {})) continue;
        const Point2 c(pg.cx, pg.cy);
        if (const double dd = dist(c); nc.better(dd, -1)) nc.take(dd, -1), out.kind = Snap::Kind::Center, out.target = e.id, out.source.clear(), out.at = c;
    }
    for (size_t bi = 0; bi < all.size(); ++bi)
        for (size_t ei = 0; ei < E(all[bi].get()).size(); ++ei) {
            const auto& ed = E(all[bi].get())[ei];
            std::vector<Point3> pts;
            for (const auto& poly : ed.polylines)
                for (size_t i = 0; i + 2 < poly.size(); i += 3) pts.emplace_back(poly[i], poly[i + 1], poly[i + 2]);
            if (pts.size() < 3 || !snap::polylineInPlane(pl, pts, planeTol) || off("center:", {}, ed.name)) continue;
            const Point2 p0 = pl.toLocal(pts.front()), p1 = pl.toLocal(pts[pts.size() / 2]), p2 = pl.toLocal(pts[pts.size() / 3]);
            const double dd2 = 2 * (p0.x() * (p1.y() - p2.y()) + p1.x() * (p2.y() - p0.y()) + p2.x() * (p0.y() - p1.y()));
            if (std::abs(dd2) < 1e-12) continue;
            const double s0 = p0.squaredNorm(), s1 = p1.squaredNorm(), s2 = p2.squaredNorm();
            const Point2 c((s0 * (p1.y() - p2.y()) + s1 * (p2.y() - p0.y()) + s2 * (p0.y() - p1.y())) / dd2,
                           (s0 * (p2.x() - p1.x()) + s1 * (p0.x() - p2.x()) + s2 * (p1.x() - p0.x())) / dd2);
            const double r = (p0 - c).norm();
            bool round = r > 0;
            for (const auto& q : pts) round = round && std::abs((pl.toLocal(q) - c).norm() - r) <= 1e-3 * std::max(1.0, r);
            if (!round) continue;
            const int rk = bodyRank(bi, nShown, ei);
            if (const double dd = dist(c); nc.better(dd, rk)) nc.take(dd, rk), out.kind = Snap::Kind::Center, out.target.clear(), out.source = ed.name, out.at = c;
        }
    if (out.kind != Snap::Kind::None) return out;
    best = SNAP_POINT_PX;
    for (const auto& e : d->entities) {
        if ((e.type != sketch::EntityType::Line && e.type != sketch::EntityType::Arc) || exclude.count(e.id) || off("mid:", e.id, {}))
            continue;
        const auto mp = curveMidpoint(g, e.id);
        if (!mp) continue;
        const Point2 m = *mp;
        const double dd = dist(m);
        if (dd <= best) {
            best = dd;
            out.kind = Snap::Kind::Midpoint;
            out.target = e.id;
            out.at = m;
        }
    }
    if (out.kind != Snap::Kind::None) return out;
    Nearest nm(SNAP_POINT_PX);
    for (size_t bi = 0; bi < all.size(); ++bi)
        for (size_t ei = 0; ei < E(all[bi].get()).size(); ++ei) {
            const auto& ed = E(all[bi].get())[ei];
            if (ed.polylines.size() != 1 || ed.polylines[0].size() != 6) continue;
            const float* p = ed.polylines[0].data();
            if (!snap::pointInPlane(pl, Point3(p[0], p[1], p[2]), planeTol) ||
                !snap::pointInPlane(pl, Point3(p[3], p[4], p[5]), planeTol))
                continue;
            if (off("mid:", {}, ed.name)) continue;
            const Point2 m = (local(p) + local(p + 3)) / 2;
            const double dd = dist(m);
            const int rk = bodyRank(bi, nShown, ei);
            if (nm.better(dd, rk)) {
                nm.take(dd, rk);
                out.kind = Snap::Kind::Midpoint;
                out.source = ed.name;
                out.at = m;
            }
        }
    if (out.kind != Snap::Kind::None) return out;
    auto collectAlign = [&](const Point2& at, Snap& o) {
        double bx = SNAP_ALIGN_PX, by = SNAP_ALIGN_PX;
        const QPointF sp = g.toScreen(at);
        auto tryAlign = [&](const std::string& id, const std::string& source, const Point2& q) {
            const QPointF qs = g.toScreen(q);
            if (std::abs(qs.x() - sp.x()) <= bx && !off("alignX:", id, source)) bx = std::abs(qs.x() - sp.x()), o.alignX = q, o.alignXId = id, o.alignXSource = source;
            if (std::abs(qs.y() - sp.y()) <= by && !off("alignY:", id, source)) by = std::abs(qs.y() - sp.y()), o.alignY = q, o.alignYId = id, o.alignYSource = source;
        };
        auto tryAlignMid = [&](const std::string& id, const std::string& source, const Point2& a, const Point2& b) {
            if (alignMidAllowed(a, b)) tryAlign(id, source, (a + b) / 2);
        };
        for (const auto& e : d->entities) {
            if (exclude.count(e.id)) continue;
            if (e.type == sketch::EntityType::Line) {
                if (exclude.count(e.p1) || exclude.count(e.p2)) continue;
                tryAlignMid(e.id, {}, g.pointPos(e.p1), g.pointPos(e.p2));
            } else if (e.type == sketch::EntityType::Projected) {
                const auto it = g.base().projections.find(e.id);
                if (it != g.base().projections.end() && it->second.kind == sketch::Projection::Kind::Line)
                    tryAlignMid(e.id, {}, Point2(it->second.x1, it->second.y1), Point2(it->second.x2, it->second.y2));
            }
        }
        std::vector<std::pair<const DrawBody*, bool>> order;
        for (size_t bi = all.size(); bi-- > nShown;) order.push_back({&all[bi].get(), true});
        for (size_t bi = 0; bi < nShown; ++bi) order.push_back({&all[bi].get(), false});
        auto inOrder = [](const auto& v, bool rev, const auto& fn) {
            if (rev)
                for (size_t i = v.size(); i-- > 0;) fn(v[i]);
            else
                for (const auto& x : v) fn(x);
        };
        for (const auto& [b, rev] : order)
            inOrder(E(*b), rev, [&](const exchange::EdgePolylines& ed) {
                if (ed.polylines.size() != 1 || ed.polylines[0].size() != 6) return;
                const float* p = ed.polylines[0].data();
                if (!snap::pointInPlane(pl, Point3(p[0], p[1], p[2]), planeTol) ||
                    !snap::pointInPlane(pl, Point3(p[3], p[4], p[5]), planeTol))
                    return;
                tryAlignMid({}, ed.name, local(p), local(p + 3));
            });
        for (const auto& [b, rev] : order)
            inOrder(V(*b), rev, [&](const auto& v) {
                if (snap::pointInPlane(pl, Point3(v.position[0], v.position[1], v.position[2]), planeTol))
                    tryAlign({}, v.name, local(v.position.data()));
            });
        tryAlign("origin", {}, Point2::Zero());
        for (const auto& e : d->entities)
            if (e.type == sketch::EntityType::Point && !exclude.count(e.id) && !innerFormula.count(e.id)) tryAlign(e.id, {}, g.pointPos(e.id));
    };
    best = SNAP_CURVE_PX;
    const Point2 lp = out.at;
    for (const auto& e : d->entities) {
        if (e.type == sketch::EntityType::Point || exclude.count(e.id) || off("curve:", e.id, {})) continue;
        std::optional<Point2> q;
        if (e.type == sketch::EntityType::Projected) {
            const auto it = g.base().projections.find(e.id);
            if (it == g.base().projections.end()) continue;
            const sketch::Projection& pg = it->second;
            switch (pg.kind) {
                case sketch::Projection::Kind::Point: continue;
                case sketch::Projection::Kind::Line: q = snap::nearestOnSegment(Point2(pg.x1, pg.y1), Point2(pg.x2, pg.y2), lp); break;
                case sketch::Projection::Kind::Arc: q = snap::nearestOnArc(Point2(pg.cx, pg.cy), Point2(pg.sx, pg.sy), Point2(pg.ex, pg.ey), lp); break;
                case sketch::Projection::Kind::Circle: q = snap::nearestOnCircle(Point2(pg.cx, pg.cy), pg.r, lp); break;
                case sketch::Projection::Kind::Ellipse: q = snap::nearestOnEllipse(Point2(pg.cx, pg.cy), pg.rx, pg.ry, pg.angle, lp); break;
                case sketch::Projection::Kind::EllipseArc:
                case sketch::Projection::Kind::Spline: {
                    const auto pl = api::sketchops::projectionPoints(pg, PROJECTION_CURVE_SEGMENTS * 2);
                    for (size_t i = 1; i < pl.size(); ++i)
                        if (const Point2 c = snap::nearestOnSegment(pl[i - 1], pl[i], lp); !q || (c - lp).norm() < (*q - lp).norm()) q = c;
                    break;
                }
            }
        } else if (e.type == sketch::EntityType::Line) {
            q = snap::nearestOnSegment(g.pointPos(e.p1), g.pointPos(e.p2), lp);
        } else if (e.type == sketch::EntityType::Arc) {
            q = snap::nearestOnArc(g.pointPos(e.center), g.pointPos(e.start), g.pointPos(e.end), lp);
        } else if (sketch::isSplineType(e.type)) {
            const auto pl = g.splineEntityPolyline(e);
            for (size_t i = 1; i < pl.size(); ++i)
                if (const Point2 c = snap::nearestOnSegment(pl[i - 1], pl[i], lp); !q || (c - lp).norm() < (*q - lp).norm()) q = c;
        } else if (sketch::isEllipseType(e.type)) {
            const auto el = g.ellipseOf(e.id);
            if (!el) continue;
            if (e.type == sketch::EntityType::Ellipse) {
                q = snap::nearestOnEllipse(el->first, el->second.rx, el->second.ry, el->second.angle, lp);
            } else {
                const auto pl = g.ellipseEntityPolyline(e, 256);
                for (size_t i = 1; i < pl.size(); ++i)
                    if (const Point2 c = snap::nearestOnSegment(pl[i - 1], pl[i], lp); !q || (c - lp).norm() < (*q - lp).norm()) q = c;
            }
        } else {
            q = snap::nearestOnCircle(g.pointPos(e.center), g.radius(e), lp);
        }
        if (!q) continue;
        const double dd = dist(*q);
        if (dd <= best) {
            best = dd;
            out.kind = Snap::Kind::Curve;
            out.target = e.id;
            out.at = *q;
        }
    }
    if (out.kind != Snap::Kind::None) {
        alignOnCurve(g, out, lp, s, collectAlign);
        return out;
    }
    Nearest nb(SNAP_CURVE_PX);
    for (size_t bi = 0; bi < all.size(); ++bi)
        for (size_t ei = 0; ei < E(all[bi].get()).size(); ++ei) {
            const auto& ed = E(all[bi].get())[ei];
            std::vector<Point3> pts;
            for (const auto& poly : ed.polylines)
                for (size_t i = 0; i + 2 < poly.size(); i += 3) pts.emplace_back(poly[i], poly[i + 1], poly[i + 2]);
            if (!snap::polylineInPlane(pl, pts, planeTol) || off("curve:", {}, ed.name)) continue;
            const int rk = bodyRank(bi, nShown, ei);
            for (const auto& poly : ed.polylines) {
                std::vector<Point2> loc;
                for (size_t i = 0; i + 2 < poly.size(); i += 3) loc.push_back(local(&poly[i]));
                const auto q = snap::nearestOnPolyline(loc, lp);
                if (!q) continue;
                const double dd = dist(*q);
                if (nb.better(dd, rk)) {
                    nb.take(dd, rk);
                    out.kind = Snap::Kind::Curve;
                    out.source = ed.name;
                    out.at = *q;
                }
            }
        }
    if (out.kind != Snap::Kind::None) return out;
    collectAlign(out.at, out);
    if (out.alignX) out.at.x() = out.alignX->x();
    if (out.alignY) out.at.y() = out.alignY->y();
    if (out.alignX && out.alignY) return out;
    best = SNAP_CURVE_PX;
    const QPointF cur = g.toScreen(out.at);
    for (const auto& e : d->entities) {
        if (e.type != sketch::EntityType::Line || exclude.count(e.id) || off("ext:", e.id, {})) continue;
        const Point2 a = g.pointPos(e.p1), b = g.pointPos(e.p2), dv = b - a;
        if (dv.squaredNorm() <= 0) continue;
        Point2 q;
        if (out.alignX || out.alignY) {
            if (out.alignX) {
                if (std::abs(dv.x()) < 1e-12) continue;
                const double t = (out.at.x() - a.x()) / dv.x();
                q = a + t * dv;
            } else {
                if (std::abs(dv.y()) < 1e-12) continue;
                const double t = (out.at.y() - a.y()) / dv.y();
                q = a + t * dv;
            }
        } else {
            q = a + (out.at - a).dot(dv) / dv.squaredNorm() * dv;
        }
        const double t = (q - a).dot(dv) / dv.squaredNorm();
        if (t >= 0 && t <= 1) continue;
        const QPointF qs = g.toScreen(q);
        const double dd = std::hypot(qs.x() - cur.x(), qs.y() - cur.y());
        if (dd <= best) {
            best = dd;
            out.extLine = e.id;
            out.at = q;
        }
    }
    return out;
}

Hit hitAt(const SketchGeometry& g, const SketchAnnotations& a, const QPointF& s) {
    Hit h;
    if (!g.valid()) return h;
    const auto* d = g.data();
    for (const auto& c : d->constraints) {
        if (!sketch::isDimensionType(c.type)) continue;
        if (auto r = a.labelRect(c.id); r && r->contains(s)) return {Hit::Kind::Label, c.id};
    }
    double best = PICK_POINT_PX;
    const std::set<std::string> innerFormula = sketch::formulaPoles(*d, true);
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& e : d->entities) {
            if (pass == 0 ? e.type != sketch::EntityType::Point : !isProjectedPoint(g, e)) continue;
            if (innerFormula.count(e.id)) continue;
            const QPointF p = g.toScreen(g.pointPos(e.id));
            const double dd = std::hypot(p.x() - s.x(), p.y() - s.y());
            if (dd <= best && (h.kind != Hit::Kind::Point || dd < best)) {
                best = dd;
                h = {Hit::Kind::Point, e.id};
            }
        }
    {
        const QPointF p = g.toScreen(Point2::Zero());
        const double dd = std::hypot(p.x() - s.x(), p.y() - s.y());
        if (h.kind == Hit::Kind::None && dd <= PICK_POINT_PX) h = {Hit::Kind::Point, "origin"}, best = dd;
    }
    if (h.kind == Hit::Kind::Point && best > PICK_POINT_PX / 2.0) {
        for (const auto& e : d->entities) {
            if (e.type == sketch::EntityType::Point) continue;
            if (e.type == sketch::EntityType::Projected && g.projectedScreen(e.id).size() < 2) continue;
            if (g.distToEntity(e, s) <= PICK_CURVE_PX) {
                h = {};
                break;
            }
        }
    }
    if (h.kind != Hit::Kind::None) return h;
    for (const auto& gl : a.glyphs())
        if (gl.rect.contains(s)) return {Hit::Kind::Label, gl.constraint};
    best = PICK_CURVE_PX;
    for (const auto& e : d->entities) {
        if (e.type == sketch::EntityType::Point) continue;
        if (e.type == sketch::EntityType::Projected && g.projectedScreen(e.id).size() < 2) continue;
        const double dd = g.distToEntity(e, s);
        if (dd <= best) {
            best = dd;
            h = {Hit::Kind::Curve, e.id};
        }
    }
    if (h.kind != Hit::Kind::None) return h;
    for (const auto& e : d->entities) {
        if (e.type != sketch::EntityType::Text) continue;
        double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
        for (const auto& pl : (g.valid() ? sketchTextPolylines(*g.data(), e, g.active().result.state) : textPolylines(e, g.pointPos(e.center))))
            for (const auto& q : pl) {
                const QPointF qs = g.toScreen(q);
                x0 = std::min(x0, qs.x()), y0 = std::min(y0, qs.y()), x1 = std::max(x1, qs.x()), y1 = std::max(y1, qs.y());
            }
        if (x0 <= x1 && s.x() >= x0 - PICK_CURVE_PX && s.x() <= x1 + PICK_CURVE_PX && s.y() >= y0 - PICK_CURVE_PX && s.y() <= y1 + PICK_CURVE_PX)
            return {Hit::Kind::Curve, e.id};
    }
    best = PICK_CURVE_PX;
    for (const auto& c : d->constraints) {
        const double dd = a.dimensionLineDistance(c, s);
        if (dd <= best) best = dd, h = {Hit::Kind::Label, c.id};
    }
    return h;
}

std::vector<Hit> hitsAt(const SketchGeometry& g, const SketchAnnotations& a, const QPointF& s) {
    std::vector<Hit> out;
    if (!g.valid()) return out;
    auto add = [&](Hit h) {
        if (h.kind == Hit::Kind::None) return;
        if (std::none_of(out.begin(), out.end(), [&](const Hit& o) { return o.kind == h.kind && o.id == h.id; })) out.push_back(std::move(h));
    };
    add(hitAt(g, a, s));
    const auto* d = g.data();
    for (const auto& c : d->constraints)
        if (sketch::isDimensionType(c.type))
            if (auto r = a.labelRect(c.id); r && r->contains(s)) add({Hit::Kind::Label, c.id});
    std::vector<std::pair<double, std::string>> near;
    for (const auto& e : d->entities) {
        if (e.type != sketch::EntityType::Point && !isProjectedPoint(g, e)) continue;
        const QPointF p = g.toScreen(g.pointPos(e.id));
        if (const double dd = std::hypot(p.x() - s.x(), p.y() - s.y()); dd <= PICK_POINT_PX) near.push_back({dd, e.id});
    }
    {
        const QPointF p = g.toScreen(Point2::Zero());
        if (const double dd = std::hypot(p.x() - s.x(), p.y() - s.y()); dd <= PICK_POINT_PX) near.push_back({dd, "origin"});
    }
    std::stable_sort(near.begin(), near.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    for (const auto& n : near) add({Hit::Kind::Point, n.second});
    for (const auto& gl : a.glyphs())
        if (gl.rect.contains(s)) add({Hit::Kind::Label, gl.constraint});
    near.clear();
    for (const auto& e : d->entities) {
        if (e.type == sketch::EntityType::Point || e.type == sketch::EntityType::Text) continue;
        if (e.type == sketch::EntityType::Projected && g.projectedScreen(e.id).size() < 2) continue;
        if (const double dd = g.distToEntity(e, s); dd <= PICK_CURVE_PX) near.push_back({dd, e.id});
    }
    std::stable_sort(near.begin(), near.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    for (const auto& n : near) add({Hit::Kind::Curve, n.second});
    for (const auto& e : d->entities) {
        if (e.type != sketch::EntityType::Text) continue;
        double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
        for (const auto& pl : (g.valid() ? sketchTextPolylines(*g.data(), e, g.active().result.state) : textPolylines(e, g.pointPos(e.center))))
            for (const auto& q : pl) {
                const QPointF qs = g.toScreen(q);
                x0 = std::min(x0, qs.x()), y0 = std::min(y0, qs.y()), x1 = std::max(x1, qs.x()), y1 = std::max(y1, qs.y());
            }
        if (x0 <= x1 && s.x() >= x0 - PICK_CURVE_PX && s.x() <= x1 + PICK_CURVE_PX && s.y() >= y0 - PICK_CURVE_PX && s.y() <= y1 + PICK_CURVE_PX)
            add({Hit::Kind::Curve, e.id});
    }
    for (const auto& c : d->constraints)
        if (a.dimensionLineDistance(c, s) <= PICK_CURVE_PX) add({Hit::Kind::Label, c.id});
    return out;
}

std::optional<QPointF> screenPosOfEntity(const SketchGeometry& g, const SketchAnnotations& a, const std::string& id) {
    if (!g.valid()) return std::nullopt;
    if (id == "origin") return g.toScreen(Point2::Zero());
    const auto* e = g.data()->findEntity(id);
    if (!e) return std::nullopt;
    if (e->type == sketch::EntityType::Point || isProjectedPoint(g, *e)) return g.toScreen(g.pointPos(id));
    std::vector<Point2> cands;
    const double fr[] = {0.5, 0.35, 0.65, 0.25, 0.75, 0.15, 0.85, 0.42, 0.58};
    if (e->type == sketch::EntityType::Line) {
        const Point2 p = g.pointPos(e->p1), q = g.pointPos(e->p2);
        for (double f : fr) cands.push_back(p + f * (q - p));
    } else if (e->type == sketch::EntityType::Circle || e->type == sketch::EntityType::Arc) {
        const Point2 c = g.pointPos(e->center);
        const double r = g.radius(*e);
        double a0 = PI / 4 - PI, sw = 2 * PI;
        if (e->type == sketch::EntityType::Arc) {
            const Point2 s0 = g.pointPos(e->start) - c, s1 = g.pointPos(e->end) - c;
            a0 = std::atan2(s0.y(), s0.x());
            double a1 = std::atan2(s1.y(), s1.x());
            if (a1 <= a0) a1 += 2 * PI;
            sw = a1 - a0;
        }
        for (double f : fr) cands.push_back(c + r * Point2(std::cos(a0 + f * sw), std::sin(a0 + f * sw)));
    } else if (e->type == sketch::EntityType::Ellipse) {
        const auto el = g.ellipseOf(id);
        if (!el) return std::nullopt;
        for (double f : fr) cands.push_back(ellipsePoint(el->first, el->second, PI / 4 + 2 * PI * (f - 0.5)));
    } else if (sketch::isSplineType(e->type)) {
        const auto pl = g.splineEntityPolyline(*e);
        if (pl.size() < 2) return std::nullopt;
        for (double f : fr) cands.push_back(pl[static_cast<size_t>(std::lround(f * double(pl.size() - 1)))]);
    } else if (e->type == sketch::EntityType::EllipseArc) {
        const auto pl = g.ellipseEntityPolyline(*e, 200);
        if (pl.empty()) return std::nullopt;
        for (double f : fr) cands.push_back(pl[static_cast<size_t>(std::lround(f * 200))]);
    } else if (e->type == sketch::EntityType::Text) {
        for (const auto& pl : (g.valid() ? sketchTextPolylines(*g.data(), *e, g.active().result.state) : textPolylines(*e, g.pointPos(e->center))))
            for (size_t i = 0; i + 1 < pl.size(); i += 3) cands.push_back((pl[i] + pl[i + 1]) / 2);
    } else if (e->type == sketch::EntityType::Projected) {
        const auto poly = g.projectedScreen(id);
        if (poly.size() < 2) return std::nullopt;
        for (double f : fr) {
            const double t = f * double(poly.size() - 1);
            const size_t i = std::min(size_t(t), poly.size() - 2);
            const QPointF sp = poly[i] + (poly[i + 1] - poly[i]) * (t - double(i));
            if (auto lq = g.toLocal(sp)) cands.push_back(*lq);
        }
        if (cands.empty()) return std::nullopt;
    } else {
        return std::nullopt;
    }
    for (const auto& q : cands) {
        const QPointF sp = g.toScreen(q);
        const QPointF rp(std::round(sp.x()), std::round(sp.y()));
        const Hit h = hitAt(g, a, rp);
        if (h.kind == Hit::Kind::Curve && h.id == id) return rp;
    }
    return g.toScreen(cands.front());
}

std::vector<DrawBody> bodyTargetsBodies(const std::vector<regen::BodyTarget>& targets, const Plane& frame) {
    std::vector<DrawBody> out(2);
    out[0].key = "sketch:edgeTargets";
    out[1].key = "sketch:bodyTargets";
    for (auto& b : out) b.pickable = false;
    auto world = [&](double u, double v) {
        const Point3 p = frame.origin + u * frame.x + v * frame.y;
        return std::array<float, 3>{float(p.x()), float(p.y()), float(p.z())};
    };
    for (const auto& t : targets) {
        DrawBody& b = out[t.revolution ? 1 : 0];
        const auto& g = t.geometry;
        exchange::EdgePolylines e;
        e.name = t.source;
        std::vector<float> poly;
        auto add = [&](double u, double v) {
            const auto w = world(u, v);
            poly.insert(poly.end(), w.begin(), w.end());
        };
        switch (g.kind) {
            case sketch::Projection::Kind::Point: b.mesh.vertices.push_back({t.source, world(g.px, g.py)}); continue;
            case sketch::Projection::Kind::Line: add(g.x1, g.y1), add(g.x2, g.y2); break;
            case sketch::Projection::Kind::Circle:
            case sketch::Projection::Kind::Arc: {
                double a0 = 0, sweep = 2 * std::numbers::pi;
                if (g.kind == sketch::Projection::Kind::Arc) {
                    a0 = std::atan2(g.sy - g.cy, g.sx - g.cx);
                    sweep = geom2::ccwSweepPositive(a0, std::atan2(g.ey - g.cy, g.ex - g.cx));
                }
                const int n = std::max(TARGET_ARC_MIN_SEGMENTS, int(std::ceil(sweep / (2 * std::numbers::pi) * TARGET_CIRCLE_SEGMENTS)));
                for (int i = 0; i <= n; ++i) {
                    const double a = a0 + sweep * i / n;
                    add(g.cx + g.r * std::cos(a), g.cy + g.r * std::sin(a));
                }
                break;
            }
            case sketch::Projection::Kind::Ellipse:
            case sketch::Projection::Kind::EllipseArc:
            case sketch::Projection::Kind::Spline:
                for (const Point2& q : api::sketchops::projectionPoints(g, PROJECTION_CURVE_SEGMENTS)) add(q.x(), q.y());
                break;
        }
        e.polylines = {std::move(poly)};
        b.mesh.edges.push_back(std::move(e));
    }
    return out;
}

ToolTarget toolTargetAt(const TargetSpec& spec, const std::vector<std::string>& picked, const ToolTargetSources& src) {
    ToolTarget out;
    Hit& h = out.hit;
    h = src.sketch();
    if (h.kind == Hit::Kind::Curve)
        if (const auto* te = src.entity(h.id); te && te->type == sketch::EntityType::Text) h = {Hit::Kind::Point, te->center};
    if (h.kind == Hit::Kind::Curve && spec.curveCenters)
        if (const auto* ce = src.entity(h.id); ce && !ce->center.empty() && ce->type != sketch::EntityType::Text) h = {Hit::Kind::Point, ce->center};
    if (h.kind == Hit::Kind::Point && !spec.points) h = {};
    if (h.kind == Hit::Kind::Label && !spec.labels) h = {};
    if (h.kind == Hit::Kind::Curve && (!spec.curves || (spec.linesOnly && !(src.straight && src.straight(h.id))))) h = {};
    const bool edgeOk = spec.bodyEdges && selectionFilterPasses(spec.filter, PickTarget::Kind::Edge);
    const bool vertexOk = spec.bodyVertices && !spec.linesOnly && selectionFilterPasses(spec.filter, PickTarget::Kind::Vertex);
    if (h.kind == Hit::Kind::None && (!spec.dimension || picked.size() < 2)) {
        if (edgeOk || vertexOk) {
            const PickTarget t = src.view();
            if (t.kind == PickTarget::Kind::Edge && edgeOk) h = {Hit::Kind::Curve, "srce:" + t.name}, out.view = t;
            if (t.kind == PickTarget::Kind::Vertex && vertexOk) h = {Hit::Kind::Point, "srcv:" + t.name}, out.view = t;
            if (t.kind == PickTarget::Kind::Origin && vertexOk && t.name.rfind("point:", 0) == 0)
                h = {Hit::Kind::Point, "srcv:" + std::string(sketch::REFPOINT_SOURCE_PREFIX) + t.name.substr(6)}, out.view = t;
            if (h.kind == Hit::Kind::None)
                if (const auto bt = src.body(); bt && (bt->second ? vertexOk : edgeOk))
                    h = {bt->second ? Hit::Kind::Point : Hit::Kind::Curve, (bt->second ? "srcv:" : "srce:") + bt->first};
        }
        const auto* first = picked.size() == 1 && picked[0] != "origin" ? src.entity(picked[0]) : nullptr;
        const bool needSecond = picked.size() == 1 && (picked[0] == "origin" || picked[0].rfind("srcv:", 0) == 0 ||
                                                       (first && first->type == sketch::EntityType::Point));
        const bool axisOk = !spec.dimension || picked.empty() || needSecond;
        if (h.kind == Hit::Kind::None && axisOk && spec.refAxes && selectionFilterPasses(spec.filter, PickTarget::Kind::Axis))
            if (const std::string ra = src.refAxis(); !ra.empty()) h = {Hit::Kind::Curve, "srce:refaxis:" + ra};
        if (h.kind == Hit::Kind::None && axisOk && spec.sketchAxes)
            if (const std::string a = src.axis(); !a.empty()) h = {Hit::Kind::Curve, "srce:" + a};
    }
    return out;
}

std::string toolTargetId(const ToolTarget& t) {
    return t.hit.kind == Hit::Kind::Point || t.hit.kind == Hit::Kind::Curve ? t.hit.id : std::string();
}

ToolTarget toolTargetAt(bool dimension, const std::vector<std::string>& picked, const ToolTargetSources& src) {
    TargetSpec spec;
    spec.dimension = dimension;
    return toolTargetAt(spec, picked, src);
}

}
