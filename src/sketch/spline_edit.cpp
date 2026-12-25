// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/spline_edit.h"

#include "base_geom/spline.h"
#include "sketch/sketch.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace construe::sketch {

namespace {

Error editError(const std::string& id, const std::string& detail) {
    return Error("SKETCH_SPLINE_EDIT").withObject(id).with("detail", detail);
}

}

Result<SplineEditOutcome> editSpline(const SketchData& s, const std::string& id, const SplineEditOp& op,
                                     const std::function<std::string(bool entity)>& allocate) {
    const Entity* e = s.findEntity(id);
    if (!e || !isSplineType(e->type)) return Error("SKETCH_BAD_REFS").withObject(id).with("detail", std::string("splineEdit"));
    const spline::Curve c = splineCurve(*e, {}, &s);
    const int n = static_cast<int>(e->poles.size());
    spline::Edit ed;
    int deleted = -1;
    switch (op.kind) {
        case SplineEditOp::Kind::InsertPole: ed = spline::insertPole(c, spline::closestParam(spline::expand(c), op.at)); break;
        case SplineEditOp::Kind::DeletePole: {
            const auto it = std::find(e->poles.begin(), e->poles.end(), op.pole);
            if (it == e->poles.end()) return Error("SKETCH_BAD_REFS").withObject(op.pole).with("detail", std::string("splineEdit"));
            deleted = static_cast<int>(it - e->poles.begin());
            ed = spline::deletePole(c, deleted);
            break;
        }
        case SplineEditOp::Kind::SetDegree:
            if (op.degree == c.degree) return editError(id, "degree");
            ed = spline::setDegree(c, op.degree);
            break;
    }
    if (!ed.error.empty()) return editError(id, ed.error);
    const auto& R = ed.curve.poles;
    const int m = static_cast<int>(R.size());
    std::vector<int> from(m, -1);
    if (op.kind == SplineEditOp::Kind::InsertPole && m == n + 1) {
        int bestJ = 0;
        double best = std::numeric_limits<double>::infinity();
        for (int j = 0; j < m; ++j) {
            double sum = 0;
            for (int k = 0, i = 0; k < m; ++k)
                if (k != j) sum += (R[k] - c.poles[i++]).squaredNorm();
            if (sum < best) best = sum, bestJ = j;
        }
        for (int k = 0, i = 0; k < m; ++k)
            if (k != bestJ) from[k] = i++;
    } else if (op.kind == SplineEditOp::Kind::DeletePole && m == n - 1) {
        for (int k = 0, i = 0; k < m; ++k, ++i) {
            if (i == deleted) ++i;
            from[k] = i;
        }
    } else {
        const bool open = !ed.curve.periodic;
        const int lo = open ? 1 : 0;
        if (open) from[0] = 0, from[m - 1] = n - 1;
        for (int k = lo, i = lo; k < (open ? m - 1 : m) && i < (open ? n - 1 : n); ++k, ++i) from[k] = i;
    }
    SplineEditOutcome out;
    out.deviation = ed.deviation;
    SketchData r = s;
    std::vector<std::string> newPoles(m);
    std::set<std::string> kept, moved;
    std::vector<Entity> added;
    for (int k = 0; k < m; ++k) {
        if (from[k] >= 0) {
            newPoles[k] = e->poles[from[k]];
            kept.insert(newPoles[k]);
            if ((R[k] - c.poles[from[k]]).norm() > SPLINE_EDIT_TOL) moved.insert(newPoles[k]);
            continue;
        }
        Entity p;
        p.id = allocate(true);
        p.type = EntityType::Point;
        p.x = R[k].x(), p.y = R[k].y();
        p.construction = e->construction;
        newPoles[k] = p.id;
        out.created.push_back(p.id);
        added.push_back(p);
    }
    std::set<std::string> gone;
    for (const auto& q : e->poles)
        if (!kept.count(q)) gone.insert(q);
    const std::vector<double> oldW = c.weights.empty() ? std::vector<double>(n, 1.0) : c.weights;
    const std::vector<double> newW = ed.curve.weights.empty() ? std::vector<double>(m, 1.0) : ed.curve.weights;
    std::set<std::string> reweighted;
    for (int k = 0; k < m; ++k)
        if (from[k] >= 0 && std::abs(newW[k] - oldW[from[k]]) > 1e-12) reweighted.insert(newPoles[k]);
    std::vector<Entity> ents;
    for (const auto& x : r.entities) {
        if (gone.count(x.id)) continue;
        if (x.id == id) {
            for (const auto& p : added) ents.push_back(p);
            Entity sp = x;
            sp.type = EntityType::BSpline;
            sp.poles = newPoles;
            sp.degree = ed.curve.degree;
            sp.knots = ed.curve.knots;
            sp.mults = ed.curve.mults;
            sp.weights = ed.curve.weights;
            sp.periodic = ed.curve.periodic;
            ents.push_back(sp);
            continue;
        }
        Entity y = x;
        if (kept.count(x.id)) {
            const int k = static_cast<int>(std::find(newPoles.begin(), newPoles.end(), x.id) - newPoles.begin());
            y.x = R[k].x(), y.y = R[k].y();
        }
        ents.push_back(y);
    }
    r.entities = std::move(ents);
    std::vector<Constraint> cons;
    for (const auto& k : r.constraints) {
        bool drop = false;
        for (const auto& ref : k.refs) drop = drop || gone.count(ref) || moved.count(ref) || (k.type == "weight" && reweighted.count(ref));
        if (drop) out.removedConstraints.push_back(k.id);
        else cons.push_back(k);
    }
    r.constraints = std::move(cons);
    std::sort(out.removedConstraints.begin(), out.removedConstraints.end());
    out.sketch = std::move(r);
    return out;
}

}
