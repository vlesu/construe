// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/sketch_tolerance.h"

#include <algorithm>
#include <cmath>

namespace construe::drawing {

namespace {

std::optional<Point2> pointOf(const sketch::SketchData& sd, const std::string& id) {
    const sketch::Entity* e = sd.findEntity(id);
    if (!e || e->type != sketch::EntityType::Point) return std::nullopt;
    return Point2(e->x, e->y);
}

std::optional<double> segmentLength(const sketch::SketchData& sd, const std::string& id) {
    const sketch::Entity* e = sd.findEntity(id);
    if (!e || e->type != sketch::EntityType::Line) return std::nullopt;
    const auto a = pointOf(sd, e->p1), b = pointOf(sd, e->p2);
    if (!a || !b) return std::nullopt;
    return (*b - *a).norm();
}

}

std::optional<double> contract::angleSideLength(const sketch::SketchData& sd, const std::string& constraint) {
    const sketch::Constraint* c = sd.findConstraint(constraint);
    if (!c) return std::nullopt;
    std::optional<double> l;
    if (c->type == "angle" && c->refs.size() == 2) {
        const auto a = segmentLength(sd, c->refs[0]), b = segmentLength(sd, c->refs[1]);
        if (a && b) l = std::min(*a, *b);
    } else if (c->type == "arcAngle" && c->refs.size() == 1) {
        const sketch::Entity* e = sd.findEntity(c->refs[0]);
        if (e && e->type == sketch::EntityType::Arc) {
            const auto o = pointOf(sd, e->center), s = pointOf(sd, e->start);
            if (o && s) l = (*s - *o).norm();
        }
    }
    if (!l || !(*l > 0) || !std::isfinite(*l)) return std::nullopt;
    return l;
}

Result<pmi::Deviations> contract::sketchAngleDeviations(const Json& fit, const sketch::SketchData& sd, const std::string& constraint) {
    if (!pmi::angleClassFit(fit)) return Error("PMI_TOLERANCE_CLASS").with("name", std::string());
    const int n = fit["angleClass"].get<int>();
    const auto l = angleSideLength(sd, constraint);
    if (!l) return Error("PMI_TOLERANCE_UNDEFINED").with("name", "AT" + std::to_string(n));
    return pmi::angleClassDeviations(n, fit.value("angleLayout", std::string("symmetric")), *l);
}

}
