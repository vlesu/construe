// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/sketch.h"
#include "sketch/ref_kinds.h"

#include "base_geom/geom2.h"
#include "base_ids/ids.h"
#include "solver/sketch_problem.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <functional>
#include <numbers>
#include <optional>
#include <set>

namespace construe::sketch {

const char* sketchStatusName(SketchStatus s) {
    switch (s) {
        case SketchStatus::UnderConstrained: return "underConstrained";
        case SketchStatus::FullyConstrained: return "fullyConstrained";
        case SketchStatus::OverConstrainedRedundant: return "overConstrainedRedundant";
        case SketchStatus::Conflict: return "conflict";
        case SketchStatus::NotConverged: return "notConverged";
        case SketchStatus::Error: return "error";
    }
    return "?";
}

SolvedState stateOf(const SketchData& s) {
    SolvedState st;
    for (const auto& e : s.entities) {
        if (e.type == EntityType::Point) st.points[e.id] = Point2(e.x, e.y);
        if (e.type == EntityType::Circle) st.radii[e.id] = e.r;
        if (isEllipseType(e.type)) st.ellipses[e.id] = {e.rx, e.ry, e.angle};
        if (isSplineType(e.type)) st.weights[e.id] = e.weights;
    }
    return st;
}

SketchData applySolution(SketchData s, const SolvedState& state) {
    for (auto& e : s.entities) {
        if (e.type == EntityType::Point) {
            auto it = state.points.find(e.id);
            if (it != state.points.end()) {
                e.x = it->second.x();
                e.y = it->second.y();
            }
        } else if (e.type == EntityType::Circle) {
            auto it = state.radii.find(e.id);
            if (it != state.radii.end()) e.r = it->second;
        } else if (isEllipseType(e.type)) {
            auto it = state.ellipses.find(e.id);
            if (it != state.ellipses.end()) e.rx = it->second.rx, e.ry = it->second.ry, e.angle = it->second.angle;
        } else if (isSplineType(e.type)) {
            auto it = state.weights.find(e.id);
            if (it != state.weights.end()) e.weights = it->second;
        }
    }
    return s;
}

spline::Curve splineCurve(const Entity& e, const SolvedState& state, const SketchData* s) {
    spline::Curve c;
    for (const auto& q : e.poles) {
        auto it = state.points.find(q);
        const Entity* pe = it == state.points.end() && s ? s->findEntity(q) : nullptr;
        c.poles.push_back(it != state.points.end() ? it->second : pe ? Point2(pe->x, pe->y) : Point2::Zero());
    }
    auto w = state.weights.find(e.id);
    c.weights = w != state.weights.end() ? w->second : e.weights;
    if (e.type == EntityType::Bezier) {
        const int n = static_cast<int>(e.poles.size());
        c.degree = std::max(1, n - 1);
        c.knots = {0.0, 1.0};
        c.mults = {n, n};
    } else {
        c.degree = e.degree;
        c.knots = e.knots;
        c.mults = e.mults;
        c.periodic = e.periodic;
    }
    return c;
}

namespace {

enum class RefKind { Point, Line, Curve, Ellipse, Spline, Other };

RefKind refKind(const SketchData& s, const std::string& id) {
    if (id == "origin") return RefKind::Point;
    const Entity* e = s.findEntity(id);
    if (!e) return RefKind::Other;
    switch (e->type) {
        case EntityType::Point: return RefKind::Point;
        case EntityType::Line: return RefKind::Line;
        case EntityType::Circle:
        case EntityType::Arc: return RefKind::Curve;
        case EntityType::Ellipse:
        case EntityType::EllipseArc: return RefKind::Ellipse;
        case EntityType::Bezier:
        case EntityType::BSpline: return RefKind::Spline;
        case EntityType::Projected: {
            auto it = s.projections.find(id);
            if (it == s.projections.end()) return RefKind::Other;
            switch (it->second.kind) {
                case Projection::Kind::Point: return RefKind::Point;
                case Projection::Kind::Line: return RefKind::Line;
                case Projection::Kind::Arc:
                case Projection::Kind::Circle: return RefKind::Curve;
                case Projection::Kind::Ellipse:
                case Projection::Kind::EllipseArc: return RefKind::Ellipse;
                case Projection::Kind::Spline: return RefKind::Spline;
            }
            return RefKind::Other;
        }
        default: return RefKind::Other;
    }
}

using Sig = std::vector<RefKind>;

std::vector<Sig> signatures(const std::string& t) {
    using K = RefKind;
    if (t == "coincident") return {{K::Point, K::Point}, {K::Point, K::Curve}};
    if (t == "distanceX" || t == "distanceY") return {{K::Point, K::Point}};
    if (t == "horizontal" || t == "vertical") return {{K::Line}, {K::Point, K::Point}, {K::Point, K::Line}};
    if (t == "parallel" || t == "perpendicular" || t == "angle" || t == "collinear") return {{K::Line, K::Line}};
    if (t == "tangent")
        return {{K::Line, K::Curve}, {K::Curve, K::Curve}, {K::Line, K::Ellipse}, {K::Curve, K::Ellipse}, {K::Ellipse, K::Ellipse},
                {K::Line, K::Spline}, {K::Curve, K::Spline}, {K::Spline, K::Spline},
                {K::Line, K::Spline, K::Point}, {K::Curve, K::Spline, K::Point}, {K::Ellipse, K::Spline, K::Point}, {K::Spline, K::Spline, K::Point}};
    if (t == "curvature")
        return {{K::Line, K::Spline}, {K::Curve, K::Spline}, {K::Spline, K::Spline},
                {K::Line, K::Spline, K::Point}, {K::Curve, K::Spline, K::Point}, {K::Ellipse, K::Spline, K::Point}, {K::Spline, K::Spline, K::Point}};
    if (t == "offsetCurve") return {{K::Spline, K::Spline}};
    if (t == "weight") return {{K::Point, K::Spline}};
    if (t == "equal") return {{K::Line, K::Line}, {K::Curve, K::Curve}, {K::Ellipse, K::Ellipse}};
    if (t == "concentric") return {{K::Curve, K::Curve}, {K::Curve, K::Ellipse}, {K::Ellipse, K::Curve}, {K::Ellipse, K::Ellipse}};
    if (t == "pointOnObject") return {{K::Point, K::Line}, {K::Point, K::Curve}, {K::Point, K::Ellipse}, {K::Point, K::Spline}};
    if (t == "semiMajor" || t == "semiMinor" || t == "ellipseAngle") return {{K::Ellipse}};
    if (t == "midpoint") return {{K::Point, K::Line}, {K::Point, K::Curve}};
    if (t == "carrierJoint") return {{K::Point, K::Point, K::Curve}, {K::Point, K::Point, K::Ellipse}};
    if (t == "symmetric") return {{K::Point, K::Point, K::Line}, {K::Ellipse, K::Ellipse, K::Line}};
    if (t == "fix") return {{K::Point}, {K::Line}, {K::Curve}, {K::Ellipse}};
    if (t == "distance")
        return {{K::Point, K::Point}, {K::Point, K::Line}, {K::Point, K::Curve}, {K::Line, K::Line}, {K::Line, K::Curve}, {K::Curve, K::Curve},
                {K::Point, K::Ellipse}, {K::Line, K::Ellipse}, {K::Curve, K::Ellipse}, {K::Ellipse, K::Ellipse}, {K::Point, K::Spline},
                {K::Line, K::Spline}};
    if (t == "length") return {{K::Line}, {K::Spline}};
    if (t == "translate")
        return {{K::Point, K::Point}, {K::Line, K::Line}, {K::Curve, K::Curve}, {K::Ellipse, K::Ellipse}, {K::Spline, K::Spline},
                {K::Point, K::Point, K::Line}, {K::Line, K::Line, K::Line}, {K::Curve, K::Curve, K::Line}, {K::Ellipse, K::Ellipse, K::Line},
                {K::Spline, K::Spline, K::Line}};
    if (t == "rotate")
        return {{K::Point, K::Point, K::Point}, {K::Line, K::Line, K::Point}, {K::Curve, K::Curve, K::Point}, {K::Ellipse, K::Ellipse, K::Point},
                {K::Spline, K::Spline, K::Point}};
    if (t == "radius" || t == "diameter") return {{K::Curve}};
    if (t == "arcLength" || t == "arcAngle") return {{K::Curve}, {K::Ellipse}};
    return {};
}

bool isArcRef(const SketchData& s, const std::string& id) {
    const auto* e = s.findEntity(id);
    const auto pr = s.projections.find(id);
    return e && (e->type == EntityType::Arc ||
                 (e->type == EntityType::Projected && pr != s.projections.end() && pr->second.kind == Projection::Kind::Arc));
}

bool isEllipseArcRef(const SketchData& s, const std::string& id) {
    const auto* e = s.findEntity(id);
    const auto pr = s.projections.find(id);
    return e && (e->type == EntityType::EllipseArc ||
                 (e->type == EntityType::Projected && pr != s.projections.end() && pr->second.kind == Projection::Kind::EllipseArc));
}

bool isOpenSplineRef(const SketchData& s, const std::string& id) {
    const auto* e = s.findEntity(id);
    if (!e) return false;
    if (isSplineType(e->type)) return !e->periodic;
    const auto pr = s.projections.find(id);
    return e->type == EntityType::Projected && pr != s.projections.end() && pr->second.kind == Projection::Kind::Spline;
}

bool isProjectionCenterRef(const SketchData& s, const std::string& id) {
    const auto* e = s.findEntity(id);
    return e && e->type == EntityType::Projected && refKind(s, id) == RefKind::Curve;
}

bool matchesSignature(const SketchData& s, const std::vector<std::string>& refs, const std::string& type) {
    if (type == "pathLength") {
        if (refs.size() < 2) return false;
        for (const auto& r : refs)
            if (refKind(s, r) != RefKind::Line && !isArcRef(s, r) && !isEllipseArcRef(s, r) && !isOpenSplineRef(s, r)) return false;
        return true;
    }
    for (const Sig& sig : signatures(type)) {
        if (sig.size() != refs.size()) continue;
        bool ok = true;
        for (size_t i = 0; i < sig.size(); ++i) ok = ok && refKind(s, refs[i]) == sig[i];
        if (ok && (type == "arcLength" || type == "arcAngle")) ok = sig[0] == RefKind::Curve ? isArcRef(s, refs[0]) : isEllipseArcRef(s, refs[0]);
        if (ok && type == "midpoint" && sig[1] == RefKind::Curve) ok = isArcRef(s, refs[1]);
        if (ok && type == "coincident" && sig[1] == RefKind::Curve) ok = isProjectionCenterRef(s, refs[1]);
        if (ok && (type == "tangent" || type == "curvature") && sig.size() == 2 && sig[1] == RefKind::Spline && sig[0] == RefKind::Curve) {
            const Entity* a = s.findEntity(refs[0]);
            ok = a && a->type == EntityType::Arc;
        }
        if (ok && type == "weight") {
            const Entity* sp = s.findEntity(refs[1]);
            ok = sp && std::find(sp->poles.begin(), sp->poles.end(), refs[0]) != sp->poles.end();
        }
        if (ok) return true;
    }
    return false;
}

constexpr uint64_t WEAK_ID_BASE = 0x4000000000000000ull;

uint64_t numberOf(const std::string& id) {
    if (id == "origin") return solver::ORIGIN_ID;
    size_t i = 0;
    while (i < id.size() && id[i] >= 'a' && id[i] <= 'z') ++i;
    const uint64_t n = std::stoull(id.substr(i));
    return id.size() > 1 && id[0] == 'w' && i == 1 ? WEAK_ID_BASE + n : n;
}

std::string entityIdOf(uint64_t n) { return n == solver::ORIGIN_ID ? "origin" : "e" + std::to_string(n); }
std::string constraintIdOf(uint64_t n) { return n >= WEAK_ID_BASE ? "w" + std::to_string(n - WEAK_ID_BASE) : "c" + std::to_string(n); }

}

namespace {
const char* refKindName(RefKind k) {
    switch (k) {
        case RefKind::Point: return "point";
        case RefKind::Line: return "line";
        case RefKind::Curve: return "curve";
        case RefKind::Ellipse: return "ellipse";
        case RefKind::Spline: return "spline";
        case RefKind::Other: return "other";
    }
    return "other";
}
}

std::vector<std::string> refKindNames(const SketchData& s, const std::vector<std::string>& refs) {
    std::vector<std::string> out;
    for (const auto& r : refs) out.push_back(refKindName(refKind(s, r)));
    return out;
}

std::vector<std::vector<std::string>> refSignatureNames(const std::string& type) {
    std::vector<std::vector<std::string>> out;
    for (const auto& sig : signatures(type)) {
        std::vector<std::string> names;
        for (RefKind k : sig) names.push_back(refKindName(k));
        out.push_back(std::move(names));
    }
    return out;
}

std::optional<std::vector<std::string>> normalizeRefs(const SketchData& s, const Constraint& c) {
    if (matchesSignature(s, c.refs, c.type)) return c.refs;
    std::vector<std::string> sorted = c.refs;
    std::stable_sort(sorted.begin(), sorted.end(), [&](const std::string& a, const std::string& b) {
        return static_cast<int>(refKind(s, a)) < static_cast<int>(refKind(s, b));
    });
    if (matchesSignature(s, sorted, c.type)) return sorted;
    if ((c.type == "tangent" || c.type == "curvature") && sorted.size() == 3 && refKind(s, sorted[0]) == RefKind::Point) {
        std::rotate(sorted.begin(), sorted.begin() + 1, sorted.end());
        if (matchesSignature(s, sorted, c.type)) return sorted;
    }
    if (c.type != "pathLength" && sorted.size() <= 4) {
        std::vector<size_t> idx(c.refs.size());
        for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
        std::vector<std::string> base = c.refs;
        std::stable_sort(base.begin(), base.end(), [&](const std::string& a, const std::string& b) {
            return static_cast<int>(refKind(s, a)) < static_cast<int>(refKind(s, b));
        });
        while (std::next_permutation(idx.begin(), idx.end())) {
            std::vector<std::string> cand;
            for (size_t i : idx) cand.push_back(base[i]);
            if (matchesSignature(s, cand, c.type)) return cand;
        }
    }
    return std::nullopt;
}

namespace {

std::optional<solver::Branch> toSolverBranch(const std::optional<Branch>& b) {
    if (!b) return std::nullopt;
    solver::Branch r;
    switch (b->kind) {
        case Branch::Kind::Side:
            r.kind = solver::Branch::Kind::Side;
            r.side = b->side;
            break;
        case Branch::Kind::Contact:
            r.kind = solver::Branch::Kind::Contact;
            r.contact = b->contact == "Internal1"   ? solver::Contact::Internal1
                        : b->contact == "Internal2" ? solver::Contact::Internal2
                                                    : solver::Contact::External;
            break;
        case Branch::Kind::Angle:
            r.kind = solver::Branch::Kind::Angle;
            r.sign = b->sign;
            r.supplementary = b->supplementary;
            break;
    }
    return r;
}

Branch fromSolverBranch(const solver::Branch& b) {
    Branch r;
    switch (b.kind) {
        case solver::Branch::Kind::Side:
            r.kind = Branch::Kind::Side;
            r.side = b.side;
            break;
        case solver::Branch::Kind::Contact:
            r.kind = Branch::Kind::Contact;
            r.contact = b.contact == solver::Contact::Internal1   ? "Internal1"
                        : b.contact == solver::Contact::Internal2 ? "Internal2"
                                                                  : "External";
            break;
        case solver::Branch::Kind::Angle:
            r.kind = Branch::Kind::Angle;
            r.sign = b.sign;
            r.supplementary = b.supplementary;
            break;
    }
    return r;
}

Error mapSolverError(const Error& e, const std::string& id) {
    if (e.code == "SOLVER_INVALID_VALUE") {
        Error r("SKETCH_VALUE_RANGE");
        r.withObject(id);
        if (auto a = e.numberParam("actual")) r.with("actual", *a);
        return r;
    }
    Error r("SKETCH_BAD_REFS");
    r.withObject(id).with("detail", e.code);
    return r;
}

struct Built {
    solver::SketchProblem problem;
    bool entityError = false;
    std::vector<Error> errors;
    std::set<std::string> included;
    std::map<std::string, std::vector<double>> weights;
    std::map<std::string, double> weightReference;
    std::vector<std::string> weightRedundant;
    std::vector<ConflictGroup> weightConflicts;
};

std::vector<const Entity*> sortedEntities(const SketchData& s) {
    std::vector<const Entity*> v;
    for (const auto& e : s.entities) v.push_back(&e);
    std::sort(v.begin(), v.end(), [](const Entity* a, const Entity* b) { return compareIds(a->id, b->id) < 0; });
    return v;
}

std::vector<const Constraint*> sortedConstraints(const SketchData& s) {
    std::vector<const Constraint*> v;
    for (const auto& c : s.constraints) v.push_back(&c);
    std::sort(v.begin(), v.end(), [](const Constraint* a, const Constraint* b) { return compareIds(a->id, b->id) < 0; });
    return v;
}

solver::ConstraintSpec toSpec(const SketchData& s, const Constraint& c, const std::vector<std::string>& refs,
                              std::optional<double> value) {
    solver::ConstraintSpec spec;
    spec.id = numberOf(c.id);
    spec.type = *solver::parseConstraintType(c.type);
    for (const auto& r : refs) spec.refs.push_back(numberOf(r));
    if (c.type == "coincident" && refs.size() == 2 && isProjectionCenterRef(s, refs[1]))
        spec.refs[1] = solver::PROJ_ID_BASE + 4 * spec.refs[1];
    spec.target = c.target;
    if (c.vector) spec.target = {(*c.vector)[0], (*c.vector)[1]};
    if (c.rotation) spec.target = {*c.rotation};
    spec.driving = c.driving.value_or(true);
    spec.value = value && c.diametral ? std::optional<double>(*value / 2) : value;
    spec.branch = toSolverBranch(c.branch);
    spec.far = c.arc && (*c.arc == "far" || *c.arc == "insideFar");
    spec.inside = c.arc && (*c.arc == "inside" || *c.arc == "insideFar");
    spec.removeLast = c.automatic || std::any_of(s.groups.begin(), s.groups.end(),
                                                 [&](const Group& g) { return g.hasMember(c.id); });
    return spec;
}

bool addEntities(solver::SketchProblem& p, const SketchData& s, const SolvedState& state, std::vector<Error>& errors) {
    if (!p.addPoint(solver::ORIGIN_ID, 0, 0, true).ok()) return false;
    const auto ents = sortedEntities(s);
    const std::set<std::string> fixedPoles = formulaPoles(s);
    uint64_t nextPole = 0;
    for (const Entity* e : ents) {
        if (e->type != EntityType::Point) continue;
        auto it = state.points.find(e->id);
        const bool fixed = fixedPoles.count(e->id) > 0;
        const Point2 pt = it != state.points.end() && !fixed ? it->second : Point2(e->x, e->y);
        auto r = p.addPoint(numberOf(e->id), pt.x(), pt.y(), fixed);
        if (!r) {
            errors.push_back(mapSolverError(r.error(), e->id));
            return false;
        }
    }
    for (const Entity* e : ents) {
        Status r = okStatus();
        switch (e->type) {
            case EntityType::Line: r = p.addLine(numberOf(e->id), numberOf(e->p1), numberOf(e->p2)); break;
            case EntityType::Circle: {
                auto it = state.radii.find(e->id);
                r = p.addCircle(numberOf(e->id), numberOf(e->center), it != state.radii.end() ? it->second : e->r);
                break;
            }
            case EntityType::Arc:
                r = p.addArc(numberOf(e->id), numberOf(e->center), numberOf(e->start), numberOf(e->end));
                break;
            case EntityType::Ellipse: {
                auto it = state.ellipses.find(e->id);
                const SolvedState::EllipseShape sh = it != state.ellipses.end() ? it->second : SolvedState::EllipseShape{e->rx, e->ry, e->angle};
                r = p.addEllipse(numberOf(e->id), numberOf(e->center), sh.rx * std::cos(sh.angle), sh.rx * std::sin(sh.angle), sh.ry);
                break;
            }
            case EntityType::EllipseArc: {
                auto it = state.ellipses.find(e->id);
                const SolvedState::EllipseShape sh = it != state.ellipses.end() ? it->second : SolvedState::EllipseShape{e->rx, e->ry, e->angle};
                r = p.addEllipseArc(numberOf(e->id), numberOf(e->center), numberOf(e->start), numberOf(e->end), sh.rx * std::cos(sh.angle),
                                    sh.rx * std::sin(sh.angle), sh.ry);
                break;
            }
            case EntityType::Bezier:
            case EntityType::BSpline: {
                std::vector<solver::EntityId> poles;
                for (const auto& q : e->poles) poles.push_back(numberOf(q));
                auto it = state.weights.find(e->id);
                const std::vector<double>& w = it != state.weights.end() ? it->second : e->weights;
                const spline::Curve c = splineCurve(*e, {});
                r = p.addBSpline(numberOf(e->id), poles, c.degree, c.knots, c.mults, w, c.periodic);
                break;
            }
            case EntityType::Text: break;
            case EntityType::Projected: {
                auto it = s.projections.find(e->id);
                if (it == s.projections.end()) break;
                const Projection& g = it->second;
                const solver::EntityId n = numberOf(e->id);
                auto aux = [&](int k) { return solver::PROJ_ID_BASE + 4 * n + k; };
                switch (g.kind) {
                    case Projection::Kind::Point: r = p.addPoint(n, g.px, g.py, true); break;
                    case Projection::Kind::Line:
                        r = p.addPoint(aux(0), g.x1, g.y1, true);
                        if (r) r = p.addPoint(aux(1), g.x2, g.y2, true);
                        if (r) r = p.addLine(n, aux(0), aux(1));
                        break;
                    case Projection::Kind::Circle:
                        r = p.addPoint(aux(0), g.cx, g.cy, true);
                        if (r) r = p.addCircle(n, aux(0), g.r, true);
                        break;
                    case Projection::Kind::Arc: {
                        const double rs = std::hypot(g.sx - g.cx, g.sy - g.cy);
                        const double ae = std::atan2(g.ey - g.cy, g.ex - g.cx);
                        r = p.addPoint(aux(0), g.cx, g.cy, true);
                        if (r) r = p.addPoint(aux(1), g.sx, g.sy, true);
                        if (r) r = p.addPoint(aux(2), g.cx + rs * std::cos(ae), g.cy + rs * std::sin(ae), true);
                        if (r) r = p.addArc(n, aux(0), aux(1), aux(2));
                        break;
                    }
                    case Projection::Kind::Ellipse:
                        r = p.addPoint(aux(0), g.cx, g.cy, true);
                        if (r) r = p.addEllipse(n, aux(0), g.rx * std::cos(g.angle), g.rx * std::sin(g.angle), g.ry, true);
                        break;
                    case Projection::Kind::EllipseArc: {
                        const Point2 c(g.cx, g.cy), u(std::cos(g.angle), std::sin(g.angle)), v(-u.y(), u.x());
                        auto onEllipse = [&](double x, double y) {
                            const Point2 d = Point2(x, y) - c;
                            const double t = std::atan2(d.dot(v) / g.ry, d.dot(u) / g.rx);
                            return Point2(c + g.rx * std::cos(t) * u + g.ry * std::sin(t) * v);
                        };
                        const Point2 a = onEllipse(g.sx, g.sy), b = onEllipse(g.ex, g.ey);
                        r = p.addPoint(aux(0), g.cx, g.cy, true);
                        if (r) r = p.addPoint(aux(1), a.x(), a.y(), true);
                        if (r) r = p.addPoint(aux(2), b.x(), b.y(), true);
                        if (r) r = p.addEllipseArc(n, aux(0), aux(1), aux(2), g.rx * std::cos(g.angle), g.rx * std::sin(g.angle), g.ry, true);
                        break;
                    }
                    case Projection::Kind::Spline: {
                        std::vector<solver::EntityId> poles;
                        for (const Point2& q : g.spline.poles) {
                            poles.push_back(solver::PROJ_POLE_BASE + nextPole++);
                            if (r) r = p.addPoint(poles.back(), q.x(), q.y(), true);
                        }
                        if (r) r = p.addBSpline(n, poles, g.spline.degree, g.spline.knots, g.spline.mults, g.spline.weights, g.spline.periodic);
                        break;
                    }
                }
                break;
            }
            default: break;
        }
        if (!r) {
            errors.push_back(mapSolverError(r.error(), e->id));
            return false;
        }
    }
    return true;
}

void applyWeights(Built& b, const SketchData& s, const Values& values, SolvedState& state) {
    std::map<std::pair<std::string, size_t>, std::pair<std::string, double>> set;
    for (const Constraint* c : sortedConstraints(s)) {
        if (c->type != "weight") continue;
        auto badRefs = [&](const char* detail) { b.errors.push_back(Error("SKETCH_BAD_REFS").withObject(c->id).with("detail", std::string(detail))); };
        if (!matchesSignature(s, c->refs, c->type)) {
            badRefs("refs");
            continue;
        }
        const Entity* sp = s.findEntity(c->refs[1]);
        if (isFormulaCurve(*sp)) {
            badRefs("formula");
            continue;
        }
        const size_t idx = static_cast<size_t>(std::find(sp->poles.begin(), sp->poles.end(), c->refs[0]) - sp->poles.begin());
        auto& w = state.weights[sp->id];
        if (w.empty()) w = sp->weights;
        if (w.size() != sp->poles.size()) w.assign(sp->poles.size(), 1.0);
        if (!c->driving.value_or(true)) {
            b.weightReference[c->id] = w[idx];
            continue;
        }
        auto it = values.find(c->id);
        if (it == values.end()) {
            badRefs("value");
            continue;
        }
        if (!it->second.ok()) {
            Error e = it->second.error();
            e.with("id", c->id);
            b.errors.push_back(e);
            continue;
        }
        const double v = it->second.value();
        if (!(std::isfinite(v) && v > 0)) {
            b.errors.push_back(Error("SKETCH_VALUE_RANGE").withObject(c->id).with("actual", v));
            continue;
        }
        if (auto [it1, fresh] = set.emplace(std::make_pair(sp->id, idx), std::make_pair(c->id, v)); !fresh) {
            const auto& [first, fv] = it1->second;
            if (std::abs(v - fv) <= 1e-12 * std::max(1.0, std::abs(fv))) {
                b.weightRedundant.push_back(first);
                b.weightRedundant.push_back(c->id);
            } else {
                b.weightConflicts.push_back(ConflictGroup{{first, c->id}, c->id, false});
            }
            continue;
        }
        w[idx] = v;
        b.included.insert(c->id);
    }
    for (auto& [cid, v] : b.weightReference) {
        const Constraint* c = s.findConstraint(cid);
        const Entity* sp = s.findEntity(c->refs[1]);
        const size_t idx = static_cast<size_t>(std::find(sp->poles.begin(), sp->poles.end(), c->refs[0]) - sp->poles.begin());
        v = state.weights[sp->id][idx];
    }
    for (const auto& e : s.entities)
        if (isSplineType(e.type) && state.weights.count(e.id)) b.weights[e.id] = state.weights.at(e.id);
}

const Entity* projectionRef(const SketchData& s, const Constraint& c) {
    for (const auto& r : c.refs) {
        const Entity* e = r == "origin" ? nullptr : s.findEntity(r);
        if (e && e->type == EntityType::Projected && s.projections.count(r)) return e;
    }
    return nullptr;
}

std::optional<Constraint> projectionSubstitute(const SketchData& s, const Constraint& c) {
    if (c.type != "coincident" || c.refs.size() != 2) return std::nullopt;
    for (size_t k = 0; k < 2; ++k) {
        const std::string& proj = c.refs[k];
        const std::string& point = c.refs[1 - k];
        const Entity* e = proj == "origin" ? nullptr : s.findEntity(proj);
        const auto it = e && e->type == EntityType::Projected ? s.projections.find(proj) : s.projections.end();
        if (it == s.projections.end() || it->second.kind != Projection::Kind::Line || refKind(s, point) != RefKind::Point) continue;
        Constraint sub = c;
        sub.type = "pointOnObject";
        sub.refs = {point, proj};
        return sub;
    }
    return std::nullopt;
}

Built build(const SketchData& s, const Values& values, const SolvedState& stateIn) {
    Built b;
    SolvedState state = stateIn;
    applyWeights(b, s, values, state);
    if (!addEntities(b.problem, s, state, b.errors)) {
        b.entityError = true;
        return b;
    }
    for (const Constraint* c : sortedConstraints(s)) {
        auto badRefs = [&](const char* detail) {
            Error e("SKETCH_BAD_REFS");
            e.withObject(c->id).with("detail", std::string(detail));
            b.errors.push_back(e);
        };
        if (std::any_of(c->refs.begin(), c->refs.end(), [&](const std::string& r) {
                const Entity* fc = formulaCurveOfPole(s, r);
                return c->type != "weight" && fc && r != fc->poles.front() && r != fc->poles.back();
            })) {
            badRefs("formula");
            continue;
        }
        if (std::any_of(c->refs.begin(), c->refs.end(), [&](const std::string& r) {
                const Entity* e = r == "origin" ? nullptr : s.findEntity(r);
                return e && e->type == EntityType::Projected && !s.projections.count(r);
            })) {
            badRefs("projection");
            continue;
        }
        if (c->type == "weight") continue;
        std::optional<Constraint> substitute;
        if (solver::parseConstraintType(c->type) && !matchesSignature(s, c->refs, c->type))
            if (const Entity* pe = projectionRef(s, *c)) {
                substitute = projectionSubstitute(s, *c);
                if (!substitute) {
                    Error e("SKETCH_BAD_REFS");
                    e.withObject(c->id).with("detail", std::string("projectionKind")).with("source", pe->source);
                    b.errors.push_back(e);
                    continue;
                }
            }
        if (!substitute && (!solver::parseConstraintType(c->type) || !matchesSignature(s, c->refs, c->type))) {
            badRefs("refs");
            continue;
        }
        if (c->type == "fix") {
            if (c->refs[0] == "origin") {
                badRefs("refs");
                continue;
            }
            const Entity* e = s.findEntity(c->refs[0]);
            const size_t need = !e ? 2
                                : e->type == EntityType::Circle     ? 3
                                : e->type == EntityType::Ellipse    ? 5
                                : e->type == EntityType::Arc        ? 6
                                : e->type == EntityType::EllipseArc ? 9
                                : e->type == EntityType::Line       ? 4
                                                                    : 2;
            if (c->target.size() != need) {
                badRefs("target");
                continue;
            }
        }
        std::optional<double> value;
        const bool dimension = isDimensionType(c->type);
        if (dimension && c->driving.value_or(true)) {
            auto it = values.find(c->id);
            if (it == values.end()) {
                badRefs("value");
                continue;
            }
            if (!it->second.ok()) {
                Error e = it->second.error();
                e.with("id", c->id);
                b.errors.push_back(e);
                continue;
            }
            value = it->second.value();
        }
        const Constraint& used = substitute ? *substitute : *c;
        auto r = b.problem.addConstraint(toSpec(s, used, used.refs, value));
        if (!r) {
            b.errors.push_back(mapSolverError(r.error(), c->id));
            continue;
        }
        if (c->bound && dimension) {
            const auto bd = *c->bound == "min" ? solver::Bound::Min : *c->bound == "max" ? solver::Bound::Max : solver::Bound::None;
            if (auto st = b.problem.setBound(numberOf(c->id), bd); !st) b.errors.push_back(mapSolverError(st.error(), c->id));
        }
        b.included.insert(c->id);
    }
    return b;
}

SolvedState readState(const solver::SketchProblem& p, const SketchData& s) {
    SolvedState st;
    for (const auto& e : s.entities) {
        if (e.type == EntityType::Point) {
            auto [x, y] = p.point(numberOf(e.id));
            st.points[e.id] = Point2(x, y);
        } else if (e.type == EntityType::Circle) {
            st.radii[e.id] = p.radius(numberOf(e.id));
        } else if (isEllipseType(e.type)) {
            const auto u = p.ellipse(numberOf(e.id));
            st.ellipses[e.id] = {std::hypot(u[0], u[1]), u[2], std::atan2(u[1], u[0])};
        } else if (e.type == EntityType::Projected) {
            auto it = s.projections.find(e.id);
            if (it != s.projections.end() && it->second.kind == Projection::Kind::Point)
                st.points[e.id] = Point2(it->second.px, it->second.py);
        }
    }
    return st;
}

template <class C>
std::vector<std::string> sortedIds(const C& c) {
    std::vector<std::string> v(c.begin(), c.end());
    std::sort(v.begin(), v.end(), [](const std::string& a, const std::string& b) { return compareIds(a, b) < 0; });
    return v;
}

}

namespace {
std::atomic<uint64_t> g_solves{0};
}

uint64_t solveCount() { return g_solves.load(); }

SketchResult solve(const SketchData& s, const Values& values) {
    ++g_solves;
    SketchResult res;
    const SolvedState initial = stateOf(s);
    Built b = build(s, values, initial);
    res.errors = b.errors;
    if (b.entityError) {
        res.status = SketchStatus::Error;
        res.dof.reset();
        res.state = initial;
        res.profiles = regions(s, res.state);
        return res;
    }
    const solver::SolveResult R = b.problem.solve();
    const solver::Diagnosis D = R.diagnosis.value_or(solver::Diagnosis{});
    res.dof = R.dof;

    auto underSet = [&](const std::vector<solver::EntityId>& v) {
        std::set<std::string> out;
        for (auto id : v)
            if (id != solver::ORIGIN_ID && id < solver::PROJ_ID_BASE) out.insert(entityIdOf(id));
        return out;
    };
    const std::set<std::string> under =
        R.diagnosis && R.underconstrainedEntities.empty() ? underSet(D.underconstrainedEntities) : underSet(R.underconstrainedEntities);

    auto ruleF = [&](const std::set<std::string>& u) {
        for (const auto& e : s.entities)
            res.entityState[e.id] =
                e.type == EntityType::Projected ? EntityState::Fixed
                : e.type == EntityType::Text   ? (u.count(e.center) ? EntityState::Free : EntityState::Fixed)
                                               : (u.count(e.id) ? EntityState::Free : EntityState::Fixed);
    };
    auto withArcs = [&](const solver::Group& g, ConflictGroup& cg) {
        for (auto id : g.arcs)
            if (id != solver::ORIGIN_ID && id < solver::PROJ_ID_BASE) cg.arcs.push_back(entityIdOf(id));
        cg.arcs = sortedIds(cg.arcs);
        if (cg.arcs.empty()) return;
        for (const auto& aid : cg.arcs) {
            const Entity* a = s.findEntity(aid);
            if (!a) continue;
            for (const auto& cid : cg.ids)
                if (const Constraint* c = s.findConstraint(cid); c && c->type == "coincident" && c->refs.size() == 2 &&
                                                               std::set<std::string>(c->refs.begin(), c->refs.end()) ==
                                                                   std::set<std::string>{a->start, a->end}) {
                    cg.explanation = "the coincidence " + cid + " of the ends of the arc " + aid +
                                     " is implied by the arc — use a circle";
                    return;
                }
        }
        std::string list;
        for (const auto& a : cg.arcs) list += (list.empty() ? "" : ", ") + a;
        cg.explanation = "the arc " + list + " already keeps its ends at one distance from its centre — the constraints " +
                         "of the group repeat or contradict it";
    };
    auto addRedundantGroups = [&] {
        for (const auto& g : D.groups) {
            if (g.kind != solver::GroupKind::Redundant) continue;
            ConflictGroup cg;
            for (auto id : g.constraints) cg.ids.push_back(constraintIdOf(id));
            cg.ids = sortedIds(cg.ids);
            cg.suggested = g.suggested ? constraintIdOf(g.suggested) : std::string();
            withArcs(g, cg);
            res.redundantGroups.push_back(cg);
        }
    };
    auto addGroups = [&](bool includeConflicting) {
        for (const auto& g : D.groups) {
            if (g.kind == solver::GroupKind::Redundant) continue;
            if (g.kind == solver::GroupKind::Conflicting && !includeConflicting) continue;
            ConflictGroup cg;
            for (auto id : g.constraints) cg.ids.push_back(constraintIdOf(id));
            cg.ids = sortedIds(cg.ids);
            cg.suggested = constraintIdOf(g.suggested);
            cg.undetermined = g.kind == solver::GroupKind::Undetermined;
            withArcs(g, cg);
            res.conflicts.push_back(cg);
        }
    };
    auto ruleC = [&]() {
        ruleF(underSet(D.underconstrainedEntities));
        for (const auto& cg : res.conflicts)
            for (const auto& cid : cg.ids)
                if (const Constraint* c = s.findConstraint(cid))
                    for (const auto& r : c->refs)
                        if (r != "origin") res.entityState[r] = EntityState::Conflict;
    };
    auto toIds = [&](const std::vector<solver::ConstraintId>& v) {
        std::vector<std::string> out;
        for (auto id : v) out.push_back(constraintIdOf(id));
        return sortedIds(out);
    };

    switch (R.status) {
        case solver::SolveStatus::Converged:
            res.status = R.dof == 0 ? SketchStatus::FullyConstrained : SketchStatus::UnderConstrained;
            ruleF(under);
            res.state = readState(b.problem, s);
            for (const auto& [id, w] : b.weights) res.state.weights[id] = w;
            break;
        case solver::SolveStatus::ConvergedRedundant:
            res.status = SketchStatus::OverConstrainedRedundant;
            ruleF(under);
            res.redundant = toIds(D.redundant);
            addRedundantGroups();
            res.state = readState(b.problem, s);
            for (const auto& [id, w] : b.weights) res.state.weights[id] = w;
            break;
        case solver::SolveStatus::Inconsistent:
            res.status = SketchStatus::Conflict;
            addGroups(true);
            res.redundant = toIds(D.redundant);
            addRedundantGroups();
            res.unsatisfied = toIds(R.unsatisfied);
            ruleC();
            res.state = initial;
            break;
        case solver::SolveStatus::NotConverged: {
            bool undetermined = false;
            for (const auto& g : D.groups) undetermined = undetermined || g.kind == solver::GroupKind::Undetermined;
            res.unsatisfied = toIds(R.unsatisfied);
            res.state = initial;
            if (undetermined) {
                res.status = SketchStatus::Conflict;
                addGroups(false);
                res.redundant = toIds(D.redundant);
                addRedundantGroups();
                ruleC();
            } else {
                res.status = SketchStatus::NotConverged;
                ruleF(under);
            }
            break;
        }
        case solver::SolveStatus::Cancelled:
            res.status = SketchStatus::NotConverged;
            res.state = initial;
            break;
    }
    for (const auto& [id, v] : R.referenceValues) {
        const Constraint* rc = s.findConstraint(constraintIdOf(id));
        res.reference[constraintIdOf(id)] = rc && rc->diametral ? 2 * v : v;
    }
    for (const auto& [id, v] : b.weightReference) res.reference[id] = v;
    if (!b.weightRedundant.empty()) {
        std::set<std::string> all(res.redundant.begin(), res.redundant.end());
        all.insert(b.weightRedundant.begin(), b.weightRedundant.end());
        res.redundant = sortedIds(all);
        if (res.status == SketchStatus::FullyConstrained || res.status == SketchStatus::UnderConstrained)
            res.status = SketchStatus::OverConstrainedRedundant;
    }
    if (!b.weightConflicts.empty()) {
        for (const auto& cg : b.weightConflicts) {
            res.conflicts.push_back(cg);
            for (const auto& cid : cg.ids)
                if (const Constraint* c = s.findConstraint(cid))
                    for (const auto& r : c->refs) res.entityState[r] = EntityState::Conflict;
        }
        if (res.status != SketchStatus::Conflict) {
            res.status = SketchStatus::Conflict;
            res.state = initial;
        }
    }

    for (const auto& cg : res.conflicts) {
        Error e("SKETCH_CONFLICT");
        e.with("ids", cg.ids).with("suggested", cg.suggested);
        res.messages.push_back(e);
    }
    if (!res.redundant.empty()) {
        Error e("SKETCH_REDUNDANT");
        e.with("ids", res.redundant);
        res.messages.push_back(e);
    }
    if (res.status == SketchStatus::NotConverged) {
        Error e("SKETCH_NOT_CONVERGED");
        e.with("ids", res.unsatisfied);
        res.messages.push_back(e);
    }
    res.profiles = regions(s, res.state);
    return res;
}

Result<Branch> inferBranch(const SketchData& s, const Constraint& c, std::optional<double> value) {
    solver::SketchProblem p;
    std::vector<Error> errors;
    if (!addEntities(p, s, stateOf(s), errors)) return errors.empty() ? Error("SKETCH_BAD_REFS") : errors.front();
    if (!solver::parseConstraintType(c.type) || !matchesSignature(s, c.refs, c.type))
        return Error("SKETCH_BAD_REFS").withObject(c.id).with("detail", std::string("refs"));
    solver::ConstraintSpec spec = toSpec(s, c, c.refs, value);
    spec.driving = value.has_value();
    spec.branch.reset();
    auto r = p.inferBranch(spec);
    if (!r) return mapSolverError(r.error(), c.id);
    return fromSolverBranch(*r);
}

Result<double> measure(const SketchData& s, const std::string& constraintId) {
    const Constraint* c = s.findConstraint(constraintId);
    if (!c || !isDimensionType(c->type)) return Error("SKETCH_BAD_REFS").withObject(constraintId).with("detail", std::string("refs"));
    if (c->type == "weight") {
        if (!matchesSignature(s, c->refs, c->type)) return Error("SKETCH_BAD_REFS").withObject(c->id).with("detail", std::string("refs"));
        const Entity* sp = s.findEntity(c->refs[1]);
        const size_t idx = static_cast<size_t>(std::find(sp->poles.begin(), sp->poles.end(), c->refs[0]) - sp->poles.begin());
        return sp->weights.size() == sp->poles.size() ? sp->weights[idx] : 1.0;
    }
    solver::SketchProblem p;
    std::vector<Error> errors;
    if (!addEntities(p, s, stateOf(s), errors)) return errors.empty() ? Error("SKETCH_BAD_REFS") : errors.front();
    if (!solver::parseConstraintType(c->type) || !matchesSignature(s, c->refs, c->type))
        return Error("SKETCH_BAD_REFS").withObject(c->id).with("detail", std::string("refs"));
    solver::ConstraintSpec spec = toSpec(s, *c, c->refs, std::nullopt);
    spec.driving = false;
    if (auto st = p.addConstraint(spec); !st) return mapSolverError(st.error(), c->id);
    return c->diametral ? 2 * p.measure(spec.id) : p.measure(spec.id);
}

Result<DragPlan> dragBegin(const SketchData& s, const SolvedState& state, const std::string& entity, const Point2& grab) {
    DragPlan plan;
    plan.grab = grab;
    if (entity == "origin") return plan;
    const Entity* e = s.findEntity(entity);
    if (!e) return Error("SKETCH_BAD_REFS").withObject(entity).with("detail", std::string("refs"));
    auto pos = [&](const std::string& id) {
        auto it = state.points.find(id);
        return it != state.points.end() ? it->second : Point2::Zero();
    };
    if (isFormulaCurve(*e) || formulaCurveOfPole(s, e->id)) return plan;
    switch (e->type) {
        case EntityType::Point: plan.targets.push_back({false, e->id, pos(e->id)}); break;
        case EntityType::Line:
            plan.targets.push_back({false, e->p1, pos(e->p1)});
            plan.targets.push_back({false, e->p2, pos(e->p2)});
            break;
        case EntityType::Circle: plan.targets.push_back({true, e->id, grab}); break;
        case EntityType::Text: plan.targets.push_back({false, e->center, pos(e->center)}); break;
        case EntityType::Ellipse: plan.targets.push_back({false, e->center, pos(e->center)}); break;
        case EntityType::Arc:
        case EntityType::EllipseArc: {
            const std::string cand[3] = {e->start, e->end, e->center};
            std::string best = cand[0];
            double bd = (pos(cand[0]) - grab).norm();
            for (int i = 1; i < 3; ++i) {
                const double d = (pos(cand[i]) - grab).norm();
                if (d < bd) {
                    bd = d;
                    best = cand[i];
                }
            }
            plan.targets.push_back({false, best, pos(best)});
            break;
        }
        case EntityType::Bezier:
        case EntityType::BSpline: {
            std::string best;
            double bd = 0;
            for (const auto& q : e->poles) {
                const double d = (pos(q) - grab).norm();
                if (best.empty() || d < bd) bd = d, best = q;
            }
            if (!best.empty()) plan.targets.push_back({false, best, pos(best)});
            break;
        }
        default: break;
    }
    return plan;
}

SketchDragResult drag(const SketchData& s, const Values& values, const SolvedState& state, const DragPlan& plan,
                      const Point2& cursor) {
    SketchDragResult res;
    res.state = state;
    Built b = build(s, values, state);
    if (b.entityError) {
        res.status = SketchDragResult::Status::Failed;
        return res;
    }
    if (plan.targets.empty()) {
        res.status = SketchDragResult::Status::Constrained;
    } else {
        std::vector<solver::DragTarget> targets;
        for (const auto& t : plan.targets) {
            solver::DragTarget dt;
            dt.entity = numberOf(t.entity);
            if (t.radius) {
                dt.kind = solver::DragTarget::Kind::Radius;
                dt.x = cursor.x();
                dt.y = cursor.y();
            } else {
                const Point2 p = t.start + (cursor - plan.grab);
                dt.x = p.x();
                dt.y = p.y();
            }
            targets.push_back(dt);
        }
        auto r = b.problem.drag(targets);
        if (!r || r->status == solver::DragStatus::Failed || r->status == solver::DragStatus::Cancelled) {
            res.status = SketchDragResult::Status::Failed;
        } else {
            res.status = r->status == solver::DragStatus::Reached ? SketchDragResult::Status::Reached
                                                                  : SketchDragResult::Status::Constrained;
            res.state = readState(b.problem, s);
            for (const auto& [id, w] : b.weights) res.state.weights[id] = w;
        }
    }
    for (const auto& c : b.problem.constraints())
        if (solver::isDimension(c.type) && !c.driving) {
            const Constraint* rc = s.findConstraint(constraintIdOf(c.id));
            res.reference[constraintIdOf(c.id)] = (rc && rc->diametral ? 2 : 1) * b.problem.measure(c.id);
        }
    for (const auto& [id, v] : b.weightReference) res.reference[id] = v;
    return res;
}

std::vector<Point2> pointMotions(const SketchData& s, const Values& values, const SolvedState& state, const std::string& point) {
    const Entity* e = s.findEntity(point);
    if (!e || e->type != EntityType::Point) return {};
    Built b = build(s, values, state);
    if (b.entityError) return {};
    std::vector<Point2> out;
    for (const auto& d : b.problem.pointMotions(numberOf(point))) out.emplace_back(d[0], d[1]);
    return out;
}

bool isWeakId(const std::string& id) { return id.size() > 1 && id[0] == 'w' && std::isdigit(static_cast<unsigned char>(id[1])); }

std::optional<double> weakValue(const Constraint& c, const SolvedState& st) {
    auto pt = [&](const std::string& id) -> std::optional<Point2> {
        if (id == "origin") return Point2::Zero();
        const auto it = st.points.find(id);
        return it == st.points.end() ? std::nullopt : std::optional<Point2>(it->second);
    };
    if ((c.type == "distanceX" || c.type == "distanceY") && c.refs.size() == 2) {
        const auto a = pt(c.refs[0]), b = pt(c.refs[1]);
        if (!a || !b) return std::nullopt;
        return c.type == "distanceX" ? b->x() - a->x() : b->y() - a->y();
    }
    if (c.refs.size() != 1) return std::nullopt;
    if (c.type == "diameter") {
        const auto it = st.radii.find(c.refs[0]);
        return it == st.radii.end() ? std::nullopt : std::optional<double>(2 * it->second);
    }
    if (c.type == "semiMajor" || c.type == "semiMinor" || c.type == "ellipseAngle") {
        const auto it = st.ellipses.find(c.refs[0]);
        if (it == st.ellipses.end()) return std::nullopt;
        if (c.type == "semiMajor") return it->second.rx;
        if (c.type == "semiMinor") return it->second.ry;
        double a = std::fmod(it->second.angle, std::numbers::pi);
        return a < 0 ? a + std::numbers::pi : a;
    }
    return std::nullopt;
}

namespace {
std::optional<double> arcRadius(const SketchData& s, const SolvedState& st, const std::string& id) {
    const Entity* e = s.findEntity(id);
    if (!e || e->type != EntityType::Arc || !st.points.count(e->start) || !st.points.count(e->center)) return std::nullopt;
    return (st.points.at(e->start) - st.points.at(e->center)).norm();
}
std::optional<double> lineLength(const SketchData& s, const SolvedState& st, const std::string& id) {
    const Entity* e = s.findEntity(id);
    if (!e || e->type != EntityType::Line || !st.points.count(e->p1) || !st.points.count(e->p2)) return std::nullopt;
    return (st.points.at(e->p2) - st.points.at(e->p1)).norm();
}
std::optional<Point2> lineDirection(const SketchData& s, const SolvedState& st, const std::string& id) {
    const Entity* e = s.findEntity(id);
    if (!e) return std::nullopt;
    if (e->type == EntityType::Line && st.points.count(e->p1) && st.points.count(e->p2)) return st.points.at(e->p2) - st.points.at(e->p1);
    if (e->type == EntityType::Projected)
        if (const auto it = s.projections.find(id); it != s.projections.end() && it->second.kind == Projection::Kind::Line)
            return Point2(it->second.x2 - it->second.x1, it->second.y2 - it->second.y1);
    return std::nullopt;
}
std::optional<double> lineAngle(const SketchData& s, const SolvedState& st, const Constraint& c) {
    const auto da = lineDirection(s, st, c.refs[0]), db = lineDirection(s, st, c.refs[1]);
    if (!da || !db) return std::nullopt;
    const Point2 d1 = *da, d2 = *db;
    const double phi = std::abs(std::atan2(geom2::cross2(d1, d2), d1.dot(d2)));
    return c.branch && c.branch->supplementary ? std::numbers::pi - phi : phi;
}
}

std::map<std::string, double> measureWeak(const SketchData& s, const SolvedState& st, const std::vector<Constraint>& weak) {
    std::map<std::string, double> out;
    for (const auto& c : weak) {
        if (!isDimensionType(c.type)) continue;
        std::optional<double> v = c.type == "radius" && c.refs.size() == 1   ? arcRadius(s, st, c.refs[0])
                                  : c.type == "length" && c.refs.size() == 1 ? lineLength(s, st, c.refs[0])
                                  : c.type == "angle" && c.refs.size() == 2  ? lineAngle(s, st, c)
                                                                             : weakValue(c, st);
        if (v) out[c.id] = *v;
    }
    return out;
}

std::set<std::string> axisLines(const SketchData& s) {
    std::map<std::string, std::string> owner;
    for (const auto& e : s.entities)
        for (const auto* p : {&e.p1, &e.p2, &e.center, &e.start, &e.end})
            if (!p->empty()) owner[*p] = e.id;
    std::set<std::string> linked;
    for (const auto& c : s.constraints) {
        if (c.type != "coincident" || c.refs.size() != 2) continue;
        const auto a = owner.find(c.refs[0]), b = owner.find(c.refs[1]);
        if (a == owner.end() || b == owner.end() || a->second == b->second) continue;
        const Entity* ea = s.findEntity(a->second);
        const Entity* eb = s.findEntity(b->second);
        if (eb && eb->type != EntityType::Projected) linked.insert(c.refs[0]);
        if (ea && ea->type != EntityType::Projected) linked.insert(c.refs[1]);
    }
    std::set<std::string> out;
    for (const auto& e : s.entities)
        if (e.type == EntityType::Line && e.construction && !(linked.count(e.p1) && linked.count(e.p2))) out.insert(e.id);
    return out;
}

bool diametralAxisAtPoint(const SketchData& s, const Constraint& c, const SolvedState* st, const std::vector<AxisLine>& extra) {
    constexpr double TOL = 1e-6;
    if (!c.diametral || c.type != "distance" || c.refs.size() != 2) return false;
    auto pos = [&](const std::string& id) -> std::optional<Point2> {
        if (id == "origin") return Point2::Zero();
        if (st)
            if (const auto it = st->points.find(id); it != st->points.end()) return it->second;
        const Entity* e = s.findEntity(id);
        if (!e) return std::nullopt;
        if (e->type == EntityType::Point) return Point2(e->x, e->y);
        if (e->type == EntityType::Projected)
            if (const auto pr = s.projections.find(id); pr != s.projections.end() && pr->second.kind == Projection::Kind::Point)
                return Point2(pr->second.px, pr->second.py);
        return std::nullopt;
    };
    const Entity* l = s.findEntity(c.refs[1]);
    if (!l || l->type != EntityType::Line) return false;
    const auto q = pos(c.refs[0]), a = pos(l->p1), b = pos(l->p2);
    if (!q || !a || !b || (*b - *a).norm() <= TOL) return false;
    const Point2 u = (*b - *a).normalized();
    std::vector<AxisLine> axes = extra;
    const std::set<std::string> ids = axisLines(s);
    for (const auto& e : s.entities) {
        if (e.type == EntityType::Line && ids.count(e.id)) {
            if (e.id == l->id) return false;
            const auto p1 = pos(e.p1), p2 = pos(e.p2);
            if (p1 && p2) axes.push_back({*p1, Point2(*p2 - *p1)});
        } else if (e.type == EntityType::Projected) {
            const auto pr = s.projections.find(e.id);
            if (pr != s.projections.end() && pr->second.kind == Projection::Kind::Line)
                axes.push_back({Point2(pr->second.x1, pr->second.y1), Point2(pr->second.x2 - pr->second.x1, pr->second.y2 - pr->second.y1)});
        }
    }
    if (axes.empty()) axes = {{Point2::Zero(), Point2(1, 0)}, {Point2::Zero(), Point2(0, 1)}};
    auto onAxis = [&](const Point2& x, const AxisLine& ax) {
        const Point2 dv = ax.dir.normalized(), w = x - ax.p;
        return std::abs(dv.x() * w.y() - dv.y() * w.x()) <= TOL;
    };
    bool pointOnAxis = false;
    for (const auto& ax : axes) {
        if (ax.dir.norm() <= TOL) continue;
        const Point2 dv = ax.dir.normalized();
        if (std::abs(dv.x() * u.y() - dv.y() * u.x()) > TOL) continue;
        if (onAxis(*a, ax) && onAxis(*b, ax)) return false;
        if (onAxis(*q, ax)) pointOnAxis = true;
    }
    return pointOnAxis;
}

namespace {
int weakDecimals(double v) {
    v = std::abs(v);
    double scale = 1;
    for (int k = 0; k <= 6; ++k, scale *= 10)
        if (std::abs(v * scale - std::round(v * scale)) <= WEAK_BASE_ROUND_TOL * scale) return k;
    return 7;
}

bool weakRound(double v) {
    v = std::abs(v);
    if (v == 0) return true;
    const double scale = std::pow(10.0, WEAK_ROUND_DIGITS - 1 - std::floor(std::log10(v)));
    return std::abs(std::round(v * scale) / scale - v) <= WEAK_ROUND_TOL * std::max(1.0, v);
}
bool isRoundDegrees(double deg) { return std::abs(std::round(deg) - deg) <= WEAK_ROUND_TOL * std::max(1.0, std::abs(deg)); }
}

namespace {
WeakSet weakPass(const SketchData& s, const SolvedState& st, const Values& values, const std::set<std::string>& extraMain) {
    WeakSet ws;
    std::map<std::string, std::string> owner;
    for (const auto& e : s.entities) {
        for (const auto* p : {&e.p1, &e.p2, &e.center, &e.start, &e.end})
            if (!p->empty()) owner[*p] = e.id;
        for (const auto& q : e.poles) owner[q] = e.id;
    }
    auto unitOf = [&](const std::string& id) {
        auto it = owner.find(id);
        return it != owner.end() ? it->second : id;
    };
    std::set<std::string> mainUnits;
    for (const auto& e : s.entities)
        if (!owner.count(e.id) && e.type != EntityType::Projected && (!e.construction || extraMain.count(e.id))) mainUnits.insert(e.id);
    std::set<std::string> involved = mainUnits;
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& c : s.constraints) {
            bool touches = false;
            for (const auto& r : c.refs) touches = touches || involved.count(unitOf(r));
            if (!touches) continue;
            for (const auto& r : c.refs) {
                const std::string u = unitOf(r);
                const Entity* e = s.findEntity(u);
                if (r == "origin" || !e || e->type == EntityType::Projected || involved.count(u)) continue;
                involved.insert(u);
                grew = true;
            }
        }
    }
    Built b = build(s, values, st);
    if (b.entityError) return ws;
    std::vector<solver::EntityId> targets;
    for (const auto& e : s.entities)
        if (mainUnits.count(unitOf(e.id)) && (e.type == EntityType::Point || e.type == EntityType::Line || e.type == EntityType::Circle ||
                                              e.type == EntityType::Arc || isEllipseType(e.type)))
            targets.push_back(numberOf(e.id));
    std::vector<const Entity*> ents;
    for (const auto& e : s.entities)
        if (involved.count(unitOf(e.id))) ents.push_back(&e);
    std::sort(ents.begin(), ents.end(), [](auto* a, auto* b2) { return compareIds(a->id, b2->id) < 0; });
    const auto& P = st.points;
    std::vector<Constraint> cands;
    std::vector<std::optional<double>> candValues;
    std::vector<int> candGroup;
    int group = -1, groups = 0;
    auto add = [&](const std::string& type, std::vector<std::string> refs, std::optional<double> v = std::nullopt) {
        Constraint c;
        c.type = type;
        c.refs = std::move(refs);
        if (v) c.driving = true;
        cands.push_back(std::move(c));
        candValues.push_back(v);
        candGroup.push_back(group);
    };
    auto direction = [&](const Entity& e) -> char {
        if (!P.count(e.p1) || !P.count(e.p2)) return 0;
        const Point2 dv = P.at(e.p2) - P.at(e.p1);
        const double tol = WEAK_ALIGN_TOL * std::max(1.0, dv.norm());
        return std::abs(dv.y()) <= tol ? 'h' : std::abs(dv.x()) <= tol ? 'v' : 0;
    };
    for (const Entity* e : ents) {
        if (e->type != EntityType::Line) continue;
        bool directed = false;
        for (const auto& c : s.constraints)
            if ((c.type == "horizontal" || c.type == "vertical") && c.refs.size() == 1 && c.refs[0] == e->id) directed = true;
        if (directed) continue;
        if (const char dir = direction(*e); dir == 'h') add("horizontal", {e->id});
        else if (dir == 'v') add("vertical", {e->id});
    }
    for (const Entity* e : ents) {
        if (e->type == EntityType::Circle) {
            const auto it = st.radii.find(e->id);
            add("diameter", {e->id}, 2 * (it != st.radii.end() ? it->second : e->r));
        } else if (e->type == EntityType::Arc) {
            if (auto r = arcRadius(s, st, e->id)) add("radius", {e->id}, *r);
        } else if (isEllipseType(e->type)) {
            const auto it = st.ellipses.find(e->id);
            const SolvedState::EllipseShape sh = it != st.ellipses.end() ? it->second : SolvedState::EllipseShape{e->rx, e->ry, e->angle};
            double ang = std::fmod(sh.angle, std::numbers::pi);
            if (ang < 0) ang += std::numbers::pi;
            add("semiMajor", {e->id}, sh.rx);
            add("semiMinor", {e->id}, sh.ry);
            add("ellipseAngle", {e->id}, ang);
        }
    }
    auto posOf = [&](const std::string& id) { return id == "origin" ? Point2(Point2::Zero()) : P.at(id); };
    auto pairXY = [&](const std::string& a, const std::string& b, bool x, bool y) {
        group = x && y ? groups++ : -1;
        struct Reset {
            int& g;
            ~Reset() { g = -1; }
        } reset{group};
        const Point2 dv = posOf(b) - posOf(a);
        const double tol = WEAK_ALIGN_TOL * std::max(1.0, dv.norm());
        const bool zx = std::abs(dv.x()) <= tol, zy = std::abs(dv.y()) <= tol, signedFrom = a == "origin";
        if (x && y && zx && zy) add("coincident", {a, b});
        if (x) {
            if (zx) add("vertical", {a, b});
            else if (signedFrom || dv.x() > 0) add("distanceX", {a, b}, dv.x());
            else add("distanceX", {b, a}, -dv.x());
        }
        if (y) {
            if (zy) add("horizontal", {a, b});
            else if (signedFrom || dv.y() > 0) add("distanceY", {a, b}, dv.y());
            else add("distanceY", {b, a}, -dv.y());
        }
    };
    const std::set<std::string> axes = axisLines(s);
    auto isAxis = [&](const Entity& l) { return axes.count(l.id) > 0; };
    auto axisEnd = [&](const std::string& pid) -> std::optional<std::pair<bool, bool>> {
        const auto it = owner.find(pid);
        if (it == owner.end()) return std::nullopt;
        const Entity* o = s.findEntity(it->second);
        if (!o || !isAxis(*o)) return std::nullopt;
        const char dir = direction(*o);
        return std::pair<bool, bool>(dir == 'v', dir == 'h');
    };
    for (const Entity* e : ents) {
        if (e->type != EntityType::Point || !P.count(e->id)) continue;
        if (axisEnd(e->id)) continue;
        const bool x = true, y = true;
        const Point2 q = P.at(e->id);
        const double tol = WEAK_ALIGN_TOL * std::max(1.0, q.norm());
        const bool zx = std::abs(q.x()) <= tol, zy = std::abs(q.y()) <= tol;
        if (x && y && zx && zy) add("coincident", {"origin", e->id});
        if (x && zx) add("vertical", {"origin", e->id});
        if (y && zy) add("horizontal", {"origin", e->id});
    }
    std::map<std::string, std::string> pointRoot;
    std::function<std::string(const std::string&)> pr = [&](const std::string& x) -> std::string {
        const auto it = pointRoot.find(x);
        if (it == pointRoot.end() || it->second == x) return x;
        return pointRoot[x] = pr(it->second);
    };
    for (const auto& c : s.constraints)
        if (c.type == "coincident" && c.refs.size() == 2) {
            const std::string a = pr(c.refs[0]), b2 = pr(c.refs[1]);
            if (a != b2) pointRoot[a] = b2;
        }
    auto angleTo = [&](const Entity& l) -> std::optional<std::pair<Constraint, double>> {
        const Entity* best = nullptr;
        std::string vb, ve;
        for (const Entity* n : ents) {
            if (n == &l || n->type != EntityType::Line || isAxis(*n) || !P.count(n->p1) || !P.count(n->p2)) continue;
            std::string cn, cl;
            for (const auto& a : {n->p1, n->p2})
                for (const auto& b2 : {l.p1, l.p2})
                    if (cn.empty() && (a == b2 || pr(a) == pr(b2))) cn = a, cl = b2;
            if (cn.empty()) continue;
            const Point2 d1 = P.at(n->p2) - P.at(n->p1), d2 = P.at(l.p2) - P.at(l.p1);
            const double sn = std::abs(geom2::cross2(d1, d2)) / (d1.norm() * d2.norm());
            if (!(sn > WEAK_ALIGN_TOL)) continue;
            const bool aligned = direction(*n) != 0;
            if (!best || (aligned && !direction(*best))) best = n, vb = cn, ve = cl;
        }
        if (!best) return std::nullopt;
        const Point2 d1 = P.at(best->p2) - P.at(best->p1), d2 = P.at(l.p2) - P.at(l.p1);
        const Point2 r1 = P.at(vb == best->p1 ? best->p2 : best->p1) - P.at(vb), r2 = P.at(ve == l.p1 ? l.p2 : l.p1) - P.at(ve);
        const double alpha = std::atan2(std::abs(geom2::cross2(r1, r2)), r1.dot(r2));
        Constraint c;
        c.type = "angle";
        c.refs = {best->id, l.id};
        Branch br;
        br.kind = Branch::Kind::Angle;
        br.sign = geom2::cross2(d1, d2) >= 0 ? 1 : -1;
        br.supplementary = (vb == best->p2) != (ve == l.p2);
        c.branch = br;
        return std::make_pair(c, alpha);
    };
    auto axisAngle = [&](const Entity& l) -> std::optional<std::pair<Constraint, double>> {
        const Point2 d2 = P.at(l.p2) - P.at(l.p1);
        const double L = d2.norm();
        const double toX = std::atan2(std::abs(d2.y()), std::abs(d2.x()));
        const bool nearX = toX <= std::numbers::pi / 4 + 1e-12;
        const double deg = (nearX ? toX : std::numbers::pi / 2 - toX) * 180 / std::numbers::pi;
        if (!weakRound(L) || !isRoundDegrees(deg) || (weakRound(std::abs(d2.x())) && weakRound(std::abs(d2.y())))) return std::nullopt;
        const std::string src = nearX ? "sketch:x" : "sketch:y";
        const Entity* axis = nullptr;
        for (const auto& e : s.entities)
            if (e.type == EntityType::Projected && e.source == src && s.projections.count(e.id) &&
                s.projections.at(e.id).kind == Projection::Kind::Line && (!axis || compareIds(e.id, axis->id) < 0))
                axis = &e;
        if (!axis) return std::nullopt;
        const Projection& g = s.projections.at(axis->id);
        const Point2 d1(g.x2 - g.x1, g.y2 - g.y1);
        const double a0 = std::atan2(geom2::cross2(d1, d2), d1.dot(d2));
        Constraint c;
        c.type = "angle";
        c.refs = {axis->id, l.id};
        Branch br;
        br.kind = Branch::Kind::Angle;
        br.sign = a0 >= 0 ? 1 : -1;
        br.supplementary = std::abs(a0) > std::numbers::pi / 2;
        c.branch = br;
        return std::make_pair(c, br.supplementary ? std::numbers::pi - std::abs(a0) : std::abs(a0));
    };
    for (const Entity* e : ents) {
        if (e->type == EntityType::Line && !isAxis(*e) && P.count(e->p1) && P.count(e->p2)) {
            if (direction(*e)) {
                add("length", {e->id}, (P.at(e->p2) - P.at(e->p1)).norm());
            } else if (const auto an = angleTo(*e)) {
                add("length", {e->id}, (P.at(e->p2) - P.at(e->p1)).norm());
                add("angle", an->first.refs, an->second);
                cands.back().branch = an->first.branch;
            } else if (const auto ax = axisAngle(*e)) {
                add("length", {e->id}, (P.at(e->p2) - P.at(e->p1)).norm());
                add("angle", ax->first.refs, ax->second);
                cands.back().branch = ax->first.branch;
            } else {
                pairXY(e->p1, e->p2, true, true);
            }
        } else if ((e->type == EntityType::Arc || e->type == EntityType::EllipseArc) && P.count(e->center) && P.count(e->start) &&
                   P.count(e->end)) {
            pairXY(e->center, e->start, true, true);
            pairXY(e->center, e->end, true, true);
        }
    }
    std::map<std::string, std::string> parent;
    for (const auto& u : involved) parent[u] = u;
    std::function<std::string(const std::string&)> root = [&](const std::string& u) -> std::string {
        const auto it = parent.find(u);
        if (it == parent.end() || it->second == u) return u;
        return it->second = root(it->second);
    };
    for (const auto& c : s.constraints) {
        std::string first;
        for (const auto& r : c.refs) {
            const std::string u = unitOf(r);
            if (!parent.count(u)) continue;
            if (first.empty()) first = root(u);
            else parent[root(u)] = first;
        }
    }
    std::map<std::string, std::string> anchor;
    for (const auto& id : s.weakAnchors) {
        const Entity* e = s.findEntity(id);
        if (e && e->type == EntityType::Point && P.count(id) && involved.count(unitOf(id)) && !axisEnd(id))
            anchor.emplace(root(unitOf(id)), id);
    }
    std::set<std::string> tied;
    for (const auto& c : s.constraints) {
        if (std::find(c.refs.begin(), c.refs.end(), "origin") == c.refs.end()) continue;
        for (const auto& r : c.refs) {
            if (r == "origin" || !parent.count(unitOf(r))) continue;
            tied.insert(root(unitOf(r)));
            const Entity* e = s.findEntity(r);
            if (e && e->type == EntityType::Point && P.count(r) && !axisEnd(r)) anchor.emplace(root(unitOf(r)), r);
        }
    }
    auto virtualVertex = [&](const Entity& e) {
        if (e.type != EntityType::Point || owner.count(e.id)) return false;
        std::set<std::string> lines;
        for (const auto& c : s.constraints)
            if (c.type == "pointOnObject" && c.refs.size() == 2 && c.refs[0] == e.id)
                if (const Entity* l = s.findEntity(c.refs[1]);
                    l && (l->type == EntityType::Line || (isSplineType(l->type) && !l->periodic)) && !l->construction)
                    lines.insert(l->id);
        return lines.size() >= 2;
    };
    for (const Entity* e : ents)
        if (P.count(e->id) && virtualVertex(*e)) anchor.emplace(root(unitOf(e->id)), e->id);
    std::vector<std::string> loopOrder;
    for (int pass = 0; pass < 2; ++pass)
        for (const Entity* e : ents) {
            const std::string r = root(unitOf(e->id));
            if ((pass == 0) == (tied.count(r) > 0) && std::find(loopOrder.begin(), loopOrder.end(), r) == loopOrder.end())
                loopOrder.push_back(r);
        }
    std::set<std::string> patternCopies;
    for (const auto& g : s.groups)
        if (g.type == "linearPattern" || g.type == "circularPattern")
            for (const auto& m : g.members) patternCopies.insert(m.id);
    std::vector<std::string> baseSet;
    for (const auto& e : s.entities)
        if (e.type == EntityType::Projected && P.count(e.id)) baseSet.push_back(e.id);
    auto sortBases = [&] { std::sort(baseSet.begin(), baseSet.end(), [](const auto& x, const auto& y) { return compareIds(x, y) < 0; }); };
    sortBases();
    auto nearestBase = [&](const std::string& p) {
        std::string best;
        double bd = 0;
        for (const auto& q : baseSet)
            if (const double d = (P.at(q) - P.at(p)).norm(); best.empty() || d < bd) best = q, bd = d;
        return std::pair<std::string, double>(best, bd);
    };
    std::map<std::string, std::string> base;
    std::map<std::string, std::vector<std::string>> baseChoices;
    for (const auto& r : loopOrder) {
        std::vector<std::string> pts;
        for (const Entity* e : ents)
            if (e->type == EntityType::Point && P.count(e->id) && !axisEnd(e->id) && root(unitOf(e->id)) == r) pts.push_back(e->id);
        if (tied.count(r) || baseSet.empty()) {
            base[r] = "origin";
            if (!pts.empty()) anchor.emplace(r, pts.front());
        } else {
            if (!anchor.count(r)) {
                std::string bestP;
                double bd = 0;
                for (const auto& p : pts)
                    if (const double d = nearestBase(p).second; bestP.empty() || d < bd) bestP = p, bd = d;
                if (!bestP.empty()) anchor[r] = bestP;
            }
            if (anchor.count(r)) {
                base[r] = nearestBase(anchor.at(r)).first;
                baseChoices[r] = baseSet;
            }
        }
        for (const auto& p : pts)
            if (!patternCopies.count(unitOf(p)) && !patternCopies.count(p)) baseSet.push_back(p);
        sortBases();
    }
    std::map<size_t, std::string> fromBase;
    std::map<size_t, std::string> fromLoop;
    for (const Entity* e : ents) {
        if (e->type != EntityType::Point || !P.count(e->id)) continue;
        const std::string r = root(unitOf(e->id));
        const auto it = anchor.find(r);
        if (it == anchor.end() || it->second != e->id) continue;
        const size_t before = cands.size();
        pairXY("origin", e->id, true, true);
        if (base.at(r) != "origin")
            for (size_t i = before; i < cands.size(); ++i) fromBase[i] = base.at(r), fromLoop[i] = r;
    }
    auto replaced = [&](size_t i) {
        std::vector<std::pair<Constraint, std::optional<double>>> out;
        const Constraint& c = cands[i];
        const std::string p = c.refs[1];
        const bool x = c.type == "coincident" || c.type == "distanceX" || c.type == "vertical";
        const bool y = c.type == "coincident" || c.type == "distanceY" || c.type == "horizontal";
        const size_t before = cands.size();
        std::string b = fromBase.at(i);
        if (c.type != "coincident") {
            const auto& choices = baseChoices.at(fromLoop.at(i));
            std::vector<std::string> order = choices;
            std::stable_sort(order.begin(), order.end(), [&](const std::string& u, const std::string& v) {
                const double du = (P.at(u) - P.at(p)).norm(), dv = (P.at(v) - P.at(p)).norm();
                return du < dv || (du == dv && compareIds(u, v) < 0);
            });
            auto decimals = [&](const std::string& q) {
                const Point2 d = P.at(p) - P.at(q);
                return weakDecimals(x ? d.x() : d.y());
            };
            int best = decimals(b);
            for (const auto& q : order)
                if (const int k = decimals(q); k < best) b = q, best = k;
        }
        pairXY(b, p, x, y);
        for (size_t j = before; j < cands.size(); ++j) out.emplace_back(cands[j], candValues[j]);
        cands.resize(before), candValues.resize(before), candGroup.resize(before);
        return out;
    };
    std::map<std::string, std::string> chainFrom;
    for (const auto& [r, a] : anchor) {
        if (std::find(s.weakChains.begin(), s.weakChains.end(), a) == s.weakChains.end()) continue;
        std::map<std::string, std::set<std::string>> adj;
        auto isLoopPoint = [&](const std::string& id) {
            const Entity* e = s.findEntity(id);
            return e && e->type == EntityType::Point && P.count(id) && !axisEnd(id) && involved.count(unitOf(id)) &&
                   root(unitOf(id)) == r;
        };
        auto link = [&](const std::vector<std::string>& pts) {
            for (const auto& x : pts)
                for (const auto& y : pts)
                    if (x != y) adj[x].insert(y);
        };
        auto pointsOf = [&](const std::string& id, std::vector<std::string>& pts) {
            if (isLoopPoint(id)) return pts.push_back(id);
            const Entity* e = s.findEntity(id);
            if (!e || e->type == EntityType::Point) return;
            for (const auto* q : {&e->p1, &e->p2, &e->center, &e->start, &e->end})
                if (!q->empty() && isLoopPoint(*q)) pts.push_back(*q);
        };
        for (const Entity* e : ents) {
            std::vector<std::string> pts;
            pointsOf(e->id, pts);
            link(pts);
        }
        for (const auto& c : s.constraints) {
            std::vector<std::string> pts;
            for (const auto& q : c.refs) pointsOf(q, pts);
            link(pts);
        }
        std::vector<std::string> queue{a};
        std::set<std::string> seen{a};
        for (size_t i = 0; i < queue.size(); ++i) {
            std::vector<std::string> next(adj[queue[i]].begin(), adj[queue[i]].end());
            std::sort(next.begin(), next.end(), [](const auto& x, const auto& y) { return compareIds(x, y) < 0; });
            for (const auto& n : next)
                if (seen.insert(n).second) chainFrom[n] = queue[i], queue.push_back(n);
        }
    }
    for (const Entity* e : ents) {
        if (e->type != EntityType::Point || !P.count(e->id)) continue;
        if (axisEnd(e->id)) continue;
        const auto ch = chainFrom.find(e->id);
        const std::string& ref = ch != chainFrom.end() ? ch->second : anchor.at(root(unitOf(e->id)));
        if (ref != e->id) pairXY(ref, e->id, true, true);
    }
    std::vector<solver::ConstraintSpec> specs;
    for (size_t i = 0; i < cands.size(); ++i) {
        Constraint c = cands[i];
        c.id = "w" + std::to_string(i + 1);
        specs.push_back(toSpec(s, c, c.refs, candValues[i]));
    }
    int eqs = 0;
    const std::vector<int> accepted = b.problem.selectIndependentConditioned(specs, targets, &eqs, WEAK_COND_TOL, candGroup);
    ws.dof = eqs;
    for (int k : accepted) {
        const size_t i = static_cast<size_t>(k);
        std::vector<std::pair<Constraint, std::optional<double>>> items;
        if (fromBase.count(i)) items = replaced(i);
        else items.emplace_back(cands[i], candValues[i]);
        for (auto& [c, v] : items) {
            c.id = "w" + std::to_string(ws.items.size() + 1);
            if (v) ws.values[c.id] = *v;
            ws.items.push_back(std::move(c));
        }
    }
    std::vector<solver::EntityId> axisTargets = targets;
    const size_t shown = cands.size();
    std::vector<int> pass2(accepted.begin(), accepted.end());
    for (const Entity* e : ents)
        if (isAxis(*e) && P.count(e->p1) && P.count(e->p2)) {
            axisTargets.push_back(numberOf(e->id));
            for (const auto& p : {e->p1, e->p2}) {
                const size_t before = cands.size();
                pairXY("origin", p, true, true);
                for (size_t i = before; i < cands.size(); ++i) pass2.push_back(static_cast<int>(i));
            }
        }
    if (cands.size() == shown) return ws;
    std::vector<solver::ConstraintSpec> specs2;
    for (int i : pass2) {
        Constraint c = cands[static_cast<size_t>(i)];
        c.id = "w" + std::to_string(i + 1);
        specs2.push_back(toSpec(s, c, c.refs, candValues[static_cast<size_t>(i)]));
    }
    int eqs2 = 0;
    const std::vector<int> accepted2 = b.problem.selectIndependent(specs2, axisTargets, &eqs2);
    int next = static_cast<int>(ws.items.size());
    for (int k : accepted2) {
        const int i = pass2[static_cast<size_t>(k)];
        if (static_cast<size_t>(i) < shown) continue;
        Constraint c = cands[static_cast<size_t>(i)];
        c.id = "w" + std::to_string(++next);
        if (const auto& v = candValues[static_cast<size_t>(i)]) ws.values[c.id] = *v;
        ws.implicit.push_back(std::move(c));
    }
    ws.dof = std::max(ws.dof, eqs2);
    return ws;
}

std::set<std::string> freeAuxiliaryUnits(const SketchData& s) {
    std::map<std::string, std::string> owner;
    for (const auto& e : s.entities) {
        for (const auto* p : {&e.p1, &e.p2, &e.center, &e.start, &e.end})
            if (!p->empty()) owner[*p] = e.id;
        for (const auto& q : e.poles) owner[q] = e.id;
    }
    auto unitOf = [&](const std::string& id) {
        auto it = owner.find(id);
        return it != owner.end() ? it->second : id;
    };
    std::set<std::string> involved, aux;
    for (const auto& e : s.entities)
        if (!owner.count(e.id) && e.type != EntityType::Projected && !e.construction) involved.insert(e.id);
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& c : s.constraints) {
            bool touches = false;
            for (const auto& r : c.refs) touches = touches || involved.count(unitOf(r));
            if (!touches) continue;
            for (const auto& r : c.refs) {
                const std::string u = unitOf(r);
                const Entity* e = s.findEntity(u);
                if (r == "origin" || !e || e->type == EntityType::Projected || involved.count(u)) continue;
                involved.insert(u);
                grew = true;
            }
        }
    }
    for (const auto& e : s.entities)
        if (!owner.count(e.id) && e.type != EntityType::Projected && e.construction && !involved.count(e.id)) aux.insert(e.id);
    return aux;
}
}

WeakSet weakConstraints(const SketchData& s, const SolvedState& st, const Values& values) {
    WeakSet ws = weakPass(s, st, values, {});
    const std::set<std::string> aux = freeAuxiliaryUnits(s);
    if (aux.empty()) return ws;
    SketchData s2 = s;
    Values v2 = values;
    constexpr uint64_t HELD_ID_BASE = uint64_t(1) << 61;
    int k = 0;
    for (const auto* list : {&ws.items, &ws.implicit})
        for (const auto& c : *list) {
            Constraint h = c;
            h.id = "c" + std::to_string(HELD_ID_BASE + uint64_t(++k));
            if (auto it = ws.values.find(c.id); it != ws.values.end()) v2.insert_or_assign(h.id, Result<double>(it->second));
            s2.constraints.push_back(std::move(h));
        }
    const WeakSet w2 = weakPass(s2, st, v2, aux);
    int next = static_cast<int>(ws.items.size() + ws.implicit.size());
    std::map<std::string, std::string> renamed;
    for (const auto* list : {&w2.items, &w2.implicit})
        for (const auto& c : *list) renamed[c.id] = "w" + std::to_string(++next);
    for (const auto& [from, val] : w2.values) ws.values[renamed.at(from)] = val;
    for (Constraint c : w2.items) {
        c.id = renamed.at(c.id);
        ws.auxiliary.push_back(std::move(c));
    }
    for (Constraint c : w2.implicit) {
        c.id = renamed.at(c.id);
        ws.implicit.push_back(std::move(c));
    }
    ws.dof += w2.dof;
    return ws;
}

SketchResult solveWithWeak(const SketchData& s, const Values& values, const WeakSet& ws) {
    if (ws.items.empty() && ws.implicit.empty() && ws.auxiliary.empty()) return solve(s, values);
    SketchData held = s;
    Values hv = values;
    std::vector<Constraint> all = ws.items;
    all.insert(all.end(), ws.implicit.begin(), ws.implicit.end());
    all.insert(all.end(), ws.auxiliary.begin(), ws.auxiliary.end());
    for (const auto& c : all) {
        if (std::any_of(c.refs.begin(), c.refs.end(), [&](const std::string& r) { return r != "origin" && !s.findEntity(r); })) continue;
        held.constraints.push_back(c);
        if (auto it = ws.values.find(c.id); it != ws.values.end()) hv.insert_or_assign(c.id, Result<double>(it->second));
    }
    SketchResult r = solve(held, hv);
    if ((r.status == SketchStatus::FullyConstrained || r.status == SketchStatus::UnderConstrained ||
         r.status == SketchStatus::OverConstrainedRedundant) &&
        r.unsatisfied.empty())
        return r;
    return solve(s, values);
}

SketchResult solveHeld(const SketchData& s, const Values& values) { return solveWithWeak(s, values, weakConstraints(s, stateOf(s), values)); }

SketchResult solveKeeping(const SketchData& s, const Values& values) {
    SketchResult r = solve(s, values);
    const bool projected = std::any_of(s.entities.begin(), s.entities.end(), [](const Entity& e) { return e.type == EntityType::Projected; });
    if (!projected || !r.dof || *r.dof <= 0 ||
        (r.status != SketchStatus::UnderConstrained && r.status != SketchStatus::OverConstrainedRedundant) || !r.unsatisfied.empty())
        return r;
    const SketchResult h = solveHeld(s, values);
    if (!h.unsatisfied.empty() || h.status == SketchStatus::Conflict || h.status == SketchStatus::NotConverged || h.status == SketchStatus::Error)
        return r;
    r.state = h.state;
    r.profiles = h.profiles;
    for (const auto& [id, v] : h.reference)
        if (!isWeakId(id)) r.reference[id] = v;
    return r;
}

std::optional<construe::Plane> datumPlane(const std::string& id) {
    construe::Plane p;
    if (id == "plane:front") {
        p.x = Vec3::UnitX();
        p.y = Vec3::UnitY();
        p.normal = Vec3::UnitZ();
    } else if (id == "plane:top") {
        p.x = Vec3::UnitX();
        p.y = -Vec3::UnitZ();
        p.normal = Vec3::UnitY();
    } else if (id == "plane:right") {
        p.x = -Vec3::UnitZ();
        p.y = Vec3::UnitY();
        p.normal = Vec3::UnitX();
    } else {
        return std::nullopt;
    }
    return p;
}

std::optional<Vec3> datumAxis(const std::string& id) {
    if (id == "axis:x") return Vec3::UnitX();
    if (id == "axis:y") return Vec3::UnitY();
    if (id == "axis:z") return Vec3::UnitZ();
    return std::nullopt;
}

const std::array<DatumDirection, 3>& datumPlaneNormals() {
    static const std::array<DatumDirection, 3> t = [] {
        std::array<DatumDirection, 3> r;
        for (size_t i = 0; i < r.size(); ++i) r[i] = {DATUM_PLANE_IDS[i], datumPlane(DATUM_PLANE_IDS[i])->normal};
        return r;
    }();
    return t;
}

const std::array<DatumDirection, 3>& datumAxisDirections() {
    static const std::array<DatumDirection, 3> t = [] {
        std::array<DatumDirection, 3> r;
        for (size_t i = 0; i < r.size(); ++i) r[i] = {DATUM_AXIS_IDS[i], *datumAxis(DATUM_AXIS_IDS[i])};
        return r;
    }();
    return t;
}

construe::Plane faceFrame(const Point3& p0, const Vec3& nIn) {
    construe::Plane f;
    const Vec3 n = nIn.normalized();
    f.normal = n;
    f.origin = Point3::Zero() - n * (Point3::Zero() - p0).dot(n);
    Vec3 x = Vec3::UnitX() - n * n.x();
    if (x.norm() < FRAME_DEGENERATE_TOL) {
        const Vec3 mz = -Vec3::UnitZ();
        x = mz - n * n.dot(mz);
    }
    f.x = x.normalized();
    f.y = n.cross(f.x);
    return f;
}

}
