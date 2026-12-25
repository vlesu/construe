// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/formula_curve.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace construe::sketch {

bool hasFormulaCurves(const SketchData& s) {
    for (const auto& e : s.entities)
        if (isFormulaCurve(e)) return true;
    return false;
}

namespace {

expr::Env envOf(const FormulaContext& ctx) {
    if (ctx.vars) return ctx.vars->env();
    return expr::Env([](const std::string&) -> expr::EnvValue { return std::nullopt; });
}

Error withField(Error e, const char* field) {
    e.with("field", std::string(field));
    return e;
}

Result<std::pair<expr::Quantity, expr::Quantity>> limits(const FormulaDef& f, const expr::Env& env, const FormulaContext& ctx,
                                                         std::vector<Error>* warnings) {
    auto eval = [&](const std::string& text, const char* field) -> Result<expr::Quantity> {
        auto q = expr::evaluateField(text, std::nullopt, env, ctx.units);
        if (!q) return withField(q.error(), field);
        return *q;
    };
    auto a = eval(f.from, "from");
    if (!a) return a.error();
    auto b = eval(f.to, "to");
    if (!b) return b.error();
    auto adopt = [&](expr::Quantity& q, const expr::Dim& d) {
        if (!q.dim.dimensionless()) return;
        if (d == expr::LENGTH) q = {q.value * expr::lengthFactor(ctx.units.length), d};
        else if (d == expr::ANGLE) q = {q.value * expr::angleFactor(ctx.units.angle), d};
    };
    adopt(*a, b->dim), adopt(*b, a->dim);
    if (!(a->dim == b->dim))
        return withField(Error("EXPR_DIMENSION").with("expected", expr::dimToString(a->dim)).with("actual", expr::dimToString(b->dim)),
                         "to");
    if (!(a->value < b->value)) return withField(Error("REGEN_BAD_VALUE").with("name", std::string("to")).with("actual", b->value), "to");
    if (a->dim.dimensionless() && warnings) {
        auto radianLike = [](double v) {
            if (std::abs(v) < 1) return false;
            const double k = v / (PI / 2);
            return std::abs(k - std::round(k)) <= 1e-6 * std::abs(k);
        };
        if (radianLike(a->value) || radianLike(b->value))
            warnings->push_back(withField(
                Error("PARAM_LIMITS_RADIANS").with("from", a->value).with("to", b->value).with("unit", std::string(expr::angleUnitName(ctx.units.angle))),
                "from"));
    }
    return std::make_pair(*a, *b);
}

Result<approx::Curve3> byFormulas(const FormulaDef& f, const FormulaContext& ctx, std::vector<Error>* warnings) {
    const expr::Env env = envOf(ctx);
    double tol = approx::PARAM_CURVE_TOL;
    if (f.tolerance) {
        auto q = expr::evaluateField(*f.tolerance, expr::LENGTH, env, ctx.units);
        if (!q) return withField(q.error(), "tolerance");
        tol = q->value;
    }
    auto lim = limits(f, env, ctx, warnings);
    if (!lim) return lim.error();
    std::optional<expr::Ast> ast[2];
    const char* keys[2] = {"x", "y"};
    const std::string* texts[2] = {&f.x, &f.y};
    for (int i = 0; i < 2; ++i) {
        auto a = expr::parse(*texts[i]);
        if (!a) return withField(a.error(), keys[i]);
        ast[i] = *a;
    }
    const std::string param = f.param.empty() ? std::string("t") : f.param;
    const expr::Dim dim = lim->first.dim;
    const double unit = expr::lengthFactor(ctx.units.length);
    std::string failed;
    std::map<std::string, expr::Quantity> locals;
    auto fn = [&](double t) -> Result<Point3> {
        locals[param] = expr::Quantity{t, dim};
        double v[2] = {0, 0};
        for (int i = 0; i < 2; ++i) {
            auto q = expr::evaluateWithLocals(*ast[i], env, locals, ctx.units.angle);
            if (q && !(q->dim == expr::LENGTH) && !q->dim.dimensionless())
                q = Error("EXPR_DIMENSION").with("expected", expr::dimToString(expr::LENGTH)).with("actual", expr::dimToString(q->dim));
            if (!q) {
                failed = keys[i];
                return q.error();
            }
            v[i] = q->dim.dimensionless() ? q->value * unit : q->value;
        }
        return Point3(v[0], v[1], 0);
    };
    auto r = approx::approximateCurve(fn, lim->first.value, lim->second.value, tol);
    if (!r) {
        Error e = r.error();
        if (e.code == "PARAM_EVAL" && !failed.empty()) return withField(e, failed.c_str());
        if (e.code == "PARAM_BAD_TOLERANCE") return withField(e, "tolerance");
        return e;
    }
    return r;
}

Result<approx::Curve3> byPartCurve(const FormulaDef& f, const FormulaContext& ctx) {
    if (!ctx.partCurve) return Error("REGEN_INPUT_ERROR").with("curve", f.curve);
    auto w = ctx.partCurve(f.curve);
    if (!w) return Error("REGEN_INPUT_ERROR").with("curve", f.curve);
    const construe::Plane& fr = ctx.frame;
    approx::Curve3 out = *w;
    if (out.P.empty()) return Error("REGEN_INPUT_ERROR").with("curve", f.curve);
    const double h0 = (out.P.front() - fr.origin).dot(fr.normal);
    for (auto& p : out.P) {
        const Vec3 d = p - fr.origin;
        if (std::abs(d.dot(fr.normal) - h0) > FORMULA_CURVE_PLANE_TOL) return Error("SKETCH_CURVE_NOT_PLANAR").with("curve", f.curve);
        p = Point3(d.dot(fr.x), d.dot(fr.y), 0);
    }
    return out;
}

uint64_t idNumber(const std::string& id) {
    if (id.size() < 2 || id[0] != 'e') return 0;
    uint64_t n = 0;
    for (size_t i = 1; i < id.size(); ++i) {
        if (id[i] < '0' || id[i] > '9') return 0;
        n = n * 10 + uint64_t(id[i] - '0');
    }
    return n;
}

}

Result<approx::Curve3> formulaGeometry(const FormulaDef& f, const FormulaContext& ctx, std::vector<Error>* warnings) {
    auto r = f.curve.empty() ? byFormulas(f, ctx, warnings) : byPartCurve(f, ctx);
    if (!r || !f.transform) return r;
    const auto& m = *f.transform;
    for (auto& p : r->P) p = Point3(m[0] * p.x() + m[1] * p.y() + m[4], m[2] * p.x() + m[3] * p.y() + m[5], 0);
    return r;
}

std::array<double, 6> composeTransform(const std::array<double, 6>& after, const std::optional<std::array<double, 6>>& before) {
    if (!before) return after;
    const auto& a = after;
    const auto& b = *before;
    return {a[0] * b[0] + a[1] * b[2], a[0] * b[1] + a[1] * b[3], a[2] * b[0] + a[3] * b[2], a[2] * b[1] + a[3] * b[3],
            a[0] * b[4] + a[1] * b[5] + a[4], a[2] * b[4] + a[3] * b[5] + a[5]};
}

FormulaRefresh refreshFormulaCurves(SketchData& s, const FormulaContext& ctx) {
    FormulaRefresh out;
    if (!hasFormulaCurves(s)) return out;
    uint64_t top = 0;
    for (const auto& e : s.entities) top = std::max(top, idNumber(e.id));
    auto newId = [&]() -> std::string {
        if (ctx.newId) return ctx.newId();
        return "e" + std::to_string(++top);
    };
    std::set<std::string> removed;
    std::vector<Entity> added;
    std::map<std::string, Point2> at;
    for (auto& e : s.entities) {
        if (!isFormulaCurve(e)) continue;
        std::vector<Error> warnings;
        auto g = formulaGeometry(*e.formula, ctx, &warnings);
        for (auto& w : warnings) out.warnings.push_back(w.with("id", e.id));
        if (!g) {
            Error err = g.error();
            out.errors.push_back(err.withObject(e.id));
            continue;
        }
        std::vector<double> knots;
        std::vector<int> mults;
        for (double u : g->U)
            if (knots.empty() || u != knots.back()) knots.push_back(u), mults.push_back(1);
            else ++mults.back();
        const size_t n = g->P.size();
        std::vector<std::string> ids(n);
        const std::vector<std::string> old = e.poles;
        if (old.size() >= 2) ids.front() = old.front(), ids.back() = old.back();
        else ids.front() = newId(), ids.back() = newId();
        size_t reuse = 1;
        for (size_t i = 1; i + 1 < n; ++i) {
            if (reuse + 1 >= old.size()) {
                ids[i] = newId();
                continue;
            }
            const std::string& o = old[reuse++];
            if (!ctx.issued || ctx.issued(o)) ids[i] = o;
            else removed.insert(o), ids[i] = newId();
        }
        for (; reuse + 1 < old.size(); ++reuse) removed.insert(old[reuse]);
        if (ids != old || e.degree != g->p || e.knots != knots || e.mults != mults) out.changed = true;
        e.poles = ids;
        e.degree = g->p;
        e.knots = knots;
        e.mults = mults;
        e.weights.clear();
        e.periodic = false;
        for (size_t i = 0; i < n; ++i) at[ids[i]] = Point2(g->P[i].x(), g->P[i].y());
    }
    std::set<std::string> have;
    for (auto& p : s.entities) {
        if (p.type != EntityType::Point) continue;
        have.insert(p.id);
        auto it = at.find(p.id);
        if (it == at.end()) continue;
        if (p.x != it->second.x() || p.y != it->second.y()) out.changed = true;
        p.x = it->second.x(), p.y = it->second.y();
    }
    for (const auto& [id, q] : at) {
        if (have.count(id)) continue;
        Entity p;
        p.id = id;
        p.type = EntityType::Point;
        p.x = q.x(), p.y = q.y();
        added.push_back(p);
        out.changed = true;
    }
    if (!removed.empty()) {
        out.changed = true;
        s.entities.erase(std::remove_if(s.entities.begin(), s.entities.end(), [&](const Entity& x) { return removed.count(x.id) > 0; }),
                         s.entities.end());
        s.constraints.erase(std::remove_if(s.constraints.begin(), s.constraints.end(),
                                           [&](const Constraint& c) {
                                               return std::any_of(c.refs.begin(), c.refs.end(),
                                                                  [&](const std::string& r) { return removed.count(r) > 0; });
                                           }),
                            s.constraints.end());
    }
    s.entities.insert(s.entities.end(), added.begin(), added.end());
    for (auto& g : s.groups) {
        const size_t before = g.members.size();
        std::erase_if(g.members, [&](const GroupMember& m) { return removed.count(m.id) > 0; });
        std::set<std::string> member;
        for (const auto& m : g.members) member.insert(m.id);
        std::vector<GroupMember> more;
        for (const auto& m : g.members) {
            const Entity* c = s.findEntity(m.id);
            if (!c || !isFormulaCurve(*c)) continue;
            for (size_t i = 0; i < c->poles.size(); ++i)
                if (member.insert(c->poles[i]).second) more.push_back({m.role + "/pole" + std::to_string(i), c->poles[i]});
        }
        if (!more.empty() || g.members.size() != before) out.changed = true;
        g.members.insert(g.members.end(), more.begin(), more.end());
    }
    return out;
}

std::optional<construe::Plane> curvePlane(const approx::Curve3& c) { return pointsPlane(c.P, FORMULA_CURVE_PLANE_TOL); }

std::optional<construe::Plane> pointsPlane(const std::vector<Point3>& P, double tol) {
    if (P.size() < 3) return std::nullopt;
    Vec3 n = Vec3::Zero();
    Point3 mid = Point3::Zero();
    double extent = 0;
    for (size_t i = 0; i < P.size(); ++i) {
        const Point3& a = P[i];
        const Point3& b = P[(i + 1) % P.size()];
        n.x() += (a.y() - b.y()) * (a.z() + b.z());
        n.y() += (a.z() - b.z()) * (a.x() + b.x());
        n.z() += (a.x() - b.x()) * (a.y() + b.y());
        mid += a;
        extent = std::max(extent, (a - P.front()).norm());
    }
    mid /= double(P.size());
    if (!(extent > 0) || n.norm() <= 1e-12 * extent * extent) return std::nullopt;
    n.normalize();
    for (const auto& p : P)
        if (std::abs((p - mid).dot(n)) > tol) return std::nullopt;
    construe::Plane pl;
    pl.normal = n;
    pl.origin = Point3::Zero() + n * mid.dot(n);
    Vec3 x = std::abs(Vec3::UnitX().dot(n)) > 1 - FORMULA_CURVE_PARALLEL_TOL ? Vec3::UnitY() : Vec3::UnitX();
    x = (x - x.dot(n) * n).normalized();
    pl.x = x;
    pl.y = n.cross(x);
    return pl;
}

}
