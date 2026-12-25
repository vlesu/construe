// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/cut_plan.h"
#include "drawing_annotate/dimension_parts.h"
#include "drawing_views/render.h"
#include "drawing_views/view_parts.h"
#include "drawing_annotate/sheet_marks.h"
#include "drawing_annotate/sheet_room.h"
#include "drawing_annotate/sketch_tolerance.h"

#include "base_geom/constants.h"
#include "expr/variables.h"
#include "regen/assembly_model.h"
#include "regen/names.h"
#include "sketch/offset.h"
#include "sketch/sketch.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/surface_axis.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/connections.h"
#include "regen/refs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <numbers>
#include <set>
#include <utility>

namespace construe::drawing {

namespace {

using namespace dimdetail;

struct WorldTopo {
    struct Edge {
        std::string name;
        kernel::CurveInfo ci;
    };
    struct Vertex {
        std::string name;
        Point3 p;
    };
    struct Face {
        std::string name;
        kernel::SurfaceInfo si;
    };
    std::vector<Edge> edges;
    std::vector<Vertex> vertices;
    std::vector<Face> cylinders;
    struct Revolved {
        std::string name;
        kernel::AxisLine axis;
        const kernel::Shape* shape = nullptr;
        int face = 0;
    };
    std::vector<Revolved> revolved;
    const kernel::Kernel* k = nullptr;
};

WorldTopo worldTopo(const regen::PartState& st, const kernel::Kernel& k) {
    WorldTopo t;
    for (const auto& e : st.names.edges) t.edges.push_back({e.full, kernel::geometry(k).edgeCurve(st.bodies.at(size_t(e.body)).shape, e.logical)});
    for (const auto& v : st.names.vertices) t.vertices.push_back({v.full, kernel::measure(k).vertexPoint(st.bodies.at(size_t(v.body)).shape, v.vertex)});
    for (const auto& f : st.names.faces) {
        auto si = kernel::geometry(k).faceSurface(st.bodies.at(size_t(f.body)).shape, f.face);
        if (si.kind == kernel::SurfaceInfo::Kind::Cylinder) t.cylinders.push_back({f.full, si});
        else if (si.kind != kernel::SurfaceInfo::Kind::Cone)
            if (const auto ax = kernel::revolutionAxis(si)) t.revolved.push_back({f.full, *ax, &st.bodies.at(size_t(f.body)).shape, f.face});
    }
    t.k = &k;
    return t;
}

struct Matched {
    doc::DimensionRef ref;
    enum class Kind { Point, Segment, Circle } kind = Kind::Point;
};

bool isClosedCircle(const kernel::CurveInfo& ci) { return ci.kind == kernel::CurveInfo::Kind::Circle && ci.closed; }

double planar(const Vec3& v, const Vec3& N) { return (v - v.dot(N) * N).norm(); }

std::optional<Matched> matchPoint(const WorldTopo& t, const Point3& P, const Vec3& Nraw) {
    const Vec3 N = Nraw.normalized();
    for (const auto& v : t.vertices)
        if ((v.p - P).norm() <= MODEL_DIM_MATCH_TOL) return Matched{{"vertex", v.name}, Matched::Kind::Point};
    for (const auto& v : t.vertices)
        if (planar(v.p - P, N) <= MODEL_DIM_MATCH_TOL) return Matched{{"vertex", v.name}, Matched::Kind::Point};
    for (const auto& e : t.edges)
        if (e.ci.kind == kernel::CurveInfo::Kind::Circle && planar(e.ci.center - P, N) <= MODEL_DIM_MATCH_TOL &&
            1 - std::abs(e.ci.axis.normalized().dot(N)) <= DIM_PARALLEL_TOL)
            return Matched{{"edge", e.name}, Matched::Kind::Circle};
    for (const auto& e : t.edges)
        if (isClosedCircle(e.ci) && (e.ci.center - P).norm() <= MODEL_DIM_MATCH_TOL) return Matched{{"edge", e.name}, Matched::Kind::Circle};
    return std::nullopt;
}

std::optional<Matched> matchLine(const WorldTopo& t, const Point3& A, const Point3& B, const Vec3& Nraw) {
    const double L = (B - A).norm();
    if (L <= MODEL_DIM_MATCH_TOL) return std::nullopt;
    const Vec3 N = Nraw.normalized();
    const Vec3 d = (B - A) / L;
    auto off = [&](const Point3& p) {
        const Vec3 w = p - A;
        return std::pair{(w - w.dot(d) * d - w.dot(N) * N).norm(), w.dot(N)};
    };
    const WorldTopo::Edge *best = nullptr, *bestSame = nullptr;
    for (const auto& e : t.edges) {
        if (e.ci.kind != kernel::CurveInfo::Kind::Line) continue;
        const auto [o1, h1] = off(e.ci.p1);
        const auto [o2, h2] = off(e.ci.p2);
        if (o1 > MODEL_DIM_MATCH_TOL || o2 > MODEL_DIM_MATCH_TOL || std::abs(h1 - h2) > MODEL_DIM_MATCH_TOL) continue;
        const double s1 = (e.ci.p1 - A).dot(d), s2 = (e.ci.p2 - A).dot(d);
        const double lo = std::max(0.0, std::min(s1, s2)), hi = std::min(L, std::max(s1, s2));
        if (hi - lo <= MODEL_DIM_MATCH_TOL) continue;
        const bool same = std::abs(std::min(s1, s2)) <= MODEL_DIM_MATCH_TOL && std::abs(std::max(s1, s2) - L) <= MODEL_DIM_MATCH_TOL;
        if (same && std::abs(h1) <= MODEL_DIM_MATCH_TOL) return Matched{{"edge", e.name}, Matched::Kind::Segment};
        if (same && !bestSame) bestSame = &e;
        if (!best) best = &e;
    }
    if (bestSame) return Matched{{"edge", bestSame->name}, Matched::Kind::Segment};
    if (best) return Matched{{"edge", best->name}, Matched::Kind::Segment};
    return std::nullopt;
}

std::optional<Matched> matchCircle(const WorldTopo& t, const Point3& C, double r, const Vec3& Nraw) {
    const Vec3 N = Nraw.normalized();
    const WorldTopo::Edge* off = nullptr;
    for (const auto& e : t.edges)
        if (e.ci.kind == kernel::CurveInfo::Kind::Circle && planar(e.ci.center - C, N) <= MODEL_DIM_MATCH_TOL &&
            std::abs(e.ci.radius - r) <= MODEL_DIM_MATCH_TOL && 1 - std::abs(e.ci.axis.normalized().dot(N)) <= DIM_PARALLEL_TOL) {
            if ((e.ci.center - C).norm() <= MODEL_DIM_MATCH_TOL) return Matched{{"edge", e.name}, Matched::Kind::Circle};
            if (!off) off = &e;
        }
    if (off) return Matched{{"edge", off->name}, Matched::Kind::Circle};
    return std::nullopt;
}

std::optional<Matched> matchSilhouette(const WorldTopo& t, const Point3& A, const Point3& B, const Vec3& Nraw) {
    const Vec3 N = Nraw.normalized();
    if ((B - A).norm() <= MODEL_DIM_MATCH_TOL) return std::nullopt;
    const Vec3 d = (B - A).normalized();
    for (const auto& f : t.cylinders) {
        const Vec3 a = f.si.dir.normalized();
        if (std::abs(a.dot(N)) > DIM_PARALLEL_TOL || 1 - std::abs(a.dot(d)) > DIM_PARALLEL_TOL) continue;
        const Vec3 w = N.cross(a).normalized();
        for (const int side : {1, -1}) {
            const Point3 O = f.si.point + side * f.si.radius * w;
            auto onGen = [&](const Point3& X) {
                const Vec3 v = X - O;
                return (v - v.dot(a) * a - v.dot(N) * N).norm() <= MODEL_DIM_MATCH_TOL;
            };
            if (onGen(A) && onGen(B)) return Matched{{"silhouette", f.name, side}, Matched::Kind::Segment};
        }
    }
    return std::nullopt;
}

struct Candidate {
    doc::SheetDimension dim;
    std::optional<Vec3> normal;
    std::optional<Vec3> along;
    std::optional<Vec3> xAxis;
    std::optional<double> value;
    std::vector<doc::SheetDimension> alts;
    std::string constraint;
    std::optional<Vec3> silhouetteNormal;
    std::optional<Vec3> endOnAxis;
};

std::optional<doc::DimensionRef> radialCircle(const WorldTopo& t, const Point3& P, const Point3& O, const Vec3& m, bool perpendicular) {
    const double tol = MODEL_DIM_MATCH_TOL;
    for (const auto& e : t.edges) {
        if (!isClosedCircle(e.ci)) continue;
        const Vec3 a = e.ci.axis.normalized();
        if (perpendicular ? std::abs(a.dot(m)) > DIM_PARALLEL_TOL : 1 - std::abs(a.dot(m)) > DIM_PARALLEL_TOL) continue;
        if (std::abs((P - e.ci.center).dot(a)) > tol || std::abs((P - e.ci.center).norm() - e.ci.radius) > tol) continue;
        if ((O - e.ci.center).cross(a).norm() > tol) continue;
        return doc::DimensionRef{"edge", e.name};
    }
    return std::nullopt;
}

std::optional<Candidate> revolvedPair(const WorldTopo& t, const Point3& P, const Point3& O, const Vec3& mRaw, const Plane& fr, bool radialOnly,
                                      bool& radial) {
    const Vec3 m = mRaw.normalized();
    const double tol = MODEL_DIM_MATCH_TOL;
    auto through = [&](const WorldTopo::Edge& e, const Point3& X) {
        const Vec3 a = e.ci.axis.normalized();
        return std::abs((X - e.ci.center).dot(a)) <= tol && std::abs((X - e.ci.center).norm() - e.ci.radius) <= tol;
    };
    Candidate cd;
    cd.normal = fr.normal;
    cd.xAxis = m;
    cd.dim.kind = "linear";
    cd.dim.orientation = "aligned";
    const double rho = std::abs((P - O).dot(m));
    for (const auto& e : t.edges) {
        if (!isClosedCircle(e.ci)) continue;
        const Vec3 a = e.ci.axis.normalized();
        if (std::abs(a.dot(m)) > DIM_PARALLEL_TOL || !through(e, P) || (O - e.ci.center).cross(a).norm() > tol) continue;
        if (std::abs(rho - e.ci.radius) > tol) continue;
        cd.along = a;
        cd.dim.refs.push_back({"edge", e.name});
        radial = true;
        return cd;
    }
    for (const auto& f : t.cylinders) {
        const Vec3 a = f.si.dir.normalized();
        if (std::abs(a.dot(m)) > DIM_PARALLEL_TOL || (O - f.si.point).cross(a).norm() > tol || std::abs(f.si.radius - rho) > tol) continue;
        if (std::abs((P - f.si.point).cross(a).norm() - rho) > tol) continue;
        cd.along = a;
        cd.dim.refs = {{"silhouette", f.name, 1}, {"silhouette", f.name, -1}};
        radial = true;
        return cd;
    }
    if (radialOnly) return std::nullopt;
    for (const bool closed : {true, false})
        for (const auto& e1 : t.edges) {
            if (e1.ci.kind != kernel::CurveInfo::Kind::Circle || e1.ci.closed != closed || !through(e1, P)) continue;
            const Vec3 a = e1.ci.axis.normalized();
            if (1 - std::abs(a.dot(m)) > DIM_PARALLEL_TOL) continue;
            for (const auto& e0 : t.edges) {
                if (e0.ci.kind != kernel::CurveInfo::Kind::Circle || (closed && !e0.ci.closed) || &e0 == &e1 ||
                    1 - std::abs(e0.ci.axis.normalized().dot(a)) > DIM_PARALLEL_TOL)
                    continue;
                if (std::abs((O - e0.ci.center).dot(a)) > tol) continue;
                cd.along = a;
                cd.dim.refs = {{"edge", e0.name}, {"edge", e1.name}};
                radial = false;
                return cd;
            }
        }
    return std::nullopt;
}

std::optional<Candidate> generatrixDiameter(const WorldTopo& t, const Point3& P, const Vec3& aRaw, double rho, const Plane& fr) {
    const Vec3 a = aRaw.normalized();
    const double tol = MODEL_DIM_MATCH_TOL;
    Candidate cd;
    cd.normal = fr.normal;
    cd.along = a;
    cd.dim.kind = "linear";
    cd.dim.orientation = "aligned";
    for (const auto& e : t.edges) {
        if (!isClosedCircle(e.ci) || 1 - std::abs(e.ci.axis.normalized().dot(a)) > DIM_PARALLEL_TOL) continue;
        if ((e.ci.center - P).cross(a).norm() > tol || std::abs(e.ci.radius - rho) > tol) continue;
        cd.dim.refs = {{"edge", e.name}};
        return cd;
    }
    for (const auto& f : t.cylinders) {
        if (1 - std::abs(f.si.dir.normalized().dot(a)) > DIM_PARALLEL_TOL) continue;
        if ((f.si.point - P).cross(a).norm() > tol || std::abs(f.si.radius - rho) > tol) continue;
        cd.dim.refs = {{"silhouette", f.name, 1}, {"silhouette", f.name, -1}};
        return cd;
    }
    return std::nullopt;
}

template <class WorldPt>
std::optional<Candidate> revolvedCandidate(const WorldTopo& t, const sketch::SketchData& sk, const sketch::Constraint& c, const Plane& fr,
                                           WorldPt worldPt, std::optional<double> want) {
    if (c.refs.size() != 2) return std::nullopt;
    auto finish = [&](std::optional<Candidate> cd, bool radial) {
        if (cd && want) cd->value = radial ? 2 * *want : *want;
        return cd;
    };
    if (c.type == "distanceX" || c.type == "distanceY") {
        const Vec3 m = c.type == "distanceX" ? fr.x : fr.y;
        for (const int oi : {0, 1}) {
            const auto O = worldPt(c.refs[size_t(oi)]), P = worldPt(c.refs[size_t(1 - oi)]);
            if (!O || !P) continue;
            bool radial = false;
            if (auto cd = revolvedPair(t, *P, *O, m, fr, false, radial)) return finish(std::move(cd), radial);
        }
        return std::nullopt;
    }
    if (c.type != "distance" || c.arc) return std::nullopt;
    for (const int li : {0, 1}) {
        const sketch::Entity* L = sk.findEntity(c.refs[size_t(li)]);
        if (!L || L->type != sketch::EntityType::Line) continue;
        const auto A = worldPt(L->p1), B = worldPt(L->p2), P = worldPt(c.refs[size_t(1 - li)]);
        if (!A || !B || !P || (*B - *A).norm() <= MODEL_DIM_MATCH_TOL) continue;
        const Vec3 l = (*B - *A).normalized();
        const Point3 O = *A + (*P - *A).dot(l) * l;
        if ((*P - O).norm() <= MODEL_DIM_MATCH_TOL) continue;
        bool radial = false;
        if (auto cd = revolvedPair(t, *P, O, *P - O, fr, true, radial)) {
            cd->xAxis.reset();
            return finish(std::move(cd), radial);
        }
    }
    return std::nullopt;
}

std::optional<naming::EntityRef> oneEntity(const regen::PartState& st, const std::string& name) {
    if (const auto it = st.names.byName.find(name); it != st.names.byName.end()) return it->second;
    const auto p = naming::parse(name);
    if (!p) return std::nullopt;
    const naming::ResolveResult r = naming::resolve(name, p->kind, st.names);
    if (r.error || r.entities.size() != 1 || r.status == naming::ResolveStatus::Lost) return std::nullopt;
    return r.entities.front();
}

std::vector<Candidate> sketchCandidates(const doc::Document& md, const sketch::SketchData& sk, const regen::SketchEntry& se, const WorldTopo& topo,
                                        const regen::PartState* st = nullptr, std::vector<std::string>* skipped = nullptr) {
    std::vector<Candidate> cands;
    const auto vars = regen::documentVariables(md);
    const auto units = regen::documentUnits(md);
    const Plane& fr = se.frame;
    const auto& pts = se.result.state.points;
    auto worldPt = [&](const std::string& id) -> std::optional<Point3> {
        if (id == "origin") return fr.origin;
        const auto it = pts.find(id);
        if (it != pts.end()) return fr.toWorld(it->second);
        if (const auto pj = se.projections.find(id); pj != se.projections.end() && pj->second.kind == sketch::Projection::Kind::Point)
            return fr.toWorld(Point2(pj->second.px, pj->second.py));
        return std::nullopt;
    };
    auto radiusOf = [&](const sketch::Entity& e) {
        double r = e.r;
        if (const auto it = se.result.state.radii.find(e.id); it != se.result.state.radii.end()) r = it->second;
        if (e.type == sketch::EntityType::Arc)
            if (const auto S = worldPt(e.start), C = worldPt(e.center); S && C) r = (*S - *C).norm();
        return r;
    };
    bool silhouette = false;
    auto matchExtreme = [&](const Point3& X) -> std::optional<Matched> {
        const Vec3 N = fr.normal.normalized();
        for (const auto& f : topo.revolved) {
            if (!topo.k) break;
            const Vec3 a = f.axis.dir.normalized();
            if (std::abs(a.dot(N)) > DIM_PARALLEL_TOL || std::abs((X - f.axis.point).dot(N)) > MODEL_DIM_MATCH_TOL) continue;
            if ((kernel::geometry(*topo.k).closestPointOnFace(*f.shape, f.face, X) - X).norm() > MODEL_DIM_MATCH_TOL) continue;
            silhouette = true;
            return Matched{{"silhouette", f.name, (X - f.axis.point).dot(N.cross(a)) >= 0 ? 1 : -1}, Matched::Kind::Point};
        }
        return std::nullopt;
    };
    auto matchSegment = [&](const Point3& A, const Point3& B) -> std::optional<Matched> {
        if (auto m = matchLine(topo, A, B, fr.normal)) return m;
        auto m = matchSilhouette(topo, A, B, fr.normal);
        if (m) silhouette = true;
        return m;
    };
    auto matchRef = [&](const std::string& id) -> std::optional<Matched> {
        if (id == "origin") return matchPoint(topo, fr.origin, fr.normal);
        const sketch::Entity* e = sk.findEntity(id);
        if (!e) return std::nullopt;
        switch (e->type) {
            case sketch::EntityType::Point: {
                const auto Pt = worldPt(id);
                if (!Pt) return std::nullopt;
                if (auto m = matchPoint(topo, *Pt, fr.normal)) return m;
                return matchExtreme(*Pt);
            }
            case sketch::EntityType::Line: {
                const auto A = worldPt(e->p1), B = worldPt(e->p2);
                return A && B ? matchSegment(*A, *B) : std::nullopt;
            }
            case sketch::EntityType::Circle:
            case sketch::EntityType::Arc: {
                const auto C = worldPt(e->center);
                return C ? matchCircle(topo, *C, radiusOf(*e), fr.normal) : std::nullopt;
            }
            case sketch::EntityType::Projected: {
                if (st && !e->source.empty())
                    if (const auto one = oneEntity(*st, e->source)) {
                        if (one->kind == naming::EntityKind::Vertex) return Matched{{"vertex", e->source}, Matched::Kind::Point};
                        if (one->kind == naming::EntityKind::Edge) {
                            const auto& ci = topo.edges.at(size_t(one->index)).ci;
                            if (ci.kind == kernel::CurveInfo::Kind::Line) return Matched{{"edge", e->source}, Matched::Kind::Segment};
                            if (ci.kind == kernel::CurveInfo::Kind::Circle) return Matched{{"edge", e->source}, Matched::Kind::Circle};
                        }
                    }
                const auto pj = se.projections.find(id);
                if (pj == se.projections.end()) return std::nullopt;
                const sketch::Projection& g = pj->second;
                switch (g.kind) {
                    case sketch::Projection::Kind::Point: {
                        const Point3 X = fr.toWorld(Point2(g.px, g.py));
                        if (auto m = matchPoint(topo, X, fr.normal)) return m;
                        return matchExtreme(X);
                    }
                    case sketch::Projection::Kind::Line: return matchSegment(fr.toWorld(Point2(g.x1, g.y1)), fr.toWorld(Point2(g.x2, g.y2)));
                    case sketch::Projection::Kind::Arc:
                    case sketch::Projection::Kind::Circle: return matchCircle(topo, fr.toWorld(Point2(g.cx, g.cy)), g.r, fr.normal);
                    case sketch::Projection::Kind::Ellipse:
                    case sketch::Projection::Kind::EllipseArc:
                    case sketch::Projection::Kind::Spline: return std::nullopt;
                }
                return std::nullopt;
            }
            default: return std::nullopt;
        }
    };
    auto pointRefs = [&](const Point3& X, const Vec3& dir) {
        std::vector<doc::DimensionRef> out;
        const Vec3 N = fr.normal.normalized();
        if (auto m = matchPoint(topo, X, N)) out.push_back(m->ref);
        for (const auto& e : topo.edges) {
            if (e.ci.kind != kernel::CurveInfo::Kind::Line || out.size() >= MODEL_DIM_WITNESSES) continue;
            const Vec3 t = (e.ci.p2 - e.ci.p1).normalized();
            if (std::abs(t.dot(dir)) > DIM_PARALLEL_TOL || std::abs(t.dot(N)) > DIM_PARALLEL_TOL) continue;
            const Vec3 w = X - e.ci.p1;
            if ((w - w.dot(t) * t - w.dot(N) * N).norm() <= MODEL_DIM_MATCH_TOL) out.push_back({"edge", e.name});
        }
        if (out.empty()) {
            std::vector<const WorldTopo::Edge*> through;
            for (const auto& e : topo.edges) {
                if (e.ci.kind != kernel::CurveInfo::Kind::Line) continue;
                const Vec3 t = (e.ci.p2 - e.ci.p1).normalized();
                if (std::abs(t.dot(N)) > DIM_PARALLEL_TOL) continue;
                const Vec3 w = X - e.ci.p1;
                if ((w - w.dot(t) * t - w.dot(N) * N).norm() <= MODEL_DIM_MATCH_TOL) through.push_back(&e);
            }
            for (size_t i = 0; i < through.size() && out.size() < MODEL_DIM_WITNESSES; ++i)
                for (size_t j = i + 1; j < through.size() && out.size() < MODEL_DIM_WITNESSES; ++j) {
                    const Vec3 ti = (through[i]->ci.p2 - through[i]->ci.p1).normalized(), tj = (through[j]->ci.p2 - through[j]->ci.p1).normalized();
                    if (ti.cross(tj).norm() <= DIM_PARALLEL_TOL) continue;
                    doc::DimensionRef r{"intersect", through[i]->name};
                    r.name2 = through[j]->name;
                    out.push_back(r);
                }
        }
        for (const auto& e : topo.edges) {
            if (!isClosedCircle(e.ci) || out.size() >= MODEL_DIM_WITNESSES) continue;
            const Vec3 a = e.ci.axis.normalized();
            if (1 - std::abs(a.dot(dir)) > DIM_PARALLEL_TOL || std::abs(a.dot(N)) > DIM_PARALLEL_TOL) continue;
            if (std::abs((X - e.ci.center).dot(a)) <= MODEL_DIM_MATCH_TOL) out.push_back({"edge", e.name});
        }
        if (out.empty())
            if (auto m = matchExtreme(X)) out.push_back(m->ref);
        for (const auto& f : topo.cylinders) {
            const Vec3 a = f.si.dir.normalized();
            if (std::abs(a.dot(dir)) > DIM_PARALLEL_TOL || std::abs(a.dot(N)) > DIM_PARALLEL_TOL) continue;
            const Vec3 w = N.cross(a).normalized();
            for (const int side : {1, -1}) {
                if (out.size() >= MODEL_DIM_WITNESSES) break;
                const Vec3 v = X - (f.si.point + side * f.si.radius * w);
                if ((v - v.dot(a) * a - v.dot(N) * N).norm() > MODEL_DIM_MATCH_TOL) continue;
                out.push_back({"silhouette", f.name, side});
                silhouette = true;
            }
        }
        return out;
    };
    auto arcSweep = [&](const std::string& id) -> std::optional<std::pair<double, double>> {
        const sketch::Entity* e = sk.findEntity(id);
        if (!e || e->type != sketch::EntityType::Arc) return std::nullopt;
        const auto c = pts.find(e->center), s = pts.find(e->start), t = pts.find(e->end);
        if (c == pts.end() || s == pts.end() || t == pts.end()) return std::nullopt;
        const Point2 vs = s->second - c->second, vt = t->second - c->second;
        return std::pair{geom2::ccwSweepPositive(geom2::angleOf(vs), geom2::angleOf(vt)), vs.norm()};
    };
    for (const auto& c : sk.constraints) {
        if (!sketch::isDimensionType(c.type) || c.driving == false) continue;
        if (sketch::derivedOffsetDimension(sk, c.id)) continue;
        struct Done {
            std::vector<Candidate>& cands;
            size_t before;
            const std::string& id;
            std::vector<std::string>* skipped;
            bool& silhouette;
            const Vec3 N;
            ~Done() {
                if (cands.size() == before && skipped) skipped->push_back(id);
                if (cands.size() > before && silhouette) cands.back().silhouetteNormal = N;
                silhouette = false;
            }
        } done{cands, cands.size(), c.id, skipped, silhouette, fr.normal.normalized()};
        std::optional<double> want;
        if (c.value)
            if (auto q = expr::evaluateField(*c.value, expr::Expected(sketch::isAngleDimension(c.type) ? expr::ANGLE : expr::LENGTH), vars.env(),
                                             units))
                want = std::abs(sketch::isAngleDimension(c.type) ? q->value * 180 / std::numbers::pi : q->value);
        Candidate cd;
        cd.normal = fr.normal;
        cd.value = want;
        cd.constraint = c.id;
        doc::SheetDimension& a = cd.dim;
        if (c.diametral) {
            if (c.refs.size() != 2) continue;
            const sketch::Entity* e0 = sk.findEntity(c.refs[0]);
            const bool lineFirst = e0 && e0->type == sketch::EntityType::Line;
            const sketch::Entity* L = sk.findEntity(c.refs[lineFirst ? 0 : 1]);
            auto P = worldPt(c.refs[lineFirst ? 1 : 0]);
            if (!L || L->type != sketch::EntityType::Line || !P) continue;
            auto A = worldPt(L->p1), B = worldPt(L->p2);
            if (!A || !B || (*B - *A).norm() <= MODEL_DIM_MATCH_TOL) continue;
            const Vec3 axis = (*B - *A).normalized();
            if (!lineFirst && sketch::diametralAxisAtPoint(sk, c, &se.result.state)) {
                const Point3 O = *P, E1 = *A, E2 = *B;
                A = O;
                P = radialCircle(topo, E1, O, axis, false) || !radialCircle(topo, E2, O, axis, false) ? E1 : E2;
            }
            const auto ref = radialCircle(topo, *P, *A, axis, false);
            if (!ref) {
                const Point3 O = *A + (*P - *A).dot(axis) * axis;
                bool radial = false;
                auto rc = (*P - O).norm() > MODEL_DIM_MATCH_TOL ? revolvedPair(topo, *P, O, *P - O, fr, true, radial) : std::nullopt;
                if (!rc && (*P - O).norm() > MODEL_DIM_MATCH_TOL) rc = generatrixDiameter(topo, *P, axis, (*P - O).norm(), fr);
                if (!rc) continue;
                rc->xAxis.reset();
                rc->value = want;
                rc->constraint = c.id;
                cands.push_back(std::move(*rc));
                continue;
            }
            a.kind = "linear";
            a.orientation = "aligned";
            a.refs = {*ref};
            cd.along = axis;
            cands.push_back(std::move(cd));
            continue;
        }
        if (c.type == "pathLength") {
            bool ok = !c.refs.empty();
            for (const auto& r : c.refs) {
                const auto m = matchRef(r);
                ok = ok && m && m->kind != Matched::Kind::Point;
                if (ok) a.refs.push_back(m->ref);
            }
            if (!ok) continue;
            a.kind = "pathLength";
            cands.push_back(std::move(cd));
            continue;
        }
        std::vector<std::optional<Matched>> ms;
        bool ok = !c.refs.empty();
        for (const auto& r : c.refs) {
            ms.push_back(matchRef(r));
            ok = ok && ms.back();
        }
        if (c.arc) {
            if (*c.arc == "inside" || *c.arc == "insideFar") continue;
            if (!ok || ms.size() != 2) continue;
            const int ci = ms[1]->kind == Matched::Kind::Circle ? 1 : ms[0]->kind == Matched::Kind::Circle ? 0 : -1;
            if (ci < 0) continue;
            a.kind = "linear";
            a.orientation = "aligned";
            a.refs = {ms[0]->ref, ms[1]->ref};
            a.refs[size_t(ci)].arc = *c.arc == "far" ? "far" : "near";
            cands.push_back(std::move(cd));
            continue;
        }
        const bool linearType = c.type == "length" || c.type == "distance" || c.type == "distanceX" || c.type == "distanceY";
        if (linearType) {
            std::vector<Point3> X;
            if (c.type == "length" && c.refs.size() == 1)
                if (const sketch::Entity* e = sk.findEntity(c.refs[0]); e && e->type == sketch::EntityType::Line)
                    if (const auto A = worldPt(e->p1), B = worldPt(e->p2); A && B) X = {*A, *B};
            if (c.type != "length" && c.refs.size() == 2) {
                const auto A = worldPt(c.refs[0]), B = worldPt(c.refs[1]);
                const sketch::Entity* e0 = sk.findEntity(c.refs[0]);
                const sketch::Entity* e1 = sk.findEntity(c.refs[1]);
                const bool p0 = c.refs[0] == "origin" || (e0 && e0->type == sketch::EntityType::Point);
                const bool p1 = c.refs[1] == "origin" || (e1 && e1->type == sketch::EntityType::Point);
                if (A && B && p0 && p1) X = {*A, *B};
                if (c.type == "distance" && !c.diametral && p0 != p1) {
                    const sketch::Entity* L = p0 ? e1 : e0;
                    const auto P = p0 ? A : B;
                    if (P && L && L->type == sketch::EntityType::Line)
                        if (const auto L1 = worldPt(L->p1), L2 = worldPt(L->p2); L1 && L2 && (*L2 - *L1).norm() > MODEL_DIM_MATCH_TOL) {
                            const Vec3 l = (*L2 - *L1).normalized();
                            X = {*P, *L1 + (*P - *L1).dot(l) * l};
                        }
                }
            }
            if (X.size() == 2 && (X[1] - X[0]).norm() > MODEL_DIM_MATCH_TOL) {
                const Vec3 dir = c.type == "distanceX" ? fr.x.normalized() : c.type == "distanceY" ? fr.y.normalized() : Vec3((X[1] - X[0]).normalized());
                const auto r0 = pointRefs(X[0], dir), r1 = pointRefs(X[1], dir);
                for (const auto& x0 : r0)
                    for (const auto& x1 : r1) {
                        doc::SheetDimension alt;
                        alt.kind = "linear";
                        alt.orientation = "aligned";
                        alt.refs = {x0, x1};
                        cd.alts.push_back(alt);
                    }
            }
            if (c.type != "length" && c.type != "distance") cd.xAxis = c.type == "distanceX" ? fr.x : fr.y;
        }
        if (!ok) {
            if (auto rc = revolvedCandidate(topo, sk, c, fr, worldPt, want)) {
                rc->constraint = c.id;
                cands.push_back(std::move(*rc));
                continue;
            }
            if (!linearType || cd.alts.empty() || !want) continue;
            cd.dim = cd.alts.front();
            cd.alts.erase(cd.alts.begin());
            cands.push_back(std::move(cd));
            continue;
        }
        for (const auto& m : ms) a.refs.push_back(m->ref);
        if (c.type == "radius" || c.type == "diameter") {
            if (ms.size() != 1 || ms[0]->kind != Matched::Kind::Circle) continue;
            a.kind = c.type;
        } else if (c.type == "length") {
            if (ms.size() != 1 || ms[0]->kind != Matched::Kind::Segment) continue;
            a.kind = "linear";
            a.orientation = "aligned";
        } else if (c.type == "distance" || c.type == "distanceX" || c.type == "distanceY") {
            if (ms.size() != 2) continue;
            a.kind = "linear";
            a.orientation = "aligned";
        } else if (c.type == "angle") {
            if (ms.size() != 2 || ms[0]->kind != Matched::Kind::Segment || ms[1]->kind != Matched::Kind::Segment) continue;
            a.kind = "angle";
        } else if (c.type == "arcLength" || c.type == "arcAngle") {
            const auto sw = ms.size() == 1 && ms[0]->kind == Matched::Kind::Circle ? arcSweep(c.refs[0]) : std::nullopt;
            if (!sw) continue;
            a.kind = c.type == "arcLength" ? "arcLength" : "angle";
            cd.value = c.type == "arcLength" ? sw->first * sw->second : sw->first * 180 / std::numbers::pi;
        } else {
            continue;
        }
        cands.push_back(std::move(cd));
    }
    for (auto& cd : cands)
        if (cd.dim.kind == "linear" && cd.dim.refs.size() == 1 && cd.dim.refs[0].kind == "edge")
            for (const auto& e : topo.edges)
                if (e.name == cd.dim.refs[0].name) {
                    if (isClosedCircle(e.ci)) cd.endOnAxis = e.ci.axis.normalized();
                    break;
                }
    return cands;
}

struct ViewInfo {
    const doc::DrawingView* v = nullptr;
    Setup su;
};

using Rect = SheetBox;

Rect primitivesBox(const std::vector<Primitive>& prims);

std::vector<doc::SheetDimension> groupMembers(const doc::SheetDimension& a) {
    std::vector<doc::SheetDimension> out;
    if ((a.kind != "baseline" && a.kind != "chain") || a.refs.size() < 2) return out;
    for (size_t i = 1; i < a.refs.size(); ++i) {
        doc::SheetDimension m;
        m.kind = "linear";
        m.view = a.view;
        m.orientation = a.orientation;
        m.refs = {a.refs[a.kind == "chain" ? i - 1 : 0], a.refs[i]};
        out.push_back(std::move(m));
    }
    return out;
}

struct Placer {
    const doc::Document& d;
    const doc::Document& md;
    const doc::Element* drawingEl;
    const doc::Sheet& sheet;
    const ModelProvider& models;
    const regen::PartState& st;
    const std::vector<ViewInfo>& views;
    const std::vector<ViewInfo>& allViews;
    const std::vector<doc::SheetDimension>& existing;
    std::vector<doc::SheetDimension>& out;
    std::map<std::string, int>& placedOnView;
    std::array<bool, 3> overallDone{false, false, false};
    std::vector<const doc::Sheet*> existingSheets;
    std::vector<doc::SheetConstruction>* constructions = nullptr;
    std::map<std::string, std::vector<double>> skipRadial;
    struct Note {
        double value = 0;
        Vec3 dir = Vec3::Zero();
        bool diameter = false;
    };
    bool noting = false;
    std::vector<Note> notes;
    int attempts = 0, successes = 0, elsewhere = 0;
    std::string srcFeature, srcParam;
    std::vector<UnplacedDimension>* unplaced = nullptr;
    size_t preferred = 0;
    const SheetRoom* room = nullptr;

    bool fits(const std::string& view, const DimensionPreview& r) const {
        if (!room) return true;
        const Rect b = primitivesBox(r.primitives);
        if (b.empty()) return true;
        return roomInterference(*room, b, view, false) == 0;
    }

    Ctx ctx(const ViewInfo& vi) const {
        return Ctx{.vp = vi.su.vp, .st = stateOrEmpty(vi.su.state), .k = models.kernel(), .bends = &vi.su.bends};
    }

    void note(const doc::Sheet& s, const doc::SheetDimension& a, const DimensionPreview& r) {
        if (!noting || (a.kind != "linear" && a.kind != "diameter")) return;
        bool viewError = false;
        auto su = setup(s, a.view, models, viewError);
        if (!su) return;
        const Ctx c{.vp = su->vp, .st = stateOrEmpty(su->state), .k = models.kernel(), .bends = &su->bends};
        const kernel::Kernel& k = models.kernel();
        Note nt;
        nt.value = r.value;
        if (a.kind == "diameter") {
            nt.diameter = true;
            nt.dir = c.vp.n;
            notes.push_back(nt);
            return;
        }
        std::vector<RefGeom> g;
        for (const auto& ref : a.refs) {
            auto rg = refGeom(c, ref);
            if (!rg) return;
            g.push_back(*rg);
        }
        if (g.size() == 1 && g[0].edgeOn) {
            const auto& e = c.st.names.edges.at(size_t(g[0].edgeEntry));
            nt.diameter = true;
            nt.dir = kernel::geometry(k).edgeCurve(c.st.bodies.at(size_t(e.body)).shape, e.logical).axis.normalized();
        } else if (g.size() == 2 && g[0].faceEntry >= 0 && g[0].faceEntry == g[1].faceEntry && g[0].side == -g[1].side && g[0].side != 0) {
            const auto& fe = c.st.names.faces.at(size_t(g[0].faceEntry));
            nt.diameter = true;
            nt.dir = kernel::geometry(k).faceSurface(c.st.bodies.at(size_t(fe.body)).shape, fe.face).dir.normalized();
        } else if (r.layout.valid) {
            nt.dir = r.layout.d.x() * c.vp.r + r.layout.d.y() * c.vp.u;
        } else {
            return;
        }
        notes.push_back(nt);
    }
    bool covered(const Vec3& D, double value) const {
        for (const auto& nt : notes) {
            if (std::abs(nt.value - value) > MODEL_DIM_VALUE_TOL) continue;
            if (nt.diameter ? std::abs(nt.dir.dot(D)) <= DIM_PARALLEL_TOL : 1 - std::abs(nt.dir.dot(D)) <= DIM_PARALLEL_TOL) return true;
        }
        return false;
    }

    static bool same(const doc::SheetDimension& x, const doc::SheetDimension& a) {
        if (!sameRefs(x, a)) return false;
        const bool hv = (x.orientation == "horizontal" && a.orientation == "vertical") || (x.orientation == "vertical" && a.orientation == "horizontal");
        return !(x.kind == "linear" && hv);
    }
    bool duplicate(const doc::SheetDimension& a) const {
        for (const auto& x : existing)
            if (same(x, a)) return true;
        for (const auto& x : out)
            if (same(x, a)) return true;
        return false;
    }

    struct Element {
        bool ok = false;
        bool dia = false;
        Vec3 axis = Vec3::Zero();
        Point3 at = Point3::Zero();
        double radius = 0;
        bool hole = false;
        double area = -1;
        std::vector<std::set<std::string>> faces;
        bool built = false;
        std::optional<double> value;
        Vec3 dir = Vec3::Zero();
        Vec3 r = Vec3::Zero(), u = Vec3::Zero();
    };
    Element element(const doc::Sheet& s, const doc::SheetDimension& a) const {
        bool viewError = false;
        auto su = setup(s, a.view, models, viewError);
        return su && su->state ? element(*su, a) : Element{};
    }
    Element element(const Setup& su, const doc::SheetDimension& a) const {
        Element el;
        el.r = su.vp.r, el.u = su.vp.u;
        const Ctx c{.vp = su.vp, .st = stateOrEmpty(su.state), .k = models.kernel(), .bends = &su.bends};
        const auto& names = c.st.names;
        auto faceName = [&](int fi) { return fi >= 0 && size_t(fi) < names.faces.size() ? names.faces[size_t(fi)].full : std::string(); };
        std::vector<RefGeom> g;
        for (const auto& ref : a.refs) {
            auto rg = refGeom(c, ref);
            if (!rg) return el;
            std::set<std::string> fs;
            if (rg->edgeEntry >= 0 && size_t(rg->edgeEntry) < names.edges.size()) {
                const auto& e = names.edges[size_t(rg->edgeEntry)];
                for (const int fi : {e.f1, e.f2})
                    if (const std::string n = faceName(fi); !n.empty()) fs.insert(n);
            }
            if (const std::string n = faceName(rg->faceEntry); !n.empty()) fs.insert(n);
            if (rg->vertexEntry >= 0 && size_t(rg->vertexEntry) < names.vertices.size())
                for (const int fi : names.vertices[size_t(rg->vertexEntry)].faces)
                    if (const std::string n = faceName(fi); !n.empty()) fs.insert(n);
            el.faces.push_back(std::move(fs));
            g.push_back(std::move(*rg));
        }
        const kernel::Kernel& k = models.kernel();
        auto cylinderOf = [&](int faceEntry) {
            if (faceEntry < 0 || size_t(faceEntry) >= names.faces.size()) return false;
            const auto& f = names.faces[size_t(faceEntry)];
            const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(c.st.bodies.at(size_t(f.body)).shape, f.face);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) return false;
            el.axis = si.dir.normalized(), el.at = si.point, el.radius = si.radius, el.hole = !si.convex, el.area = f.measure;
            return true;
        };
        const bool circleEdge = g.size() == 1 && g[0].edgeEntry >= 0 && (a.kind == "diameter" ? g[0].kind == RefGeom::Kind::Circle : a.kind == "linear" && g[0].edgeOn);
        if (circleEdge) {
            const auto& e = names.edges.at(size_t(g[0].edgeEntry));
            const kernel::CurveInfo ci = kernel::geometry(k).edgeCurve(c.st.bodies.at(size_t(e.body)).shape, e.logical);
            if (ci.kind == kernel::CurveInfo::Kind::Circle && ci.closed) {
                el.dia = true;
                bool face = false;
                for (const int fi : {e.f1, e.f2})
                    if (!face && cylinderOf(fi) && std::abs(el.radius - ci.radius) <= MODEL_DIM_MATCH_TOL) face = true;
                if (!face) el.axis = ci.axis.normalized(), el.at = ci.center, el.radius = ci.radius, el.hole = false, el.area = -1;
            }
        } else if (a.kind == "linear" && g.size() == 2 && g[0].faceEntry >= 0 && g[0].faceEntry == g[1].faceEntry && g[0].side == -g[1].side &&
                   g[0].side != 0) {
            el.dia = cylinderOf(g[0].faceEntry);
        }
        el.ok = true;
        return el;
    }
    void measureOf(const doc::Sheet& s, const doc::SheetDimension& a, Element& el) const {
        if (el.built) return;
        el.built = true;
        bool viewError = false;
        auto r = build(d, drawingEl, s, a, std::nullopt, models, viewError);
        if (!r) return;
        el.value = r->value;
        if (a.kind == "linear" && r->layout.valid) el.dir = (r->layout.d.x() * el.r + r->layout.d.y() * el.u).normalized();
    }
    static bool shareFace(const std::set<std::string>& x, const std::set<std::string>& y) {
        return std::any_of(x.begin(), x.end(), [&](const std::string& f) { return y.count(f) > 0; });
    }
    bool equivalent(const doc::Sheet& xs, const doc::SheetDimension& x, Element& ex, const doc::SheetDimension& a, Element& ea) const {
        if (!ex.ok || !ea.ok) return false;
        if (ex.dia || ea.dia) {
            if (!ex.dia || !ea.dia || std::abs(ex.radius - ea.radius) > MODEL_DIM_MATCH_TOL || 1 - std::abs(ex.axis.dot(ea.axis)) > DIM_PARALLEL_TOL)
                return false;
            if ((ea.at - ex.at).cross(ex.axis).norm() <= MODEL_DIM_MATCH_TOL) return true;
            return ex.hole && ea.hole && ex.area > 0 && ea.area > 0 && std::abs(ex.area - ea.area) <= 1e-6 * std::max(1.0, ex.area);
        }
        if (x.kind != a.kind || ex.faces.size() != ea.faces.size() || ex.faces.empty()) return false;
        const auto& F = ex.faces;
        const auto& G = ea.faces;
        const bool rest = F.size() == 1 ? shareFace(F[0], G[0])
                          : F.size() == 2 ? (shareFace(F[0], G[0]) && shareFace(F[1], G[1])) || (shareFace(F[0], G[1]) && shareFace(F[1], G[0]))
                                          : false;
        if (!rest) return false;
        measureOf(xs, x, ex);
        measureOf(sheet, a, ea);
        if (!ex.value || !ea.value || std::abs(*ex.value - *ea.value) > MODEL_DIM_VALUE_TOL) return false;
        if (x.kind == "linear" && (ex.dir.isZero() || ea.dir.isZero() || 1 - std::abs(ex.dir.dot(ea.dir)) > DIM_PARALLEL_TOL)) return false;
        return true;
    }
    mutable std::vector<std::optional<Element>> existingElements, outElements;
    bool repeats(doc::SheetDimension a, const ViewInfo& vi) const {
        if (duplicate(a)) return true;
        a.view = vi.v->id();
        placement(a, vi);
        Element ea = element(vi.su, a);
        if (!ea.ok) return false;
        existingElements.resize(existing.size());
        for (size_t i = 0; i < existing.size(); ++i) {
            const doc::Sheet& xs = i < existingSheets.size() && existingSheets[i] ? *existingSheets[i] : sheet;
            if (!existingElements[i]) existingElements[i] = element(xs, existing[i]);
            if (equivalent(xs, existing[i], *existingElements[i], a, ea)) return true;
        }
        outElements.resize(out.size());
        for (size_t i = 0; i < out.size(); ++i) {
            if (std::none_of(allViews.begin(), allViews.end(), [&](const ViewInfo& x) { return x.v->id() == out[i].view; })) continue;
            if (!outElements[i]) outElements[i] = element(sheet, out[i]);
            if (equivalent(sheet, out[i], *outElements[i], a, ea)) return true;
        }
        return false;
    }

    void placement(doc::SheetDimension& a, const ViewInfo& vi) const {
        const int i = placedOnView.count(a.view) ? placedOnView.at(a.view) : 0;
        if (a.kind == "linear") {
            a.offset = MODEL_DIM_OFFSET_MM + MODEL_DIM_STEP_MM * i;
            return;
        }
        if (a.kind == "angle" && a.refs.size() == 2) {
            a.offset = MODEL_DIM_ANGLE_RADIUS_MM + MODEL_DIM_STEP_MM * i;
            return;
        }
        if (a.kind == "pathLength") {
            a.offset = MODEL_DIM_OFFSET_MM;
            a.angle = MODEL_DIM_CIRCLE_ANGLE;
            return;
        }
        const Ctx c = ctx(vi);
        auto g = refGeom(c, a.refs.front());
        if (!g) return;
        const double R = vi.su.vp.scale * g->radius;
        if (a.kind == "arcLength") {
            a.offset = MODEL_DIM_OFFSET_MM;
        } else if (a.kind == "angle") {
            a.offset = R + MODEL_DIM_OFFSET_MM;
        } else {
            a.offset = R + MODEL_DIM_OFFSET_MM;
            a.angle = g->kind == RefGeom::Kind::Arc ? g->start + geom2::ccwSweepPositive(g->start, g->end) / 2 : MODEL_DIM_CIRCLE_ANGLE;
        }
    }

    bool tryVariant(doc::SheetDimension a, const ViewInfo& vi, const std::function<bool(double)>& accept, bool needRoom = false) {
        if (repeats(a, vi)) return true;
        a.view = vi.v->id();
        if (!srcParam.empty()) a.source = Json{{"feature", srcFeature}, {"param", srcParam}};
        placement(a, vi);
        bool viewError = false;
        auto r = build(d, drawingEl, sheet, a, std::nullopt, models, viewError);
        if (!r || (accept && !accept(r->value))) return false;
        if (needRoom && !fits(a.view, *r)) return false;
        if (r->sameHoles && !a.shelf) {
            a.shelf = true;
            if (auto r2 = build(d, drawingEl, sheet, a, std::nullopt, models, viewError)) r = std::move(r2);
        }
        note(sheet, a, *r);
        if (a.kind == "angle" && a.refs.size() == 2 && r->sector) a.sector = r->sector;
        if (a.kind == "linear" && a.orientation == "aligned" && r->layout.valid) {
            if (std::abs(r->layout.d.y()) <= DIM_PARALLEL_TOL) a.orientation = "horizontal";
            else if (std::abs(r->layout.d.x()) <= DIM_PARALLEL_TOL) a.orientation = "vertical";
        }
        ++placedOnView[a.view];
        out.push_back(std::move(a));
        return true;
    }

    bool place(const std::function<std::vector<doc::SheetDimension>(const ViewInfo&)>& variants, const std::function<bool(double)>& accept = {}) {
        ++attempts;
        for (const auto& vi : allViews)
            for (const auto& a : variants(vi))
                if (repeats(a, vi)) {
                    noteVariant(a, vi, accept);
                    ++successes;
                    return true;
                }
        for (const bool roomPass : {true, false})
            for (size_t i = 0; i < views.size(); ++i) {
                const bool selected = i < preferred;
                if (selected && !roomPass) continue;
                const ViewInfo& vi = views[i];
                for (auto& a : variants(vi))
                    if (tryVariant(std::move(a), vi, accept, !selected && roomPass && room)) {
                        ++successes;
                        return true;
                    }
            }
        for (const auto& vi : allViews) {
            if (std::any_of(views.begin(), views.end(), [&](const ViewInfo& x) { return x.v == vi.v; })) continue;
            for (const auto& a : variants(vi))
                if (noting ? noteVariant(a, vi, accept) : builds(a, vi, accept)) {
                    ++elsewhere;
                    return false;
                }
        }
        return false;
    }
    bool builds(doc::SheetDimension a, const ViewInfo& vi, const std::function<bool(double)>& accept) const {
        a.view = vi.v->id();
        placement(a, vi);
        bool viewError = false;
        auto r = build(d, drawingEl, sheet, a, std::nullopt, models, viewError);
        return r && (!accept || accept(r->value));
    }
    void report(const doc::Feature& f, const std::string& constraint, const std::string& value) {
        if (unplaced) unplaced->push_back({f.id(), f.name(), constraint, value});
    }
    bool noteVariant(doc::SheetDimension a, const ViewInfo& vi, const std::function<bool(double)>& accept) {
        if (!noting) return false;
        a.view = vi.v->id();
        placement(a, vi);
        bool viewError = false;
        auto r = build(d, drawingEl, sheet, a, std::nullopt, models, viewError);
        if (!r || (accept && !accept(r->value))) return false;
        note(sheet, a, *r);
        return true;
    }
};

bool nearValue(double a, double b) { return std::abs(a - b) <= MODEL_DIM_VALUE_TOL; }
bool axisAlongView(const Vec3& axis, const Vec3& n) { return 1 - std::abs(axis.normalized().dot(n)) <= DIM_PARALLEL_TOL; }

std::optional<double> fieldValue(const doc::Document& d, const std::string& text, expr::Expected expected) {
    auto q = expr::evaluateField(text, expected, regen::documentVariables(d).env(), regen::documentUnits(d));
    if (!q) return std::nullopt;
    return q->value;
}
std::optional<double> jsonValue(const doc::Document& d, const Json& def, const char* key, expr::Expected expected) {
    if (!def.contains(key)) return std::nullopt;
    const auto& v = def[key];
    if (v.is_number()) return v.get<double>();
    if (v.is_string()) return fieldValue(d, v.get<std::string>(), expected);
    return std::nullopt;
}

std::vector<int> facesWithBase(const regen::PartState& st, const std::string& prefix, bool exact = false) {
    std::vector<int> out;
    for (size_t i = 0; i < st.names.faces.size(); ++i) {
        const std::string& b = st.names.faces[i].base;
        if (exact ? b == prefix : b.rfind(prefix, 0) == 0) out.push_back(int(i));
    }
    return out;
}
std::vector<int> edgesOfFace(const regen::PartState& st, int fi) {
    std::vector<int> out;
    for (size_t i = 0; i < st.names.edges.size(); ++i)
        if (st.names.edges[i].f1 == fi || st.names.edges[i].f2 == fi) out.push_back(int(i));
    return out;
}
std::vector<int> edgesOfFaces(const regen::PartState& st, const std::vector<int>& faces) {
    std::vector<int> out;
    for (size_t i = 0; i < st.names.edges.size(); ++i)
        for (int f : faces)
            if (st.names.edges[i].f1 == f || st.names.edges[i].f2 == f) {
                out.push_back(int(i));
                break;
            }
    return out;
}
std::vector<int> adjacentFaces(const regen::PartState& st, int fi) {
    std::set<int> s;
    for (int e : edgesOfFace(st, fi)) s.insert(st.names.edges[size_t(e)].f1 == fi ? st.names.edges[size_t(e)].f2 : st.names.edges[size_t(e)].f1);
    return {s.begin(), s.end()};
}

doc::DimensionRef edgeRef(const regen::PartState& st, int i) { return {"edge", st.names.edges.at(size_t(i)).full}; }

std::vector<int> facesInPlane(const regen::PartState& st, const kernel::Kernel& k, const Point3& O, const Vec3& N) {
    std::vector<int> out;
    for (size_t i = 0; i < st.names.faces.size(); ++i) {
        const auto& fe = st.names.faces[i];
        const auto si = kernel::geometry(k).faceSurface(st.bodies.at(size_t(fe.body)).shape, fe.face);
        if (si.kind != kernel::SurfaceInfo::Kind::Plane || si.dir.normalized().cross(N.normalized()).norm() > DIM_PARALLEL_TOL) continue;
        if (std::abs((si.point - O).dot(N.normalized())) <= MODEL_DIM_MATCH_TOL) out.push_back(int(i));
    }
    return out;
}

constexpr size_t MODEL_DIM_PAIR_VARIANTS = 8;
bool placeParallel(Placer& P, const std::vector<int>& fa, const std::vector<int>& fb, double value) {
    const regen::PartState& st = P.st;
    const std::vector<int> ea = edgesOfFaces(st, fa), eb = edgesOfFaces(st, fb);
    return P.place(
        [&](const ViewInfo& vi) {
            std::vector<doc::SheetDimension> v;
            const Ctx c = P.ctx(vi);
            std::vector<std::pair<int, RefGeom>> ga, gb;
            for (int i : ea)
                if (auto g = edgeGeom(c, i); g && g->kind == RefGeom::Kind::Segment) ga.push_back({i, *g});
            for (int i : eb)
                if (auto g = edgeGeom(c, i); g && g->kind == RefGeom::Kind::Segment) gb.push_back({i, *g});
            for (const auto& [i, g1] : ga)
                for (const auto& [j, g2] : gb) {
                    if (i == j || v.size() >= MODEL_DIM_PAIR_VARIANTS) continue;
                    const Point2 t1 = (g1.b - g1.a).normalized(), t2 = (g2.b - g2.a).normalized();
                    if (std::abs(cross2(t1, t2)) > DIM_PARALLEL_TOL) continue;
                    if (!nearValue(std::abs((g2.a - g1.a).dot(Point2(-t1.y(), t1.x()))), value)) continue;
                    doc::SheetDimension a;
                    a.kind = "linear";
                    a.orientation = "aligned";
                    a.refs = {edgeRef(st, i), edgeRef(st, j)};
                    v.push_back(a);
                }
            return v;
        },
        [&](double x) { return nearValue(x, value); });
}

void threadDesignations(Placer& P, const std::string& featureId, const WorldTopo& topo) {
    for (const auto& t : P.st.threads) {
        if (t.feature != featureId) continue;
        const Vec3 a = t.dir.normalized();
        std::vector<int> circles;
        for (size_t i = 0; i < topo.edges.size(); ++i) {
            const auto& ci = topo.edges[i].ci;
            if (!isClosedCircle(ci) || std::abs(ci.radius - t.radius) > MODEL_DIM_MATCH_TOL || 1 - std::abs(ci.axis.normalized().dot(a)) > DIM_PARALLEL_TOL) continue;
            if ((ci.center - t.origin).cross(a).norm() > MODEL_DIM_MATCH_TOL) continue;
            circles.push_back(int(i));
        }
        if (circles.empty()) continue;
        for (const bool side : {true, false}) {
            bool done = false;
            for (const auto& vi : P.views) {
                if (side ? std::abs(a.dot(vi.su.vp.n)) > DIM_PARALLEL_TOL : !axisAlongView(a, vi.su.vp.n)) continue;
                for (int i : circles) {
                    doc::SheetDimension x;
                    x.kind = side ? "linear" : "diameter";
                    if (side) x.orientation = "aligned";
                    x.refs = {edgeRef(P.st, i)};
                    auto same = std::find_if(P.out.begin(), P.out.end(), [&](const doc::SheetDimension& y) { return sameRefs(y, x); });
                    if (same != P.out.end()) {
                        done = true;
                        break;
                    }
                    if (P.tryVariant(x, vi, {})) {
                        done = true;
                        break;
                    }
                }
                if (done) break;
            }
            if (done) break;
        }
    }
}

void circularPatternStep(Placer& P, const doc::Feature& f, const WorldTopo& topo) {
    const regen::PartState& st = P.st;
    const doc::Document& d = P.md;
    const Json& def = f.pattern()->def();
    P.srcParam = "angle";
    const auto cnt = jsonValue(d, def, "count", expr::Expected(expr::DIMLESS));
    const auto total = jsonValue(d, def, "angle", expr::Expected(expr::ANGLE));
    if (!cnt || !total || *cnt < 2 || !def.contains("features")) return;
    const long long n = std::llround(*cnt);
    const double full = 2 * std::numbers::pi;
    const double step = (std::abs(*total - full) <= 1e-9 ? *total / double(n) : *total / double(n - 1)) * 180 / std::numbers::pi;
    struct Trio {
        int s = -1, c1 = -1, c2 = -1;
    };
    std::vector<Trio> trios;
    auto circleIn = [&](const std::vector<int>& faces, double r) {
        for (int e : edgesOfFaces(st, faces))
            if (isClosedCircle(topo.edges[size_t(e)].ci) && std::abs(topo.edges[size_t(e)].ci.radius - r) <= MODEL_DIM_MATCH_TOL) return e;
        return -1;
    };
    for (const auto& src : def["features"]) {
        const std::string sid = src.get<std::string>();
        for (int fo : facesWithBase(st, sid + ".")) {
            const std::string& b = st.names.faces[size_t(fo)].base;
            const auto i1 = facesWithBase(st, f.id() + ".copy(1," + b + ")", true), i2 = facesWithBase(st, f.id() + ".copy(2," + b + ")", true);
            if (i1.empty()) continue;
            for (int eo : edgesOfFace(st, fo)) {
                if (!isClosedCircle(topo.edges[size_t(eo)].ci)) continue;
                const int e1 = circleIn(i1, topo.edges[size_t(eo)].ci.radius);
                if (e1 < 0) continue;
                trios.push_back({eo, e1, i2.empty() ? -1 : circleIn(i2, topo.edges[size_t(eo)].ci.radius)});
            }
        }
    }
    if (trios.empty()) return;
    std::optional<kernel::AxisLine> axis;
    if (def.contains("axis") && def["axis"].is_object() && def["axis"].contains("datum")) {
        const std::string a = def["axis"]["datum"].get<std::string>();
        const Vec3 dir = a == "axis:x" ? Vec3(1, 0, 0) : a == "axis:y" ? Vec3(0, 1, 0) : a == "axis:z" ? Vec3(0, 0, 1) : Vec3(0, 0, 0);
        if (dir.norm() > 0) axis = kernel::AxisLine{Point3::Zero(), dir};
    }
    if (!axis)
        for (const auto& t : trios) {
            if (t.c2 < 0) continue;
            const Point3 p1 = topo.edges[size_t(t.s)].ci.center, p2 = topo.edges[size_t(t.c1)].ci.center, p3 = topo.edges[size_t(t.c2)].ci.center;
            const Vec3 u = p2 - p1, v = p3 - p1, w = u.cross(v);
            if (w.squaredNorm() <= DIM_EPS) continue;
            const Point3 O = p1 + (v.squaredNorm() * w.cross(u) + u.squaredNorm() * v.cross(w)) / (2 * w.squaredNorm());
            axis = kernel::AxisLine{O, w.normalized()};
            break;
        }
    if (!axis) return;
    const Vec3 a = axis->dir.normalized();
    std::optional<doc::DimensionRef> centre;
    for (const auto& fe : st.names.faces) {
        const auto ax = kernel::revolutionAxis(kernel::geometry(P.models.kernel()).faceSurface(st.bodies.at(size_t(fe.body)).shape, fe.face));
        if (ax && 1 - std::abs(ax->dir.normalized().dot(a)) <= DIM_PARALLEL_TOL && (ax->point - axis->point).cross(a).norm() <= MODEL_DIM_MATCH_TOL) {
            centre = doc::DimensionRef{"center", fe.full};
            break;
        }
    }
    if (!centre)
        for (const auto& v : topo.vertices)
            if ((v.p - axis->point).cross(a).norm() <= MODEL_DIM_MATCH_TOL) {
                centre = doc::DimensionRef{"vertex", v.name};
                break;
            }
    if (!centre) return;
    P.place(
        [&](const ViewInfo& vi) {
            std::vector<doc::SheetDimension> v;
            if (1 - std::abs(vi.su.vp.n.dot(a)) > DIM_PARALLEL_TOL) return v;
            for (const auto& t : trios) {
                if (v.size() >= MODEL_DIM_PAIR_VARIANTS) break;
                const Point3 c1 = topo.edges[size_t(t.s)].ci.center, c2 = topo.edges[size_t(t.c1)].ci.center;
                const Point2 o(axis->point.dot(vi.su.vp.r), axis->point.dot(vi.su.vp.u));
                const Point2 q1(c1.dot(vi.su.vp.r), c1.dot(vi.su.vp.u)), q2(c2.dot(vi.su.vp.r), c2.dot(vi.su.vp.u));
                if ((q1 - o).norm() <= DIM_EPS || (q2 - o).norm() <= DIM_EPS) continue;
                doc::SheetDimension x;
                x.kind = "angle";
                x.refs = {*centre, edgeRef(st, t.s), edgeRef(st, t.c1)};
                x.angle = geom2::angleOf(Point2((q1 - o).normalized() + (q2 - o).normalized()));
                x.offset = vi.su.vp.scale * std::max((q1 - o).norm(), (q2 - o).norm()) + MODEL_DIM_OFFSET_MM;
                v.push_back(x);
            }
            return v;
        },
        [&](double x) { return nearValue(x, step); });
}

std::optional<Plane> planeOfRef(const regen::PartState& st, const kernel::Kernel& k, const Json& ref) {
    if (!ref.is_object()) return std::nullopt;
    if (ref.contains("datum")) return sketch::datumPlane(ref["datum"].get<std::string>());
    if (ref.contains("feature")) {
        if (const auto b = st.planes.find(ref["feature"].get<std::string>()); b != st.planes.end()) return b->second;
        return std::nullopt;
    }
    if (ref.contains("face")) {
        const auto rr = naming::resolve(ref["face"].get<std::string>(), naming::EntityKind::Face, st.names);
        if (rr.entities.empty()) return std::nullopt;
        const auto& fe = st.names.faces.at(size_t(rr.entities.front().index));
        const auto si = kernel::geometry(k).faceSurface(st.bodies.at(size_t(fe.body)).shape, fe.face);
        if (si.kind != kernel::SurfaceInfo::Kind::Plane) return std::nullopt;
        Plane p;
        p.origin = si.point;
        p.normal = si.dir;
        return p;
    }
    return std::nullopt;
}

void featureDimensions(Placer& P, const doc::Feature& f, const WorldTopo& topo) {
    const regen::PartState& st = P.st;
    const doc::Document& d = P.md;
    const kernel::Kernel& k = P.models.kernel();
    auto isArc = [&](int i) { return topo.edges[size_t(i)].ci.kind == kernel::CurveInfo::Kind::Circle && !topo.edges[size_t(i)].ci.closed; };
    auto isCircle = [&](int i) { return isClosedCircle(topo.edges[size_t(i)].ci); };
    auto isLine = [&](int i) { return topo.edges[size_t(i)].ci.kind == kernel::CurveInfo::Kind::Line; };
    P.srcFeature = f.id();
    if (f.type() == doc::FeatureType::Fillet) {
        P.srcParam = "radius";
        const auto r = fieldValue(d, f.edgeFeature()->size(), expr::Expected(expr::LENGTH));
        if (!r) return;
        std::vector<int> es;
        const std::vector<int> ffaces = facesWithBase(st, f.id() + ".fillet(");
        for (int i : edgesOfFaces(st, ffaces))
            if (isArc(i) && std::abs(topo.edges[size_t(i)].ci.radius - *r) <= MODEL_DIM_MATCH_TOL) es.push_back(i);
        std::vector<std::pair<int, Vec3>> tori;
        for (int fi : ffaces) {
            const auto& fe = st.names.faces.at(size_t(fi));
            const auto si = kernel::geometry(k).faceSurface(st.bodies.at(size_t(fe.body)).shape, fe.face);
            if (si.kind == kernel::SurfaceInfo::Kind::Torus && std::abs(si.minorRadius - *r) <= MODEL_DIM_MATCH_TOL) tori.push_back({fi, si.dir.normalized()});
        }
        P.place(
            [&](const ViewInfo& vi) {
                std::vector<doc::SheetDimension> v;
                for (int i : es) {
                    if (!axisAlongView(topo.edges[size_t(i)].ci.axis, vi.su.vp.n)) continue;
                    doc::SheetDimension a;
                    a.kind = "radius";
                    a.refs = {edgeRef(st, i)};
                    v.push_back(a);
                }
                for (const auto& [fi, ax] : tori) {
                    if (std::abs(ax.dot(vi.su.vp.n)) > DIM_PARALLEL_TOL) continue;
                    for (const int side : {1, -1}) {
                        doc::SheetDimension a;
                        a.kind = "radius";
                        doc::DimensionRef ref{"silhouette", st.names.faces.at(size_t(fi)).full};
                        ref.side = side;
                        a.refs = {ref};
                        v.push_back(a);
                    }
                }
                return v;
            },
            [&](double value) { return nearValue(value, *r); });
        return;
    }
    if (f.type() == doc::FeatureType::Chamfer) {
        P.srcParam = "distance";
        const auto dist = fieldValue(d, f.edgeFeature()->size(), expr::Expected(expr::LENGTH));
        if (!dist) return;
        const std::vector<int> faces = facesWithBase(st, f.id() + ".chamfer(");
        std::vector<int> cuts;
        for (int i : edgesOfFaces(st, faces)) {
            const auto& ci = topo.edges[size_t(i)].ci;
            if (isLine(i) && std::abs((ci.p2 - ci.p1).norm() - *dist * std::numbers::sqrt2) <= MODEL_DIM_MATCH_TOL) cuts.push_back(i);
        }
        std::vector<std::pair<int, int>> rims;
        if (cuts.empty())
            for (int fi : faces) {
                std::vector<int> cs;
                for (int i : edgesOfFace(st, fi))
                    if (isCircle(i)) cs.push_back(i);
                for (size_t a = 0; a < cs.size(); ++a)
                    for (size_t b = a + 1; b < cs.size(); ++b)
                        if (axisAlongView(topo.edges[size_t(cs[a])].ci.axis, topo.edges[size_t(cs[b])].ci.axis.normalized()))
                            rims.push_back({cs[a], cs[b]});
            }
        P.place(
            [&](const ViewInfo& vi) {
                std::vector<doc::SheetDimension> v;
                doc::SheetDimension a;
                a.kind = "linear";
                for (int i : cuts) {
                    const auto& ci = topo.edges[size_t(i)].ci;
                    if (std::abs((ci.p2 - ci.p1).normalized().dot(vi.su.vp.n)) > DIM_PARALLEL_TOL) continue;
                    for (const char* o : {"horizontal", "vertical"}) {
                        a.orientation = o;
                        a.refs = {edgeRef(st, i)};
                        v.push_back(a);
                    }
                }
                for (const auto& [e0, e1] : rims) {
                    a.orientation = "aligned";
                    a.refs = {edgeRef(st, e0), edgeRef(st, e1)};
                    v.push_back(a);
                }
                return v;
            },
            [&](double value) { return nearValue(value, *dist); });
        return;
    }
    if (const doc::RevolveData* rv = f.revolve(); rv && rv->angleType() != "full") {
        P.srcParam = "angle.value";
        const auto th = fieldValue(d, rv->angleValue(), expr::Expected(expr::ANGLE));
        if (!th) return;
        const double deg = *th * 180 / std::numbers::pi;
        bool placed = false;
        const auto fs = facesWithBase(st, f.id() + ".cap(start)", true), fe = facesWithBase(st, f.id() + ".cap(end)", true);
        if (*th < std::numbers::pi - 1e-12 && !fs.empty() && !fe.empty()) {
            auto normalOf = [&](int fi) {
                const auto& e = st.names.faces.at(size_t(fi));
                return kernel::geometry(k).faceSurface(st.bodies.at(size_t(e.body)).shape, e.face).dir.normalized();
            };
            const Vec3 cr = normalOf(fs[0]).cross(normalOf(fe[0]));
            if (cr.norm() > DIM_PARALLEL_TOL) {
                const Vec3 axis = cr.normalized();
                auto radial = [&](int fi) -> int {
                    for (int i : edgesOfFace(st, fi)) {
                        const auto& ci = topo.edges[size_t(i)].ci;
                        if (isLine(i) && std::abs((ci.p2 - ci.p1).normalized().dot(axis)) <= 1e-9) return i;
                    }
                    return -1;
                };
                const int es = radial(fs[0]), ee = radial(fe[0]);
                if (es >= 0 && ee >= 0)
                    placed = P.place(
                        [&](const ViewInfo& vi) {
                            std::vector<doc::SheetDimension> v;
                            if (!axisAlongView(axis, vi.su.vp.n)) return v;
                            const auto& c1 = topo.edges[size_t(es)].ci;
                            const auto& c2 = topo.edges[size_t(ee)].ci;
                            const Point2 a1 = vi.su.vp.toView(c1.p1), b1 = vi.su.vp.toView(c1.p2);
                            const Point2 a2 = vi.su.vp.toView(c2.p1), b2 = vi.su.vp.toView(c2.p2);
                            const Point2 t1 = (b1 - a1).normalized(), t2 = (b2 - a2).normalized();
                            const auto corner = geom2::lineLine(a1, t1, a2, t2, DIM_PARALLEL_TOL);
                            if (!corner) return v;
                            const Point2 O = *corner;
                            const Point2 m1 = (a1 + b1) / 2 - O, m2 = (a2 + b2) / 2 - O;
                            if (m1.norm() <= DIM_EPS || m2.norm() <= DIM_EPS) return v;
                            doc::SheetDimension a;
                            a.kind = "angle";
                            a.refs = {edgeRef(st, es), edgeRef(st, ee)};
                            a.angle = geom2::angleOf(Point2(m1.normalized() + m2.normalized()));
                            v.push_back(a);
                            return v;
                        },
                        [&](double value) { return nearValue(value, deg); });
            }
        }
        if (!placed) {
            std::vector<int> arcs;
            for (int i : edgesOfFaces(st, facesWithBase(st, f.id() + ".side(")))
                if (isArc(i)) arcs.push_back(i);
            P.place(
                [&](const ViewInfo& vi) {
                    std::vector<doc::SheetDimension> v;
                    for (int i : arcs) {
                        if (!axisAlongView(topo.edges[size_t(i)].ci.axis, vi.su.vp.n)) continue;
                        doc::SheetDimension a;
                        a.kind = "angle";
                        a.refs = {edgeRef(st, i)};
                        v.push_back(a);
                    }
                    return v;
                },
                [&](double value) { return nearValue(value, deg); });
        }
        return;
    }
    if (f.type() == doc::FeatureType::Hole) {
        const Json& def = f.pattern()->def();
        const std::string kind = def.value("kind", std::string("simple"));
        if (kind == "tapped") {
            threadDesignations(P, f.id(), topo);
            return;
        }
        std::vector<std::string> walls = {"s1"};
        if (kind == "counterbore") walls.push_back("s3");
        if (kind == "countersink") walls.push_back("s5");
        for (const auto& w : walls) {
            P.srcParam = w == "s1" ? "diameter" : "";
            std::vector<int> cs;
            for (int i : edgesOfFaces(st, facesWithBase(st, f.id() + ".side(" + w + "/")))
                if (isCircle(i)) cs.push_back(i);
            if (w == "s5")
                std::stable_sort(cs.begin(), cs.end(), [&](int a, int b) { return topo.edges[size_t(a)].ci.radius > topo.edges[size_t(b)].ci.radius + MODEL_DIM_MATCH_TOL; });
            P.place([&](const ViewInfo& vi) {
                std::vector<doc::SheetDimension> v;
                for (int i : cs) {
                    if (!axisAlongView(topo.edges[size_t(i)].ci.axis, vi.su.vp.n)) continue;
                    if (w == "s5" && std::abs(topo.edges[size_t(i)].ci.radius - topo.edges[size_t(cs[0])].ci.radius) > MODEL_DIM_MATCH_TOL) continue;
                    doc::SheetDimension a;
                    a.kind = "diameter";
                    a.refs = {edgeRef(st, i)};
                    v.push_back(a);
                }
                return v;
            });
        }
        return;
    }
    if (f.type() == doc::FeatureType::ConnectionCut) {
        if (!f.pattern() || !f.pattern()->def().contains("revolve")) return;
        if (f.pattern()->def().contains("thread")) {
            threadDesignations(P, f.id(), topo);
            return;
        }
        std::vector<std::vector<int>> byRadius;
        for (int i : edgesOfFaces(st, facesWithBase(st, f.id() + ".side("))) {
            if (!isCircle(i)) continue;
            auto g = std::find_if(byRadius.begin(), byRadius.end(), [&](const std::vector<int>& x) {
                return std::abs(topo.edges[size_t(x[0])].ci.radius - topo.edges[size_t(i)].ci.radius) <= MODEL_DIM_MATCH_TOL;
            });
            if (g == byRadius.end()) byRadius.push_back({i});
            else g->push_back(i);
        }
        for (const auto& cs : byRadius)
            P.place([&](const ViewInfo& vi) {
                std::vector<doc::SheetDimension> v;
                for (const bool endOn : {true, false})
                    for (int i : cs) {
                        const bool along = axisAlongView(topo.edges[size_t(i)].ci.axis, vi.su.vp.n);
                        if (endOn != along || (!along && std::abs(topo.edges[size_t(i)].ci.axis.normalized().dot(vi.su.vp.n)) > DIM_PARALLEL_TOL)) continue;
                        doc::SheetDimension a;
                        a.kind = endOn ? "diameter" : "linear";
                        if (!endOn) a.orientation = "aligned";
                        a.refs = {edgeRef(st, i)};
                        v.push_back(a);
                    }
                return v;
            });
        return;
    }
    if (f.type() == doc::FeatureType::Thread) {
        threadDesignations(P, f.id(), topo);
        return;
    }
    if (f.type() == doc::FeatureType::Shell) {
        P.srcParam = "thickness";
        const Json& def = f.pattern()->def();
        const auto t = jsonValue(d, def, "thickness", expr::Expected(expr::LENGTH));
        if (!t) return;
        const std::string pre = f.id() + ".inner(";
        for (int fi : facesWithBase(st, pre)) {
            const std::string& b = st.names.faces[size_t(fi)].base;
            if (b.back() != ')') continue;
            const auto outer = facesWithBase(st, b.substr(pre.size(), b.size() - pre.size() - 1), true);
            if (!outer.empty() && placeParallel(P, {fi}, outer, *t)) return;
        }
        return;
    }
    if (f.type() == doc::FeatureType::Draft) {
        P.srcParam = "angle";
        const Json& def = f.pattern()->def();
        const auto al = jsonValue(d, def, "angle", expr::Expected(expr::ANGLE));
        if (!al || !def.contains("faces") || !def.contains("neutral") || !P.constructions) return;
        const double deg = *al * 180 / std::numbers::pi;
        const std::optional<Plane> neutral = planeOfRef(st, k, def["neutral"]);
        if (!neutral) return;
        Vec3 D = neutral->normal.normalized();
        if (def.value("reverse", false)) D = -D;
        for (const auto& fn : def["faces"]) {
            const auto rf = naming::resolvedIndices(fn.get<std::string>(), naming::EntityKind::Face, st.names, false);
            if (rf.empty()) continue;
            for (int i : edgesOfFace(st, rf.front())) {
                if (!isLine(i)) continue;
                const auto& ci = topo.edges[size_t(i)].ci;
                const Vec3 t3 = (ci.p2 - ci.p1).normalized();
                if (!nearValue(std::acos(std::clamp(std::abs(t3.dot(D)), 0.0, 1.0)) * 180 / std::numbers::pi, deg)) continue;
                const bool first = std::abs((ci.p1 - neutral->origin).dot(neutral->normal.normalized())) <=
                                   std::abs((ci.p2 - neutral->origin).dot(neutral->normal.normalized()));
                const Point3 V = first ? ci.p1 : ci.p2, W = first ? ci.p2 : ci.p1;
                const WorldTopo::Vertex* vx = nullptr;
                for (const auto& v : topo.vertices)
                    if ((v.p - V).norm() <= MODEL_DIM_MATCH_TOL) vx = &v;
                if (!vx) continue;
                const std::string edgeName = edgeRef(st, i).name;
                if (std::any_of(P.existing.begin(), P.existing.end(), [&](const doc::SheetDimension& x) {
                        return x.kind == "angle" && x.refs.size() == 2 && x.refs[0].name == edgeName && x.refs[1].kind == "construction";
                    }))
                    return;
                for (const auto& vi : P.views) {
                    const Vec3& n = vi.su.vp.n;
                    if (std::abs(D.dot(n)) > DIM_PARALLEL_TOL || std::abs(t3.dot(n)) > DIM_PARALLEL_TOL) continue;
                    const Point2 v2(V.dot(vi.su.vp.r), V.dot(vi.su.vp.u)), w2(W.dot(vi.su.vp.r), W.dot(vi.su.vp.u));
                    Point2 d2(D.dot(vi.su.vp.r), D.dot(vi.su.vp.u));
                    const Point2 e2 = w2 - v2;
                    if (d2.norm() <= DIM_EPS || e2.norm() <= DIM_EPS) continue;
                    d2.normalize();
                    if (d2.dot(e2) < 0) d2 = -d2;
                    doc::SheetConstruction cs;
                    cs.id = "~d" + f.id();
                    cs.kind = "axis";
                    cs.view = vi.v->id();
                    doc::ConstructionPoint q0, q1;
                    q0.xy = {v2.x(), v2.y()};
                    q0.bind = "vertex";
                    q0.name = vx->name;
                    const Point2 far = v2 + e2.norm() * d2;
                    q1.xy = {far.x(), far.y()};
                    cs.points = {q0, q1};
                    P.constructions->push_back(cs);
                    doc::SheetDimension a;
                    a.kind = "angle";
                    a.view = vi.v->id();
                    a.refs = {edgeRef(st, i), doc::DimensionRef{"construction", cs.id}};
                    a.angle = geom2::angleOf(Point2(e2.normalized() + d2));
                    a.offset = std::max(MODEL_DIM_ANGLE_RADIUS_MM, vi.su.vp.scale * e2.norm() * 0.6);
                    a.source = Json{{"feature", f.id()}, {"param", "angle"}};
                    ++P.placedOnView[a.view];
                    P.out.push_back(std::move(a));
                    return;
                }
            }
        }
        return;
    }
    if (f.type() == doc::FeatureType::Pattern) {
        const Json& def = f.pattern()->def();
        if (def.value("mode", std::string()) == "circular") {
            circularPatternStep(P, f, topo);
            return;
        }
        if (def.value("mode", std::string()) != "linear" || !def.contains("directions") || !def.contains("features")) return;
        const auto& dirs = def["directions"];
        for (size_t j = 0; j < dirs.size() && j < 2; ++j) {
            P.srcParam = "directions." + std::to_string(j) + ".spacing";
            const auto sp = jsonValue(d, dirs[j], "spacing", expr::Expected(expr::LENGTH));
            const auto cnt = jsonValue(d, dirs[j], "count", expr::Expected(expr::DIMLESS));
            if (!sp || !cnt || *cnt < 2) continue;
            const std::string label = dirs.size() == 1 ? "1" : j == 0 ? "1_0" : "0_1";
            bool done = false;
            for (const auto& src : def["features"]) {
                if (done) break;
                const std::string sid = src.get<std::string>();
                std::vector<std::pair<int, int>> pairs;
                for (int fo : facesWithBase(st, sid + ".")) {
                    const std::string& b = st.names.faces[size_t(fo)].base;
                    const auto inst = facesWithBase(st, f.id() + ".copy(" + label + "," + b + ")", true);
                    if (inst.empty()) continue;
                    for (int eo : edgesOfFace(st, fo)) {
                        if (!isCircle(eo)) continue;
                        for (int ei : edgesOfFaces(st, inst))
                            if (isCircle(ei) && std::abs(topo.edges[size_t(ei)].ci.radius - topo.edges[size_t(eo)].ci.radius) <= MODEL_DIM_MATCH_TOL)
                                pairs.push_back({eo, ei});
                    }
                    for (size_t vo = 0; vo < st.names.vertices.size() && pairs.empty(); ++vo) {
                        const auto& fv = st.names.vertices[vo].faces;
                        if (std::find(fv.begin(), fv.end(), fo) == fv.end()) continue;
                        for (size_t vi = 0; vi < st.names.vertices.size(); ++vi) {
                            const auto& fw = st.names.vertices[vi].faces;
                            if (std::find(fw.begin(), fw.end(), inst[0]) != fw.end()) pairs.push_back({-1 - int(vo), -1 - int(vi)});
                        }
                    }
                }
                auto ref = [&](int x) {
                    return x >= 0 ? edgeRef(st, x) : doc::DimensionRef{"vertex", st.names.vertices.at(size_t(-1 - x)).full};
                };
                done = P.place(
                    [&](const ViewInfo&) {
                        std::vector<doc::SheetDimension> v;
                        for (const auto& [x, y] : pairs) {
                            if (v.size() >= 4 * MODEL_DIM_PAIR_VARIANTS) break;
                            doc::SheetDimension a;
                            a.kind = "linear";
                            a.orientation = "aligned";
                            a.refs = {ref(x), ref(y)};
                            v.push_back(a);
                        }
                        return v;
                    },
                    [&](double x) { return nearValue(x, *sp); });
            }
        }
        return;
    }
    if (f.type() == doc::FeatureType::Plane) {
        P.srcParam = "distance";
        const Json& def = f.refGeom()->def();
        const auto it = st.planes.find(f.id());
        if (def.value("mode", std::string()) != "offset" || it == st.planes.end() || !def.contains("ref")) return;
        const auto dist = jsonValue(d, def, "distance", expr::Expected(expr::LENGTH));
        if (!dist || *dist <= MODEL_DIM_VALUE_TOL) return;
        const std::optional<Plane> base = planeOfRef(st, k, def["ref"]);
        if (!base) return;
        const auto fa = facesInPlane(st, k, it->second.origin, it->second.normal), fb = facesInPlane(st, k, base->origin, base->normal);
        if (!fa.empty() && !fb.empty()) placeParallel(P, fa, fb, *dist);
        return;
    }
}

std::string constraintValue(const doc::Feature& f, const std::string& id) {
    if (const sketch::SketchData* sk = f.sketchData())
        for (const auto& c : sk->constraints)
            if (c.id == id && c.value) return *c.value;
    return {};
}

void circularPatternHoles(Placer& P, const doc::Element& el) {
    const regen::PartState& st = P.st;
    const kernel::Kernel& k = P.models.kernel();
    int temp = 0;
    for (const auto& fp : el.features()) {
        const doc::Feature& f = *fp;
        if (f.suppressed() || f.type() != doc::FeatureType::Pattern || !f.pattern()) continue;
        const Json& def = f.pattern()->def();
        if (def.value("mode", std::string()) != "circular") continue;
        std::vector<std::string> sources;
        if (def.contains("features") && def["features"].is_array())
            for (const auto& x : def["features"])
                if (x.is_string()) sources.push_back(x.get<std::string>());
        auto ofPattern = [&](const std::string& base) {
            if (base.rfind(f.id() + ".copy(", 0) == 0) return true;
            return std::any_of(sources.begin(), sources.end(), [&](const std::string& id) { return base.rfind(id + ".", 0) == 0; });
        };
        struct Hole {
            int face;
            Vec3 dir;
            Point3 at;
            double radius;
        };
        std::vector<std::vector<Hole>> groups;
        std::set<std::pair<int, int>> seen;
        for (size_t fi = 0; fi < st.names.faces.size(); ++fi) {
            const auto& fe = st.names.faces[fi];
            if (!ofPattern(fe.base) || !seen.insert({fe.body, fe.face}).second) continue;
            const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(st.bodies.at(size_t(fe.body)).shape, fe.face);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder || si.convex) continue;
            const Hole h{int(fi), si.dir.normalized(), si.point, si.radius};
            auto g = std::find_if(groups.begin(), groups.end(), [&](const std::vector<Hole>& x) {
                return std::abs(x[0].radius - h.radius) <= MODEL_DIM_MATCH_TOL && 1 - std::abs(x[0].dir.dot(h.dir)) <= DIM_PARALLEL_TOL;
            });
            if (g == groups.end()) groups.push_back({h});
            else if (std::none_of(g->begin(), g->end(), [&](const Hole& x) { return (h.at - x.at).cross(x.dir).norm() <= MODEL_DIM_MATCH_TOL; }))
                g->push_back(h);
        }
        for (const auto& g : groups) {
            if (g.size() < 3) continue;
            const Vec3 a = g[0].dir;
            auto onPlane = [&](const Point3& p) { return Point3(p - (p - g[0].at).dot(a) * a); };
            const Point3 p1 = onPlane(g[0].at), p2 = onPlane(g[1].at), p3 = onPlane(g[2].at);
            const Vec3 u = p2 - p1, v = p3 - p1, w = u.cross(v);
            if (w.squaredNorm() <= DIM_EPS) continue;
            const Point3 O = p1 + (v.squaredNorm() * w.cross(u) + u.squaredNorm() * v.cross(w)) / (2 * w.squaredNorm());
            const double rho = (p1 - O).norm();
            if (std::any_of(g.begin(), g.end(), [&](const Hole& h) { return std::abs((onPlane(h.at) - O).norm() - rho) > MODEL_DIM_MATCH_TOL; }))
                continue;
            for (const auto& id : sources) {
                P.skipRadial[id].push_back(rho);
                if (const auto sf = el.find(id)) {
                    if (const auto* ex = sf->extrude()) P.skipRadial[ex->sketch()].push_back(rho);
                    else if (const auto* rv = sf->revolve()) P.skipRadial[rv->sketch()].push_back(rho);
                }
            }
            const ViewInfo* vi = nullptr;
            for (const auto& x : P.views)
                if (1 - std::abs(x.su.vp.n.dot(a)) <= DIM_PARALLEL_TOL) {
                    vi = &x;
                    break;
                }
            if (!vi || !P.drawingEl) continue;
            std::set<std::string> holeFaces;
            for (const auto& h : g) holeFaces.insert(st.names.faces[size_t(h.face)].full);
            std::string consId;
            bool dimensioned = false;
            for (const auto& sh : P.drawingEl->sheets()) {
                const doc::Sheet& s0 = sh.id() == P.sheet.id() ? P.sheet : sh;
                for (const auto& cs : s0.constructions()) {
                    if (cs.kind != "pitchCircle" ||
                        std::none_of(P.allViews.begin(), P.allViews.end(), [&](const ViewInfo& x) { return x.v->id() == cs.view; }))
                        continue;
                    if (std::none_of(cs.points.begin(), cs.points.end(), [&](const doc::ConstructionPoint& q) { return q.bind == "center" && holeFaces.count(q.name); }))
                        continue;
                    if (&s0 == &P.sheet) consId = cs.id;
                    for (const auto& dm : s0.dimensions())
                        for (const auto& r : dm.refs) dimensioned = dimensioned || (r.kind == "construction" && r.name == cs.id);
                }
            }
            if (dimensioned) continue;
            if (consId.empty()) {
                if (!P.constructions) continue;
                doc::SheetConstruction cs;
                cs.id = "~" + std::to_string(++temp);
                cs.kind = "pitchCircle";
                cs.view = vi->v->id();
                for (size_t i = 0; i < 3; ++i) {
                    doc::ConstructionPoint q;
                    q.xy = {g[i].at.dot(vi->su.vp.r), g[i].at.dot(vi->su.vp.u)};
                    q.bind = "center";
                    q.name = st.names.faces[size_t(g[i].face)].full;
                    cs.points.push_back(std::move(q));
                }
                consId = cs.id;
                P.constructions->push_back(std::move(cs));
            }
            doc::SheetDimension dm;
            dm.kind = "diameter";
            dm.view = vi->v->id();
            dm.refs = {doc::DimensionRef{"construction", consId}};
            dm.offset = vi->su.vp.scale * rho + MODEL_DIM_OFFSET_MM;
            dm.angle = MODEL_DIM_CIRCLE_ANGLE;
            ++P.placedOnView[dm.view];
            P.out.push_back(std::move(dm));
        }
    }
}

void groupSketchDimensions(std::vector<doc::SheetDimension>& out, size_t from) {
    auto key = [](const doc::DimensionRef& r) { return r.kind + "\x1f" + r.name + "\x1f" + std::to_string(r.side) + "\x1f" + r.arc + "\x1f" + r.name2; };
    std::vector<doc::SheetDimension> kept(out.begin(), out.begin() + std::ptrdiff_t(from)), groups;
    std::vector<bool> used(out.size(), false);
    for (size_t i = from; i < out.size(); ++i) {
        const auto& a = out[i];
        if (used[i] || a.kind != "linear" || a.refs.size() != 2 || (a.orientation != "horizontal" && a.orientation != "vertical")) continue;
        std::vector<size_t> same;
        for (size_t j = i; j < out.size(); ++j)
            if (!used[j] && out[j].kind == "linear" && out[j].refs.size() == 2 && out[j].view == a.view && out[j].orientation == a.orientation)
                same.push_back(j);
        if (same.size() < 2) continue;
        std::map<std::string, int> freq;
        for (size_t j : same)
            for (const auto& r : out[j].refs) ++freq[key(r)];
        std::string base;
        int best = 1;
        for (size_t j : same)
            for (const auto& r : out[j].refs)
                if (freq[key(r)] > best) best = freq[key(r)], base = key(r);
        if (!base.empty()) {
            doc::SheetDimension g;
            g.kind = "baseline";
            g.view = a.view;
            g.orientation = a.orientation;
            g.offset = MODEL_DIM_OFFSET_MM;
            for (size_t j : same) {
                const auto& r = out[j].refs;
                const int bi = key(r[0]) == base ? 0 : key(r[1]) == base ? 1 : -1;
                if (bi < 0) continue;
                if (g.refs.empty()) g.refs.push_back(r[size_t(bi)]);
                g.refs.push_back(r[size_t(1 - bi)]);
                used[j] = true;
            }
            groups.push_back(std::move(g));
            continue;
        }
        for (size_t start : same) {
            const auto& r = out[start].refs;
            const bool end0 = freq[key(r[0])] == 1, end1 = freq[key(r[1])] == 1;
            if (!end0 && !end1) continue;
            std::vector<doc::DimensionRef> refs = {end0 ? r[0] : r[1], end0 ? r[1] : r[0]};
            std::vector<size_t> p = {start};
            for (bool grown = true; grown;) {
                grown = false;
                for (size_t j : same)
                    if (std::find(p.begin(), p.end(), j) == p.end())
                        for (int s2 = 0; s2 < 2; ++s2)
                            if (key(out[j].refs[size_t(s2)]) == key(refs.back())) {
                                refs.push_back(out[j].refs[size_t(1 - s2)]);
                                p.push_back(j);
                                grown = true;
                                break;
                            }
            }
            if (p.size() >= 2) {
                doc::SheetDimension g;
                g.kind = "chain";
                g.view = a.view;
                g.orientation = a.orientation;
                g.offset = MODEL_DIM_OFFSET_MM;
                g.refs = std::move(refs);
                for (size_t j : p) used[j] = true;
                groups.push_back(std::move(g));
                break;
            }
        }
    }
    for (size_t i = from; i < out.size(); ++i)
        if (!used[i]) kept.push_back(out[i]);
    for (auto& g : groups) kept.push_back(std::move(g));
    out = std::move(kept);
}

void partDimensions(Placer& P, const doc::Element& el) {
    const regen::PartState& st = P.st;
    const WorldTopo topo = worldTopo(st, P.models.kernel());
    auto flush = [&](std::vector<Candidate>& cands, const doc::Feature& f) {
        const size_t from = P.out.size();
        struct Group {
            Placer& P;
            size_t from;
            bool sketch;
            ~Group() {
                if (sketch) groupSketchDimensions(P.out, from);
            }
        } group{P, from, f.sketchData() != nullptr};
        for (auto& cd : cands) {
            if (const auto sk = P.skipRadial.find(f.id()); sk != P.skipRadial.end() && cd.value &&
                std::any_of(sk->second.begin(), sk->second.end(), [&](double r) { return nearValue(*cd.value, r); }))
                continue;
            const int elsewhere = P.elsewhere;
            const bool placed = P.place(
                [&](const ViewInfo& vi) {
                    std::vector<doc::SheetDimension> v;
                    const Vec3 n = vi.su.vp.n;
                    const bool inPlane = !(cd.normal && 1 - std::abs(cd.normal->normalized().dot(n)) > DIM_PARALLEL_TOL) &&
                                         !(cd.along && std::abs(cd.along->dot(n)) > DIM_PARALLEL_TOL);
                    if (!inPlane) {
                        if (cd.endOnAxis && 1 - std::abs(cd.endOnAxis->dot(n)) <= DIM_PARALLEL_TOL) {
                            doc::SheetDimension a;
                            a.kind = "diameter";
                            a.refs = cd.dim.refs;
                            v.push_back(a);
                        }
                        return v;
                    }
                    std::vector<doc::SheetDimension> alts{cd.dim};
                    alts.insert(alts.end(), cd.alts.begin(), cd.alts.end());
                    for (doc::SheetDimension a : alts) {
                        if (cd.xAxis) {
                            const Vec3 ax = cd.xAxis->normalized();
                            if (1 - std::abs(ax.dot(vi.su.vp.r)) <= DIM_PARALLEL_TOL) a.orientation = "horizontal";
                            else if (1 - std::abs(ax.dot(vi.su.vp.u)) <= DIM_PARALLEL_TOL) a.orientation = "vertical";
                        }
                        if (cd.silhouetteNormal && cd.silhouetteNormal->dot(n) < 0)
                            for (auto& r : a.refs)
                                if (r.kind == "silhouette") r.side = -r.side;
                        if (a.kind != "angle" || a.refs.size() != 2) {
                            v.push_back(a);
                            continue;
                        }
                        const Ctx c = P.ctx(vi);
                        auto g1 = refGeom(c, a.refs[0]), g2 = refGeom(c, a.refs[1]);
                        if (!g1 || !g2 || g1->kind != RefGeom::Kind::Segment || g2->kind != RefGeom::Kind::Segment) continue;
                        const Point2 t1 = (g1->b - g1->a).normalized(), t2 = (g2->b - g2->a).normalized();
                        for (const auto& [s1, s2] : {std::pair{1.0, 1.0}, {1.0, -1.0}, {-1.0, 1.0}, {-1.0, -1.0}}) {
                            const Point2 u = s1 * t1 + s2 * t2;
                            if (u.norm() <= DIM_EPS) continue;
                            a.angle = geom2::angleOf(u);
                            v.push_back(a);
                        }
                    }
                    return v;
                },
                cd.value ? std::function<bool(double)>([w = *cd.value](double value) { return nearValue(value, w); }) : std::function<bool(double)>());
            if (!placed && P.elsewhere == elsewhere) P.report(f, cd.constraint, constraintValue(f, cd.constraint));
        }
        cands.clear();
    };
    const auto vars = regen::documentVariables(P.md);
    const auto units = regen::documentUnits(P.md);
    std::vector<Candidate> cands;
    for (const auto& fp : el.features()) {
        const doc::Feature& f = *fp;
        if (f.suppressed()) continue;
        const auto se = st.sketches.find(f.id());
        if (const sketch::SketchData* sk = f.sketchData(); sk && se != st.sketches.end()) {
            std::vector<std::string> skipped;
            cands = sketchCandidates(P.md, *sk, se->second, topo, &st, &skipped);
            for (const auto& id : skipped) P.report(f, id, constraintValue(f, id));
            flush(cands, f);
            continue;
        }
        if (const doc::ExtrudeData* x = f.extrude(); x && (x->endType() == "blind" || x->endType() == "symmetric")) {
            const auto se2 = st.sketches.find(x->sketch());
            if (se2 == st.sketches.end()) continue;
            auto q = expr::evaluateField(x->depth(), expr::Expected(expr::LENGTH), vars.env(), units);
            if (!q) continue;
            const double depth = std::abs(q->value);
            const Plane& fr = se2->second.frame;
            const Vec3 N = fr.normal.normalized();
            for (const auto& e : topo.edges) {
                if (e.ci.kind != kernel::CurveInfo::Kind::Line) continue;
                const Vec3 v = e.ci.p2 - e.ci.p1;
                if (std::abs(v.norm() - depth) > MODEL_DIM_MATCH_TOL || v.normalized().cross(N).norm() > DIM_PARALLEL_TOL) continue;
                const double h1 = (e.ci.p1 - fr.origin).dot(N), h2 = (e.ci.p2 - fr.origin).dot(N);
                const bool onPlane = x->endType() == "blind" ? std::min(std::abs(h1), std::abs(h2)) <= MODEL_DIM_MATCH_TOL
                                                           : std::abs(h1 + h2) <= MODEL_DIM_MATCH_TOL;
                if (!onPlane) continue;
                Candidate cd;
                cd.along = N;
                cd.dim.kind = "linear";
                cd.dim.orientation = "aligned";
                cd.dim.refs.push_back({"edge", e.name});
                cands.push_back(std::move(cd));
                break;
            }
            if (cands.empty()) P.report(f, {}, x->depth());
            P.srcFeature = f.id();
            P.srcParam = "end.depth";
            flush(cands, f);
            P.srcParam.clear();
            continue;
        }
        const int attempts = P.attempts, successes = P.successes, elsewhere = P.elsewhere;
        featureDimensions(P, f, topo);
        P.srcParam.clear();
        if (P.attempts > attempts && P.successes == successes && P.elsewhere == elsewhere) P.report(f, {}, {});
    }
}

bool visibleBody(const regen::PartState& st, int body, const std::set<std::string>& hidden) {
    const std::string& id = st.bodies.at(size_t(body)).id;
    return !hidden.count(regen::topInstanceOf(id));
}

bool overallReference(const doc::SheetDimension& a) {
    return a.kind == "linear" && (a.reference || (a.prefix && a.prefix->rfind("(", 0) == 0));
}

void gearDimensions(Placer& P) {
    for (const auto& ge : detail::dimensionRims(P.st)) {
        if (ge.internal || !(ge.da > 0) || !(ge.width > 0)) continue;
        const Vec3 a = ge.dir.normalized(), ref = ge.ref.normalized();
        auto across = [&](const ViewInfo& vi) { return std::abs(a.dot(vi.su.vp.n)) <= DIM_PARALLEL_TOL; };
        auto inSector = [&](const ViewInfo& vi, int side) {
            if (!ge.sector) return true;
            const Vec3 w = double(side) * vi.su.vp.n.cross(a).normalized();
            double t = std::atan2(w.dot(a.cross(ref)), w.dot(ref)) - ge.start;
            t = std::fmod(t, TWO_PI);
            if (t < 0) t += TWO_PI;
            return t <= ge.angle + DIM_PARALLEL_TOL;
        };
        auto linear = [&](std::vector<doc::DimensionRef> refs) {
            doc::SheetDimension x;
            x.kind = "linear";
            x.orientation = "aligned";
            x.refs = std::move(refs);
            return x;
        };
        P.place(
            [&](const ViewInfo& vi) -> std::vector<doc::SheetDimension> {
                if (!across(vi) || !inSector(vi, 1) || !inSector(vi, -1)) return {};
                return {linear({{"gear", ge.feature, 1}, {"gear", ge.feature, -1}})};
            },
            [&](double v) { return nearValue(v, ge.da); });
        P.place(
            [&](const ViewInfo& vi) -> std::vector<doc::SheetDimension> {
                if (!across(vi)) return {};
                for (const int side : {1, -1})
                    if (inSector(vi, side)) return {linear({{"gear", ge.feature, side}})};
                return {};
            },
            [&](double v) { return nearValue(v, ge.width); });
        if (!ge.sector || !(ge.angle < PI)) continue;
        P.place(
            [&](const ViewInfo& vi) -> std::vector<doc::SheetDimension> {
                if (1 - std::abs(a.dot(vi.su.vp.n)) > DIM_PARALLEL_TOL) return {};
                doc::SheetDimension x, y;
                x.kind = y.kind = "angle";
                x.refs = {{"gear", ge.feature, -1}, {"gear", ge.feature, 1}};
                y.refs = {x.refs[1], x.refs[0]};
                return {x, y};
            },
            [&](double v) { return nearValue(v, ge.angle * RAD_TO_DEG); });
    }
}

void overallDimensions(Placer& P, const std::function<bool(int)>& visible, bool part) {
    const regen::PartState& st = P.st;
    const kernel::Kernel& k = P.models.kernel();
    BBox3 box;
    for (size_t b = 0; b < st.bodies.size(); ++b)
        if (visible(int(b))) box.extend(kernel::measure(k).bbox(st.bodies[b].shape));
    if (box.isEmpty()) return;
    std::array<bool, 3>& done = P.overallDone;
    for (const auto& vi : P.views) {
        const Ctx c = P.ctx(vi);
        for (const Vec3* dir : {&vi.su.vp.r, &vi.su.vp.u}) {
            int ax = -1;
            for (int i = 0; i < 3; ++i)
                if (1 - std::abs(dir->dot(Vec3::Unit(i))) <= DIM_PARALLEL_TOL) ax = i;
            if (ax < 0 || done[size_t(ax)]) continue;
            const Vec3 D = Vec3::Unit(ax);
            const double lo = box.min()[ax], hi = box.max()[ax];
            if (hi - lo <= DIM_EPS) continue;
            if (part && P.covered(D, hi - lo)) {
                done[size_t(ax)] = true;
                continue;
            }
            auto onLevel = [&](const Point3& p, double level) { return std::abs(p.dot(D) - level) <= MODEL_DIM_MATCH_TOL; };
            auto segEnds = [&](int i) -> std::optional<std::pair<Point3, Point3>> {
                const auto& e = st.names.edges.at(size_t(i));
                if (!visible(e.body)) return std::nullopt;
                auto g = edgeGeom(c, i);
                if (!g || g->kind != RefGeom::Kind::Segment) return std::nullopt;
                return std::pair{g->p1, g->p2};
            };
            auto curveAt = [&](const RefGeom& g, double level) {
                auto p = curveExtreme(c, g, level == hi ? D : Vec3(-D));
                return p && onLevel(*p, level);
            };
            auto resolves = [&](const doc::DimensionRef& ref) { return bool(refGeom(c, ref)); };
            auto extreme = [&](double level) -> std::optional<doc::DimensionRef> {
                for (const auto& v : st.names.vertices)
                    if (visible(v.body) && onLevel(kernel::measure(k).vertexPoint(st.bodies.at(size_t(v.body)).shape, v.vertex), level))
                        if (const doc::DimensionRef ref{"vertex", v.full}; resolves(ref)) return ref;
                for (size_t i = 0; i < st.names.edges.size(); ++i)
                    if (const auto se = segEnds(int(i)); se && onLevel(se->first, level) && onLevel(se->second, level) && resolves(edgeRef(st, int(i))))
                        return edgeRef(st, int(i));
                for (size_t i = 0; i < st.names.faces.size(); ++i) {
                    const auto& fe = st.names.faces[i];
                    if (!visible(fe.body)) continue;
                    for (const int side : {1, -1}) {
                        auto g = faceLineGeom(c, int(i), false, side);
                        if (g && g->kind == RefGeom::Kind::Segment && onLevel(g->p1, level) && onLevel(g->p2, level))
                            if (const doc::DimensionRef ref{"silhouette", fe.full, side}; resolves(ref)) return ref;
                    }
                    const auto si = kernel::geometry(k).faceSurface(st.bodies.at(size_t(fe.body)).shape, fe.face);
                    if (si.kind == kernel::SurfaceInfo::Kind::Sphere && (onLevel(si.point + si.radius * D, level) || onLevel(si.point - si.radius * D, level)))
                        if (auto g = faceLineGeom(c, int(i), false, 0); g && g->kind == RefGeom::Kind::Circle)
                            if (const doc::DimensionRef ref{"silhouette", fe.full, 0, "far"}; resolves(ref)) return ref;
                }
                for (size_t i = 0; i < st.names.edges.size(); ++i) {
                    if (!visible(st.names.edges[i].body)) continue;
                    auto g = edgeGeom(c, int(i));
                    if (const doc::DimensionRef ref{"edge", st.names.edges[i].full, 0, "far"}; g && g->kind == RefGeom::Kind::Curve && curveAt(*g, level) && resolves(ref))
                        return ref;
                }
                for (size_t i = 0; i < st.names.faces.size(); ++i) {
                    const auto& fe = st.names.faces[i];
                    if (!visible(fe.body)) continue;
                    for (const int side : {1, -1}) {
                        auto g = faceLineGeom(c, int(i), false, side);
                        if (const doc::DimensionRef ref{"silhouette", fe.full, side, "far"}; g && g->kind == RefGeom::Kind::Curve && curveAt(*g, level) && resolves(ref))
                            return ref;
                    }
                }
                return std::nullopt;
            };
            doc::SheetDimension a;
            a.kind = "linear";
            a.orientation = dir == &vi.su.vp.r ? "horizontal" : "vertical";
            a.reference = true;
            const auto rl = extreme(lo), rh = extreme(hi);
            if (rl && rh) {
                a.refs = {*rl, *rh};
                if (rl->kind == "silhouette" && rh->kind == "silhouette" && rl->name == rh->name && rl->side == -rh->side && rl->side != 0)
                    a.prefix = "\xC3\x98";
            } else {
                for (size_t i = 0; i < st.names.edges.size() && a.refs.empty(); ++i) {
                    const auto se = segEnds(int(i));
                    if (!se || !edgeGeom(c, int(i))->edgeOn) continue;
                    if ((onLevel(se->first, lo) && onLevel(se->second, hi)) || (onLevel(se->first, hi) && onLevel(se->second, lo))) {
                        a.refs = {edgeRef(st, int(i))};
                        a.prefix = "\xC3\x98";
                    }
                }
            }
            if (P.tryVariant(a, vi, [&](double value) { return nearValue(value, hi - lo); })) done[size_t(ax)] = true;
        }
    }
}

void flatDimensions(Placer& P) {
    overallDimensions(P, [](int) { return true; }, false);
    const regen::PartState& st = P.st;
    for (const auto& vi : P.views) {
        if (!facesFlat(vi.su.bends, vi.su.vp.n)) continue;
        const Ctx c = P.ctx(vi);
        struct Seg {
            int edge;
            Point2 a, b;
        };
        std::vector<Seg> segs;
        for (size_t i = 0; i < st.names.edges.size(); ++i) {
            auto g = edgeGeom(c, int(i));
            if (!g || g->kind != RefGeom::Kind::Segment || g->edgeOn || (g->b - g->a).norm() <= DIM_EPS) continue;
            segs.push_back({int(i), g->a, g->b});
        }
        for (const auto& b : vi.su.bends) {
            if (isBendPart(b)) continue;
            const Point2 A = c.vp.toView(b.a), B = c.vp.toView(b.b);
            if ((B - A).norm() <= DIM_EPS) continue;
            const Point2 t = (B - A).normalized();
            Point2 dn(-t.y(), t.x());
            if (dn.x() < -DIM_PARALLEL_TOL || (std::abs(dn.x()) <= DIM_PARALLEL_TOL && dn.y() < 0)) dn = -dn;
            const Seg* base = nullptr;
            double best = 1e300;
            for (const auto& sg : segs) {
                if (std::abs(cross2(Point2((sg.b - sg.a).normalized()), t)) > DIM_PARALLEL_TOL) continue;
                const double sv = (sg.a - A).dot(dn);
                if (std::abs(sv) > DIM_EPS && sv < best - DIM_EPS) best = sv, base = &sg;
            }
            if (!base) continue;
            doc::SheetDimension a;
            a.kind = "linear";
            a.orientation = "aligned";
            a.refs = {edgeRef(st, base->edge), doc::DimensionRef{"bend", b.name, 0, {}}};
            P.tryVariant(a, vi, [](double v) { return v > DIM_EPS; });
        }
        break;
    }
}

void assemblyDimensions(Placer& P, const doc::Element& el) {
    const regen::PartState& st = P.st;
    const kernel::Kernel& k = P.models.kernel();
    std::set<std::string> hidden;
    for (const auto& in : el.instances())
        if (in.hidden()) hidden.insert(in.id());
    auto dimRefOn = [&](const std::string& name, const ViewInfo& vi, bool angle) -> std::optional<std::pair<doc::DimensionRef, RefGeom>> {
        const auto one = regen::resolveOneEntity(k, st, name);
        if (!one) return std::nullopt;
        const auto it = std::make_optional(std::pair<std::string, naming::EntityRef>{name, *one});
        const Ctx c = P.ctx(vi);
        const Vec3 n = vi.su.vp.n;
        switch (it->second.kind) {
            case naming::EntityKind::Face: {
                const auto& fe = st.names.faces.at(size_t(it->second.index));
                const auto si = kernel::geometry(k).faceSurface(st.bodies.at(size_t(fe.body)).shape, fe.face);
                const bool plane = si.kind == kernel::SurfaceInfo::Kind::Plane, cyl = si.kind == kernel::SurfaceInfo::Kind::Cylinder;
                if (plane && std::abs(si.dir.normalized().dot(n)) > DIM_PARALLEL_TOL) return std::nullopt;
                if (!plane && !cyl) return std::nullopt;
                for (int i : edgesOfFace(st, it->second.index)) {
                    auto g = edgeGeom(c, i);
                    if (!g) continue;
                    if (plane && g->kind == RefGeom::Kind::Segment && (!angle || std::abs(g->dir3.dot(n)) <= DIM_PARALLEL_TOL))
                        return std::pair{edgeRef(st, i), *g};
                    if (cyl && !angle && g->kind == RefGeom::Kind::Circle) return std::pair{edgeRef(st, i), *g};
                }
                return std::nullopt;
            }
            case naming::EntityKind::Edge: {
                auto g = edgeGeom(c, it->second.index);
                if (!g || (angle && (g->kind != RefGeom::Kind::Segment || std::abs(g->dir3.dot(n)) > DIM_PARALLEL_TOL))) return std::nullopt;
                return std::pair{edgeRef(st, it->second.index), *g};
            }
            case naming::EntityKind::Vertex: {
                if (angle) return std::nullopt;
                RefGeom g;
                return std::pair{doc::DimensionRef{"vertex", st.names.vertices.at(size_t(it->second.index)).full, 0, {}}, g};
            }
        }
        return std::nullopt;
    };
    for (const auto& m : el.mates()) {
        if (m.suppressed() || (m.type() != "distance" && m.type() != "angle") || !m.value()) continue;
        if (regen::refTopInstance(m.refs()[0]).empty() || regen::refTopInstance(m.refs()[1]).empty()) continue;
        const bool angle = m.type() == "angle";
        const auto v = fieldValue(P.md, *m.value(), expr::Expected(angle ? expr::ANGLE : expr::LENGTH));
        if (!v) continue;
        const double want = std::abs(angle ? *v * 180 / std::numbers::pi : *v);
        if (want <= MODEL_DIM_VALUE_TOL) continue;
        P.place(
            [&](const ViewInfo& vi) {
                std::vector<doc::SheetDimension> out;
                const auto r1 = dimRefOn(m.refs()[0], vi, angle), r2 = dimRefOn(m.refs()[1], vi, angle);
                if (!r1 || !r2) return out;
                doc::SheetDimension a;
                a.refs = {r1->first, r2->first};
                if (!angle) {
                    a.kind = "linear";
                    a.orientation = "aligned";
                    out.push_back(a);
                    return out;
                }
                a.kind = "angle";
                const Point2 t1 = (r1->second.b - r1->second.a).normalized(), t2 = (r2->second.b - r2->second.a).normalized();
                for (const auto& [s1, s2] : {std::pair{1.0, 1.0}, {1.0, -1.0}, {-1.0, 1.0}, {-1.0, -1.0}}) {
                    const Point2 u = s1 * t1 + s2 * t2;
                    if (u.norm() <= DIM_EPS) continue;
                    a.angle = geom2::angleOf(u);
                    out.push_back(a);
                }
                return out;
            },
            [&](double value) { return nearValue(value, want); });
    }
    overallDimensions(P, [&](int body) { return visibleBody(st, body, hidden); }, false);
}

void layoutRows(const doc::Document& d, const doc::Element* drawingEl, const doc::Sheet& sheet, const ModelProvider& models,
                std::vector<doc::SheetDimension>& dims) {
    struct Item {
        size_t index;
        DimensionPreview::Layout lay;
    };
    std::map<std::pair<std::string, long long>, std::vector<Item>> groups;
    for (size_t i = 0; i < dims.size(); ++i) {
        if (dims[i].kind != "linear") continue;
        bool viewError = false;
        auto r = build(d, drawingEl, sheet, dims[i], std::nullopt, models, viewError);
        if (!r || !r->layout.valid || dims[i].offset < 0) continue;
        groups[{dims[i].view, std::llround(geom2::angleOf(r->layout.m) * 1e6)}].push_back({i, r->layout});
    }
    std::map<std::string, std::vector<ViewEntity>> entities;
    for (auto& [key, items] : groups) {
        const Point2 m = items.front().lay.m, dref(m.y(), -m.x());
        auto ent = entities.find(key.first);
        if (ent == entities.end()) {
            auto r = drawing::viewEntities(d, *drawingEl, sheet, key.first, models);
            ent = entities.emplace(key.first, r ? std::move(*r) : std::vector<ViewEntity>()).first;
        }
        double contour = -1e300;
        for (const auto& e : ent->second) {
            if (e.kind == ViewEntity::Kind::Point) {
                contour = std::max(contour, e.a.dot(m));
            } else if (e.kind == ViewEntity::Kind::Line) {
                contour = std::max({contour, e.a.dot(m), e.b.dot(m)});
            } else if (e.kind == ViewEntity::Kind::Curve) {
                for (const auto& pl : e.polylines)
                    for (const auto& q : pl) contour = std::max(contour, q.dot(m));
            } else {
                contour = std::max(contour, e.center.dot(m) + e.radius);
            }
        }
        for (const auto& it : items) contour = std::max(contour, it.lay.hmax);
        for (auto& it : items)
            if (it.lay.d.dot(dref) < 0) it.lay.lo = -std::exchange(it.lay.hi, -it.lay.lo);
        std::vector<size_t> order(items.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return items[a].lay.hi - items[a].lay.lo < items[b].lay.hi - items[b].lay.lo - 1e-9;
        });
        std::vector<std::vector<std::pair<double, double>>> rows;
        for (const size_t oi : order) {
            const Item& it = items[oi];
            const double lo = it.lay.lo, hi = it.lay.hi;
            size_t row = 0;
            for (; row < rows.size(); ++row)
                if (std::none_of(rows[row].begin(), rows[row].end(),
                                 [&](const auto& x) { return lo < x.second - DIM_EPS && x.first < hi - DIM_EPS; }))
                    break;
            if (row == rows.size()) rows.emplace_back();
            rows[row].push_back({lo, hi});
            dims[it.index].offset = contour + MODEL_DIM_OFFSET_MM + MODEL_DIM_STEP_MM * double(row) - it.lay.hmax;
        }
    }
}

struct Footprint {
    std::vector<std::array<Point2, 4>> texts;
    std::vector<std::pair<Point2, Point2>> lines;
};

Footprint footprint(const DimensionPreview& r) {
    Footprint f;
    std::vector<Point2> dirs;
    for (const auto& p : r.primitives) {
        if (p.kind != PrimitiveKind::Text || p.text.empty()) continue;
        const double h = p.height;
        auto w = textWidth(p.text, h, p.font, p.styles);
        const double width = w ? *w : 0.6 * h * double(p.text.size());
        const double x0 = p.align.find("center") != std::string::npos ? -width / 2 : p.align.find("right") != std::string::npos ? -width : 0;
        const double y0 = p.align.find("middle") != std::string::npos ? -h / 2 : p.align.find("top") != std::string::npos ? -h : 0;
        const Point2 ex(std::cos(p.angle), std::sin(p.angle)), ey(-ex.y(), ex.x());
        auto at = [&](double x, double y) { return Point2(p.position + x * ex + y * ey); };
        f.texts.push_back({at(x0, y0), at(x0 + width, y0), at(x0 + width, y0 + h), at(x0, y0 + h)});
        dirs.push_back(ex);
    }
    for (const auto& p : r.primitives) {
        if (p.kind != PrimitiveKind::Line || p.points.size() != 2) continue;
        const Point2 v = p.points[1] - p.points[0];
        if (v.norm() <= MODEL_DIM_OVERLAP_TOL) continue;
        const Point2 t = v.normalized();
        if (std::any_of(dirs.begin(), dirs.end(), [&](const Point2& e) { return std::abs(cross2(t, e)) <= DIM_PARALLEL_TOL; }))
            f.lines.push_back({p.points[0], p.points[1]});
    }
    return f;
}

Rect primitivesBox(const std::vector<Primitive>& prims) {
    Rect b;
    DimensionPreview r;
    r.primitives = prims;
    for (const auto& t : footprint(r).texts)
        for (const auto& q : t) addTo(b, q);
    for (const auto& p : prims) {
        if (p.kind == PrimitiveKind::Text) continue;
        if (p.kind == PrimitiveKind::Arc || p.kind == PrimitiveKind::Circle) {
            addTo(b, p.center - Point2(p.radius, p.radius));
            addTo(b, p.center + Point2(p.radius, p.radius));
            continue;
        }
        for (const auto& q : p.points) addTo(b, q);
    }
    return b;
}

bool boxesOverlap(const std::array<Point2, 4>& a, const std::array<Point2, 4>& b) {
    for (const auto* q : {&a, &b})
        for (size_t i = 0; i < 2; ++i) {
            const Point2 e = (*q)[i + 1] - (*q)[i];
            if (e.norm() <= DIM_EPS) continue;
            const Point2 n(-e.y() / e.norm(), e.x() / e.norm());
            double alo = 1e300, ahi = -1e300, blo = 1e300, bhi = -1e300;
            for (const auto& p : a) alo = std::min(alo, p.dot(n)), ahi = std::max(ahi, p.dot(n));
            for (const auto& p : b) blo = std::min(blo, p.dot(n)), bhi = std::max(bhi, p.dot(n));
            if (ahi - blo <= MODEL_DIM_OVERLAP_TOL || bhi - alo <= MODEL_DIM_OVERLAP_TOL) return false;
        }
    return true;
}

bool linesOverlap(const std::pair<Point2, Point2>& a, const std::pair<Point2, Point2>& b) {
    const Point2 t = (a.second - a.first).normalized();
    const Point2 u = b.second - b.first;
    if (std::abs(cross2(t, u.normalized())) > DIM_PARALLEL_TOL) return false;
    if (std::abs(cross2(t, b.first - a.first)) > MODEL_DIM_OVERLAP_TOL) return false;
    const double a1 = 0, a2 = (a.second - a.first).dot(t);
    const double b1 = (b.first - a.first).dot(t), b2 = (b.second - a.first).dot(t);
    return std::min(a2, std::max(b1, b2)) - std::max(a1, std::min(b1, b2)) > MODEL_DIM_OVERLAP_TOL;
}

int overlaps(const Footprint& f, const std::vector<Footprint>& others) {
    int n = 0;
    for (const auto& o : others) {
        bool hit = false;
        for (const auto& a : f.texts)
            for (const auto& b : o.texts) hit = hit || boxesOverlap(a, b);
        for (const auto& a : f.lines)
            for (const auto& b : o.lines) hit = hit || linesOverlap(a, b);
        n += hit ? 1 : 0;
    }
    return n;
}

void spreadOverlaps(const doc::Document& d, const doc::Element* drawingEl, const doc::Sheet& sheet, const ModelProvider& models,
                    std::vector<doc::SheetDimension>& dims) {
    std::map<std::string, std::vector<Footprint>> taken;
    auto shape = [&](const doc::SheetDimension& a) -> std::optional<Footprint> {
        bool viewError = false;
        auto r = build(d, drawingEl, sheet, a, std::nullopt, models, viewError);
        if (!r) return std::nullopt;
        return footprint(*r);
    };
    for (const auto& a : sheet.dimensions())
        if (auto f = shape(a)) taken[a.view].push_back(std::move(*f));
    for (auto& a : dims) {
        auto& occupied = taken[a.view];
        auto f = shape(a);
        if (!f) continue;
        int best = overlaps(*f, occupied);
        if (best > 0) {
            doc::SheetDimension chosen = a;
            Footprint chosenShape = *f;
            const double angle0 = a.angle;
            const int turns = a.kind == "diameter" ? int(std::lround(2 * std::numbers::pi / MODEL_DIM_SPREAD_ANGLE)) - 1 : 0;
            for (int k = 1; k <= MODEL_DIM_SPREAD_TRIES && best > 0; ++k) {
                doc::SheetDimension v = a;
                if (k <= turns) {
                    v.angle = angle0 + k * MODEL_DIM_SPREAD_ANGLE;
                } else {
                    const int out = k - turns;
                    v.offset = a.offset + (a.offset < 0 ? -1 : 1) * MODEL_DIM_STEP_MM * out;
                }
                auto g = shape(v);
                if (!g) continue;
                const int n = overlaps(*g, occupied);
                if (n < best) {
                    best = n;
                    chosen = v;
                    chosenShape = std::move(*g);
                }
            }
            a = std::move(chosen);
            *f = std::move(chosenShape);
        }
        occupied.push_back(std::move(*f));
    }
}

}

namespace dimdetail {

SketchFits sketchFits(const doc::Document& md, const doc::Element& el, const regen::PartState& st, const kernel::Kernel& k) {
    SketchFits out;
    std::map<std::pair<std::string, std::string>, const Json*> fits;
    for (const auto& a : el.annotations())
        if (a.value("type", std::string()) == "fit" && a.contains("dimension"))
            fits[{a["dimension"].value("sketch", std::string()), a["dimension"].value("constraint", std::string())}] = &a;
    if (fits.empty()) return out;
    const WorldTopo topo = worldTopo(st, k);
    for (const auto& fp : el.features()) {
        const sketch::SketchData* sk = fp->sketchData();
        const auto se = st.sketches.find(fp->id());
        if (!sk || fp->suppressed() || se == st.sketches.end()) continue;
        bool any = false;
        for (const auto& [key, fit] : fits) any = any || key.first == fp->id();
        if (!any) continue;
        for (auto& cd : sketchCandidates(md, *sk, se->second, topo)) {
            const auto it = fits.find({fp->id(), cd.constraint});
            if (it == fits.end()) continue;
            SketchFit f;
            f.fit = it->second;
            if (pmi::angleClassFit(*f.fit)) {
                const auto dv = sketchAngleDeviations(*f.fit, *sk, cd.constraint);
                if (!dv) continue;
                f.resolved = Json{{"upper", dv->upper}, {"lower", dv->lower}};
            }
            f.forms.push_back(cd.dim);
            for (auto& alt : cd.alts) f.forms.push_back(alt);
            out.push_back(std::move(f));
        }
    }
    return out;
}

}

static void flatModelDimensions(const doc::Document& d, const doc::Element& drawingEl, const doc::Sheet& sheet, const ModelProvider& models,
                         const std::set<std::string>* onlyViews, std::vector<UnplacedDimension>* unplaced,
                         std::vector<doc::SheetDimension>& out, std::map<std::string, int>& placedOnView, std::optional<SheetRoom>& room,
                         const SheetGraphics* composed) {
    std::set<std::string> done;
    for (const auto& bv : sheet.views()) {
        if (bv.kind() != "base" || !bv.flat()) continue;
        const std::string key = bv.refFile() + "#" + regen::viewModelKeyElement(bv);
        if (!done.insert(key).second) continue;
        const doc::Document* mdp = bv.refFile().empty() ? &d : models.linkedDocument(bv.refFile());
        if (!mdp) continue;
        auto sameModel = [&](const doc::DrawingView* b) {
            return b && b->flat() && b->refFile() == bv.refFile() && b->refElement() == bv.refElement() && b->exploded() == bv.exploded();
        };
        std::vector<ViewInfo> views, allViews;
        for (const auto& v : sheet.views()) {
            if (v.kind() != "base" && v.kind() != "projected") continue;
            auto t = viewTriad(sheet, v.id());
            if (!t || !sameModel(t->base)) continue;
            bool viewError = false;
            auto su = setup(sheet, v.id(), models, viewError);
            if (!su || !su->state) continue;
            allViews.push_back({&v, *su});
        }
        if (allViews.empty()) continue;
        size_t preferred = 0;
        if (onlyViews) {
            for (const auto& vi : allViews)
                if (onlyViews->count(vi.v->id())) views.push_back(vi);
            preferred = views.size();
            if (preferred == 0) continue;
            for (const auto& vi : allViews)
                if (!onlyViews->count(vi.v->id())) views.push_back(vi);
        } else {
            for (const auto& vi : allViews)
                if (vi.v->kind() == "base") views.push_back(vi);
            for (const auto& vi : allViews)
                if (vi.v->kind() != "base") views.push_back(vi);
        }
        std::vector<doc::SheetDimension> existing;
        std::array<bool, 3> overallDone{false, false, false};
        auto collect = [&](const doc::Sheet& s) {
            for (const auto& a : s.dimensions()) {
                auto t = viewTriad(s, a.view);
                if (!t || !sameModel(t->base)) continue;
                existing.push_back(a);
                for (auto& m : groupMembers(a)) existing.push_back(std::move(m));
                if (!overallReference(a)) continue;
                const Vec3* dir = a.orientation == "horizontal" ? &t->r : a.orientation == "vertical" ? &t->u : nullptr;
                for (int i = 0; dir && i < 3; ++i)
                    if (1 - std::abs(dir->dot(Vec3::Unit(i))) <= DIM_PARALLEL_TOL) overallDone[size_t(i)] = true;
            }
        };
        bool sheetInDrawing = false;
        for (const auto& s : drawingEl.sheets()) {
            sheetInDrawing = sheetInDrawing || s.id() == sheet.id();
            collect(s.id() == sheet.id() ? sheet : s);
        }
        if (!sheetInDrawing) collect(sheet);
        const regen::PartState& st = *views.front().su.state;
        if (auto bent = models.model(bv.refFile(), regen::viewModelKeyElement(bv)); bent && *bent) {
            auto extent = [&](const regen::PartState& ps) {
                BBox3 b;
                for (const auto& body : ps.bodies) b.extend(kernel::measure(models.kernel()).bbox(body.shape));
                return b;
            };
            const BBox3 fb = extent(st), bb = extent(**bent);
            auto bentModel = [&](const doc::DrawingView* b) {
                return b && !b->flat() && b->refFile() == bv.refFile() && b->refElement() == bv.refElement() && b->exploded() == bv.exploded();
            };
            for (const auto& s : drawingEl.sheets())
                for (const auto& a : (s.id() == sheet.id() ? sheet : s).dimensions()) {
                    if (!overallReference(a)) continue;
                    auto t = viewTriad(s.id() == sheet.id() ? sheet : s, a.view);
                    if (!t || !bentModel(t->base)) continue;
                    const Vec3* dir = a.orientation == "horizontal" ? &t->r : a.orientation == "vertical" ? &t->u : nullptr;
                    for (int i = 0; dir && i < 3; ++i)
                        if (1 - std::abs(dir->dot(Vec3::Unit(i))) <= DIM_PARALLEL_TOL && !fb.isEmpty() && !bb.isEmpty() &&
                            std::abs(fb.sizes()[i] - bb.sizes()[i]) <= DIM_EPS)
                            overallDone[size_t(i)] = true;
                }
        }
        Placer P{d, *mdp, &drawingEl, sheet, models, st, views, allViews, existing, out, placedOnView, overallDone};
        P.unplaced = unplaced;
        P.preferred = preferred;
        if (!room) room = sheetRoomOf(drawingEl, sheet, composed ? *composed : composeSheet(d, drawingEl, sheet, models));
        P.room = &*room;
        flatDimensions(P);
    }
}

std::vector<doc::SheetDimension> contract::modelDimensions(const doc::Document& d, const doc::Element& drawingEl, const doc::Sheet& sheet,
                                                 const ModelProvider& models, const std::set<std::string>* onlyViews,
                                                 std::vector<UnplacedDimension>* unplaced, const SheetGraphics* composed,
                                                 std::vector<doc::SheetConstruction>* constructions) {
    std::vector<doc::SheetDimension> out;
    if (isCutPlan(drawingEl)) return out;
    std::map<std::string, int> placedOnView;
    std::set<std::string> doneModels;
    std::optional<SheetRoom> room;
    for (const auto& bv : sheet.views()) {
        const std::string key = bv.refFile() + "#" + bv.refElement();
        if (bv.kind() != "base" || !viewShows(bv, ViewObject::ModelDimension) || doneModels.count(key)) continue;
        doneModels.insert(key);
        const doc::Document* mdp = bv.refFile().empty() ? &d : models.linkedDocument(bv.refFile());
        if (!mdp) continue;
        const doc::Document& md = *mdp;
        const int ei = md.elementIndex(bv.refElement());
        if (ei < 0) continue;
        const doc::Element& el = md.elements()[size_t(ei)];
        if (el.isDrawing() || el.isSpecification()) continue;
        auto stp = models.model(bv.refFile(), bv.refElement());
        if (!stp || !*stp) continue;
        const regen::PartState& st = **stp;
        std::vector<ViewInfo> views, allViews;
        for (const auto& v : sheet.views()) {
            if (v.kind() != "base" && v.kind() != "projected" && !(onlyViews && onlyViews->count(v.id()))) continue;
            auto t = viewTriad(sheet, v.id());
            if (!t || !t->base || !viewShows(*t->base, ViewObject::ModelDimension) || t->base->refFile() != bv.refFile() || t->base->refElement() != bv.refElement()) continue;
            bool viewError = false;
            auto su = setup(sheet, v.id(), models, viewError);
            if (!su) continue;
            allViews.push_back({&v, *su});
            if (onlyViews ? onlyViews->count(v.id()) > 0 : t->base == &bv) views.push_back({&v, *su});
        }
        size_t preferred = 0;
        if (onlyViews) {
            preferred = views.size();
            if (preferred == 0) continue;
            for (const auto& vi : allViews)
                if (!onlyViews->count(vi.v->id())) views.push_back(vi);
        } else {
            std::vector<ViewInfo> first, rest;
            for (auto& vi : views) (vi.v->kind() == "base" ? first : rest).push_back(std::move(vi));
            first.insert(first.end(), std::make_move_iterator(rest.begin()), std::make_move_iterator(rest.end()));
            views = std::move(first);
            for (const auto& vi : allViews)
                if (std::none_of(views.begin(), views.end(), [&](const ViewInfo& x) { return x.v == vi.v; })) views.push_back(vi);
        }
        std::vector<doc::SheetDimension> existing;
        std::vector<const doc::Sheet*> existingSheets;
        std::array<bool, 3> overallDone{false, false, false};
        auto collect = [&](const doc::Sheet& s) {
            for (const auto& a : s.dimensions()) {
                auto t = viewTriad(s, a.view);
                if (!t || !t->base || !viewShows(*t->base, ViewObject::ModelDimension) || t->base->refFile() != bv.refFile() || t->base->refElement() != bv.refElement()) continue;
                existing.push_back(a);
                existingSheets.push_back(&s);
                for (auto& m : groupMembers(a)) {
                    existing.push_back(std::move(m));
                    existingSheets.push_back(&s);
                }
                if (!overallReference(a)) continue;
                const Vec3* dir = a.orientation == "horizontal" ? &t->r : a.orientation == "vertical" ? &t->u : nullptr;
                for (int i = 0; dir && i < 3; ++i)
                    if (1 - std::abs(dir->dot(Vec3::Unit(i))) <= DIM_PARALLEL_TOL) overallDone[size_t(i)] = true;
            }
        };
        bool sheetInDrawing = false;
        for (const auto& s : drawingEl.sheets()) {
            if (s.id() == sheet.id()) {
                sheetInDrawing = true;
                collect(sheet);
            } else {
                collect(s);
            }
        }
        if (!sheetInDrawing) collect(sheet);
        if (views.empty()) continue;
        Placer P{d, md, &drawingEl, sheet, models, st, views, allViews, existing, out, placedOnView, overallDone};
        P.existingSheets = existingSheets;
        P.constructions = constructions;
        P.unplaced = unplaced;
        P.preferred = preferred;
        if (!room) room = sheetRoomOf(drawingEl, sheet, composed ? *composed : composeSheet(d, drawingEl, sheet, models));
        P.room = &*room;
        if (el.isAssembly()) {
            assemblyDimensions(P, el);
        } else {
            P.noting = true;
            for (size_t i = 0; i < existing.size(); ++i) {
                bool viewError = false;
                if (auto r = build(d, &drawingEl, *existingSheets[i], existing[i], std::nullopt, models, viewError)) P.note(*existingSheets[i], existing[i], *r);
            }
            circularPatternHoles(P, el);
            partDimensions(P, el);
            gearDimensions(P);
            overallDimensions(P, [](int) { return true; }, true);
        }
    }
    flatModelDimensions(d, drawingEl, sheet, models, onlyViews, unplaced, out, placedOnView, room, composed);
    layoutRows(d, &drawingEl, sheet, models, out);
    spreadOverlaps(d, &drawingEl, sheet, models, out);
    return out;
}

SheetBox primitivesExtent(const std::vector<Primitive>& prims) { return primitivesBox(prims); }

MarkRoom markRoom(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models) {
    MarkRoom out;
    out.graphics = composeSheet(d, drawing, sheet, models);
    out.room = sheetRoomOf(drawing, sheet, out.graphics);
    return out;
}

int markInterference(const MarkRoom& room, const SheetBox& box, const std::string& view, const std::vector<SheetBox>& extra) {
    return roomInterference(room.room, box, view, true, extra);
}

}
