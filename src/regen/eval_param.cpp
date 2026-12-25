// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "regen/resolve_axis.h"

#include "base_geom/approx.h"
#include "base_geom/constants.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_topology.h"
#include "kernel/solid_spec.h"
#include "regen/regen.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen::detail {

namespace {

std::optional<Plane> paramFrame(Ctx& c, const PartState& in, const Json& d) {
    if (!d.contains("csys")) {
        Plane w;
        w.origin = Point3::Zero(), w.x = Vec3::UnitX(), w.y = Vec3::UnitY(), w.normal = Vec3::UnitZ();
        return w;
    }
    const std::string id = d["csys"].get<std::string>();
    auto it = in.csys.find(id);
    if (it == in.csys.end()) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", id), "/csys");
        return std::nullopt;
    }
    return it->second;
}

Point3 toWorld(const Plane& fr, const Point3& q) { return fr.origin + q.x() * fr.x + q.y() * fr.y + q.z() * fr.normal; }

std::optional<double> tolerance(Ctx& c, const Json& d) {
    if (!d.contains("tolerance")) return approx::PARAM_CURVE_TOL;
    return c.field(d["tolerance"].get<std::string>(), expr::LENGTH, "/tolerance");
}

struct Limits {
    expr::Quantity from, to;
};
std::optional<Limits> limits(Ctx& c, const Json& d, const char* fromKey, const char* toKey) {
    auto evalAny = [&](const char* key) -> std::optional<expr::Quantity> {
        auto q = expr::evaluateField(d[key].get<std::string>(), std::nullopt, c.vars.env(), c.units);
        if (!q) {
            c.error(q.error(), std::string("/") + key);
            return std::nullopt;
        }
        return *q;
    };
    auto a = evalAny(fromKey), b = evalAny(toKey);
    if (!a || !b) return std::nullopt;
    auto adopt = [&](expr::Quantity& q, const expr::Dim& d) {
        if (!q.dim.dimensionless()) return;
        if (d == expr::LENGTH) q = {q.value * expr::lengthFactor(c.units.length), d};
        else if (d == expr::ANGLE) q = {q.value * expr::angleFactor(c.units.angle), d};
    };
    adopt(*a, b->dim), adopt(*b, a->dim);
    if (!(a->dim == b->dim)) {
        c.error(Error("EXPR_DIMENSION").with("expected", expr::dimToString(a->dim)).with("actual", expr::dimToString(b->dim)),
                std::string("/") + toKey);
        return std::nullopt;
    }
    if (!(a->value < b->value)) {
        c.badValue(toKey, b->value, std::string("/") + toKey);
        return std::nullopt;
    }
    if (a->dim.dimensionless()) {
        auto radianLike = [](double v) {
            if (std::abs(v) < 1) return false;
            const double k = v / (PI / 2);
            return std::abs(k - std::round(k)) <= 1e-6 * std::abs(k);
        };
        if (radianLike(a->value) || radianLike(b->value))
            c.warning(Error("PARAM_LIMITS_RADIANS").with("from", a->value).with("to", b->value).with("unit", std::string(expr::angleUnitName(c.units.angle))),
                      std::string("/") + fromKey);
    }
    return Limits{*a, *b};
}

struct Formulas {
    std::optional<expr::Ast> ast[3];
};
std::optional<Formulas> formulas(Ctx& c, const Json& d) {
    Formulas f;
    bool ok = true;
    const char* keys[3] = {"x", "y", "z"};
    for (int i = 0; i < 3; ++i) {
        if (!d.contains(keys[i])) continue;
        auto a = expr::parse(d[keys[i]].get<std::string>());
        if (!a) {
            c.error(a.error(), std::string("/") + keys[i]);
            ok = false;
            continue;
        }
        f.ast[i] = *a;
    }
    if (!ok) return std::nullopt;
    return f;
}

Result<Point3> formulaPoint(const Ctx& c, const Formulas& f, const std::map<std::string, expr::Quantity>& locals, const Plane& fr,
                            std::string& failed) {
    static const char* keys[3] = {"x", "y", "z"};
    const double unit = expr::lengthFactor(c.units.length);
    double v[3] = {0, 0, 0};
    for (int i = 0; i < 3; ++i) {
        if (!f.ast[i]) continue;
        auto q = expr::evaluateWithLocals(*f.ast[i], c.vars.env(), locals, c.units.angle);
        if (q && !(q->dim == expr::LENGTH) && !q->dim.dimensionless())
            q = Error("EXPR_DIMENSION").with("expected", expr::dimToString(expr::LENGTH)).with("actual", expr::dimToString(q->dim));
        if (!q) {
            failed = keys[i];
            return q.error();
        }
        v[i] = q->dim.dimensionless() ? q->value * unit : q->value;
    }
    return toWorld(fr, Point3(v[0], v[1], v[2]));
}

void approxError(Ctx& c, const Error& e, const std::string& failed) {
    if (e.code == "PARAM_EVAL" && !failed.empty()) return c.error(e, "/" + failed);
    if (e.code == "PARAM_BAD_TOLERANCE") return c.error(e, "/tolerance");
    c.error(e);
}

Point3 tablePoint(const Json& p) { return Point3(p[0].get<double>(), p[1].get<double>(), p[2].get<double>()); }

bool evalCurve(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f, const Plane& fr) {
    (void)in;
    const Json& d = f.refGeom()->def();
    const auto tol = tolerance(c, d);
    if (!tol) return false;
    if (d.value("mode", std::string()) == "table") {
        const Json& t = d["table"];
        std::vector<Point3> pts;
        for (const auto& p : t["points"]) pts.push_back(toWorld(fr, tablePoint(p)));
        if (pts.size() > size_t(approx::PARAM_TABLE_MAX_POINTS)) {
            c.error(Error("PARAM_TABLE_TOO_MANY"), "/table/points");
            return false;
        }
        std::vector<double> params;
        if (t.contains("params"))
            for (const auto& x : t["params"]) params.push_back(x.get<double>());
        auto r = t.value("fit", std::string("interpolate")) == "smooth" ? approx::smoothPoints(pts, *tol) : approx::interpolatePoints(pts, params);
        if (!r) {
            const Error& e = r.error();
            if (e.code == "PARAM_TABLE_DUPLICATE" && e.numberParam("index"))
                c.error(e, "/table/points/" + std::to_string(int(*e.numberParam("index"))));
            else if (e.code == "PARAM_BAD_TOLERANCE")
                c.error(e, "/tolerance");
            else
                c.error(e, "/table");
            return false;
        }
        double len = 0;
        for (size_t i = 1; i < pts.size(); ++i) len += (pts[i] - pts[i - 1]).norm();
        if (len < approx::PARAM_CURVE_MIN_LENGTH) {
            c.error(Error("PARAM_CURVE_DEGENERATE"));
            return false;
        }
        st.curves[f.id()] = std::move(*r);
        return true;
    }
    const auto lim = limits(c, d, "from", "to");
    const auto fs = formulas(c, d);
    if (!lim || !fs) return false;
    const std::string param = d.value("param", std::string("t"));
    const expr::Dim dim = lim->from.dim;
    std::string failed;
    std::map<std::string, expr::Quantity> locals;
    auto fn = [&](double t) -> Result<Point3> {
        locals[param] = expr::Quantity{t, dim};
        return formulaPoint(c, *fs, locals, fr, failed);
    };
    auto r = approx::approximateCurve(fn, lim->from.value, lim->to.value, *tol);
    if (!r) {
        approxError(c, r.error(), failed);
        return false;
    }
    st.curves[f.id()] = std::move(*r);
    return true;
}

bool evalSurface(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f, const Plane& fr) {
    (void)in;
    const Json& d = f.refGeom()->def();
    if (d.value("mode", std::string()) == "table") {
        std::vector<std::vector<Point3>> rows;
        for (const auto& row : d["table"]["rows"]) {
            rows.emplace_back();
            for (const auto& p : row) rows.back().push_back(toWorld(fr, tablePoint(p)));
        }
        const bool smooth = d["table"].value("fit", std::string("interpolate")) == "smooth";
        std::optional<double> tol;
        if (smooth && !(tol = tolerance(c, d))) return false;
        auto r = smooth ? approx::smoothGrid(rows, *tol) : approx::interpolateGrid(rows);
        if (!r) {
            const Error& e = r.error();
            if (e.code == "PARAM_BAD_TOLERANCE")
                c.error(e, "/tolerance");
            else if (e.code == "PARAM_TABLE_DUPLICATE" && e.numberParam("row"))
                c.error(e, "/table/rows/" + std::to_string(int(*e.numberParam("row"))));
            else if (e.code == "PARAM_TABLE_DUPLICATE" && e.numberParam("index"))
                c.error(e, "/table/rows/0/" + std::to_string(int(*e.numberParam("index"))));
            else
                c.error(e, "/table");
            return false;
        }
        st.surfaces[f.id()] = std::move(*r);
        return true;
    }
    const auto tol = tolerance(c, d);
    const auto lu = limits(c, d, "uFrom", "uTo");
    const auto lv = limits(c, d, "vFrom", "vTo");
    const auto fs = formulas(c, d);
    if (!tol || !lu || !lv || !fs) return false;
    const std::string pu = d.value("paramU", std::string("u")), pv = d.value("paramV", std::string("v"));
    std::string failed;
    std::map<std::string, expr::Quantity> locals;
    auto fn = [&](double u, double v) -> Result<Point3> {
        locals[pu] = expr::Quantity{u, lu->from.dim};
        locals[pv] = expr::Quantity{v, lv->from.dim};
        return formulaPoint(c, *fs, locals, fr, failed);
    };
    auto r = approx::approximateSurface(fn, lu->from.value, lu->to.value, lv->from.value, lv->to.value, *tol);
    if (!r) {
        approxError(c, r.error(), failed);
        return false;
    }
    st.surfaces[f.id()] = std::move(*r);
    return true;
}

}

CurveFn paramCurveFn(const approx::Curve3& curve) {
    CurveFn f;
    f.s0 = curve.t0(), f.s1 = curve.t1();
    f.eval = [curve](double s, Point3& p, Vec3& d1, Vec3& d2) {
        const double span = curve.t1() - curve.t0();
        p = approx::eval(curve, s);
        auto diff = [&](double h, Vec3& a, Vec3& b) {
            const double m = std::clamp(s, curve.t0() + h, curve.t1() - h);
            const Point3 lo = approx::eval(curve, m - h), mid = approx::eval(curve, m), hi = approx::eval(curve, m + h);
            a = (hi - lo) / (2 * h), b = (hi - 2 * mid + lo) / (h * h);
        };
        Vec3 unused;
        diff(1e-6 * span, d1, unused);
        diff(1e-4 * span, unused, d2);
        return true;
    };
    return f;
}

std::optional<CurveFn> paramCurveRef(Ctx& c, const PartState& in, const std::string& id, const std::string& sub) {
    auto it = in.curves.find(id);
    if (it == in.curves.end()) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", id), sub);
        return std::nullopt;
    }
    return paramCurveFn(it->second);
}

}

namespace construe::regen {

bool surfaceClosesVolume(const approx::Surface3& s) {
    auto collapsed = [&](bool alongU, int k) {
        const int n = alongU ? s.nv : s.nu;
        const Point3& p0 = alongU ? s.pole(k, 0) : s.pole(0, k);
        for (int m = 1; m < n; ++m)
            if (((alongU ? s.pole(k, m) : s.pole(m, k)) - p0).norm() > REF_ON_CURVE_TOL) return false;
        return true;
    };
    if (s.closedU && s.closedV) return true;
    if (s.closedU && collapsed(false, 0) && collapsed(false, s.nv - 1)) return true;
    if (s.closedV && collapsed(true, 0) && collapsed(true, s.nu - 1)) return true;
    return false;
}

}

namespace construe::regen::detail {

EvalPtr evalSolidFromSurface(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const std::string id = d.value("surface", std::string()), operation = d.value("operation", std::string("add"));
    ToolBuild tool;
    auto it = input->surfaces.find(id);
    if (it == input->surfaces.end()) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", id), "/surface");
    } else if (!surfaceClosesVolume(it->second)) {
        c.error(refGeometry("surface", "surface not closed"), "/surface");
    } else {
        const approx::Surface3& s = it->second;
        kernel::BSplineSurfaceSpec spec{s.pu, s.pv, s.nu, s.nv, s.Uu, s.Uv, s.P};
        auto r = kernel::build(c.k).solidFromSurface(spec, c.cancel);
        if (!r) {
            c.kernelError(r.error());
        } else {
            tool.shape = *r;
            tool.bases.assign(size_t(kernel::topology(c.k).counts(*r).faces), c.f.id() + ".surface");
            tool.ok = true;
        }
    }
    return commitTool(c, input, st, operation, tool, cancelledOut);
}

bool evalParamGeometry(Ctx& c, const PartState& in, PartState& st, const doc::Feature& f) {
    const auto fr = paramFrame(c, in, f.refGeom()->def());
    if (!fr) return false;
    if (f.type() == doc::FeatureType::ParamSurface) return evalSurface(c, in, st, f, *fr);
    return evalCurve(c, in, st, f, *fr);
}

}
