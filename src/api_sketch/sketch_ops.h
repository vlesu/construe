// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sketch/api_sketch_export.h"
#include "api_sketch/sketch_types.h"
#include "base_geom/spline.h"
#include "sketch/curves.h"
#include "sketch/groups.h"
#include "sketch/sketch.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::api::sketchops {

struct Batch {
    Json items = Json::array();
    std::map<std::string, std::string> roles;
};

CONSTRUE_API_SKETCH_API std::optional<Point2> circumcenter(const Point2& a, const Point2& b, const Point2& c);

CONSTRUE_API_SKETCH_API Batch rectangle(const Point2& a, const Point2& c);
CONSTRUE_API_SKETCH_API Batch centerRectangle(const Point2& center, const Point2& corner);
CONSTRUE_API_SKETCH_API std::optional<Batch> polygon(const Point2& center, const Point2& first, int n, bool inscribed);
CONSTRUE_API_SKETCH_API std::optional<Batch> ellipse(const Point2& c, const Point2& a, const Point2& b);
CONSTRUE_API_SKETCH_API std::optional<Batch> ellipseArc(const Point2& c, const Point2& a, const Point2& b, const Point2& s, const Point2& e);

CONSTRUE_API_SKETCH_API std::optional<Batch> splineByPoles(const std::vector<Point2>& poles, bool closed);
CONSTRUE_API_SKETCH_API std::optional<Batch> splineThrough(const std::vector<Point2>& points);
CONSTRUE_API_SKETCH_API std::optional<Batch> splineThroughClosed(const std::vector<Point2>& points);
CONSTRUE_API_SKETCH_API std::optional<Batch> circleThreePoints(const Point2& a, const Point2& b, const Point2& c);
CONSTRUE_API_SKETCH_API std::optional<Batch> arcThreePoints(const Point2& a, const Point2& b, const Point2& m);
CONSTRUE_API_SKETCH_API Batch arcCenterStartEnd(const Point2& center, const Point2& start, const Point2& end, bool ccw);
CONSTRUE_API_SKETCH_API std::optional<Batch> tangentArc(const Point2& p, const Point2& tangent, const Point2& end, const std::string& fromPoint,
                                const std::string& fromCurve);

enum class ConstraintOutcome {
    Items,
    PickEntities,
    AlreadyExists,
};
struct ConstraintPlan {
    ConstraintOutcome outcome = ConstraintOutcome::Items;
    Json items = Json::array();
};
CONSTRUE_API_SKETCH_API std::optional<std::vector<std::pair<std::string, std::vector<std::string>>>> eachWithFirst(const sketch::SketchData& d,
                                                                                          const std::string& type,
                                                                                          const std::vector<std::string>& ents);
CONSTRUE_API_SKETCH_API ConstraintPlan constraintsForSelection(const sketch::SketchData& d, const std::string& type, const std::vector<std::string>& selected,
                                      const expr::DocumentUnits& units = {});
CONSTRUE_API_SKETCH_API std::vector<std::string> textAsAnchor(const sketch::SketchData& d, const std::vector<std::string>& selected);
CONSTRUE_API_SKETCH_API std::vector<std::string> fixTargets(const sketch::SketchData& d, const std::vector<std::string>& selected);
CONSTRUE_API_SKETCH_API bool acceptsElement(const sketch::SketchData& d, sketch::SketchOp op, const std::string& id);
CONSTRUE_API_SKETCH_API std::optional<Batch> mirror(const sketch::SketchData& d, const std::vector<std::string>& selected, const std::string& axis,
                            const Point2& a, const Point2& b);
struct Motion {
    enum class Kind { Move, Rotate, Scale };
    Kind kind = Kind::Move;
    Point2 vector{0, 0};
    Point2 center{0, 0};
    double angle = 0;
    double factor = 1;
};
inline constexpr int SKETCH_TRANSFORM_MAX_COPIES = 1000;
CONSTRUE_API_SKETCH_API Point2 applyMotion(const Motion& m, const Point2& p);
CONSTRUE_API_SKETCH_API Motion repeatMotion(const Motion& m, int n);
struct TransformPlan {
    sketch::SketchData data;
    std::vector<std::string> created, removed;
    std::map<std::string, std::string> roles;
};
CONSTRUE_API_SKETCH_API Result<TransformPlan> transform(const sketch::SketchData& d, const std::vector<std::string>& selected, const Motion& m,
                                                    int copies, bool keepRelations, const std::function<std::string(bool constraint)>& newId);
struct CornerFind {
    std::string problem;
    int lines = 0;
    std::string p, q;
    std::string l1, l2;
    std::vector<std::string> cluster;
    std::set<std::string> splines;
};
CONSTRUE_API_SKETCH_API CornerFind findCorner(const sketch::SketchData& d, const std::string& point);
CONSTRUE_API_SKETCH_API std::optional<double> neighborFilletRadius(const sketch::SketchData& d, const sketch::SolvedState& st, const std::string& point);

struct EqualMatch {
    std::string id;
    double value = 0;
};
CONSTRUE_API_SKETCH_API std::optional<EqualMatch> equalTarget(const sketch::SketchData& d, const sketch::SolvedState& st, bool radius, double value, double absTol,
                                      const std::set<std::string>& exclude = {}, const std::optional<Point2>& dir = std::nullopt,
                                      double dirTolRad = 0);
CONSTRUE_API_SKETCH_API std::string tangentAtJoin(const sketch::SketchData& d, const sketch::SolvedState& st, const std::string& point, const Point2& dir,
                          double tolRad);

CONSTRUE_API_SKETCH_API std::vector<std::string> contourOf(const sketch::SketchData& d, const std::string& curve);
CONSTRUE_API_SKETCH_API bool derivedOffsetDimension(const sketch::SketchData& d, const std::string& constraintId);
CONSTRUE_API_SKETCH_API int offsetSign(const sketch::SketchData& d, const std::vector<std::string>& sources, const std::string& curve, int side);

CONSTRUE_API_SKETCH_API bool diametralApplicable(const sketch::SketchData& d, const sketch::Constraint& c);
CONSTRUE_API_SKETCH_API std::set<std::string> ownedPoints(const sketch::SketchData& d);
CONSTRUE_API_SKETCH_API std::vector<std::string> curvePoints(const sketch::Entity& e);
struct DragTargets {
    std::vector<std::pair<std::string, Point2>> points;
    Point2 grab = Point2::Zero();
    bool radius = false;
};
CONSTRUE_API_SKETCH_API std::optional<DragTargets> dragTargets(const sketch::SketchData& d, const sketch::SolvedState& state, const std::string& entity,
                                       const Point2& grab);
struct DiametralAxis {
    Point2 p, dir;
};
inline constexpr double DIAMETRAL_AXIS_TOL = 1e-6;
CONSTRUE_API_SKETCH_API std::optional<int> diametralAxisRef(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c,
                                    const std::vector<DiametralAxis>& revolveAxes = {});
inline bool diametralAxisAtPoint(const sketch::SketchData& d, const sketch::Constraint& c, const sketch::SolvedState* st = nullptr) {
    return sketch::diametralAxisAtPoint(d, c, st);
}
CONSTRUE_API_SKETCH_API bool diametralApplicable(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c,
                         const std::vector<DiametralAxis>& revolveAxes = {});

CONSTRUE_API_SKETCH_API std::vector<std::string> applicableConstraints(const sketch::SketchData& d, const std::vector<std::string>& selected);

using PointPos = std::function<Point2(const std::string&)>;
CONSTRUE_API_SKETCH_API std::optional<std::string> dimensionKind(const sketch::SketchData& d, const PointPos& pos, const std::vector<std::string>& ids,
                                         const Point2& at, const std::function<Point2(const Point2&)>& view,
                                         double parallelTolDeg);
struct DimensionPlan {
    std::vector<std::string> refs;
    double value = 0;
    bool angle = false;
    bool number = false;
    std::string arc;
    int side = 0;
    bool reference = false;
};
CONSTRUE_API_SKETCH_API std::optional<DimensionPlan> dimensionFor(const sketch::SketchData& d, const PointPos& pos, const std::map<std::string, double>& radii,
                                          const std::vector<std::string>& ids, const std::string& kind,
                                          const std::optional<Point2>& at = std::nullopt);

CONSTRUE_API_SKETCH_API Json dimensionValueChanges(const sketch::Constraint& c, double current, const std::string& text, double entered);

struct AngleSector {
    std::array<int, 2> drawn{1, 1};
    double angle = 0, a0 = 0, phi = 0;
};
CONSTRUE_API_SKETCH_API AngleSector angleSector(const Point2& d1, const Point2& d2, double angle, const std::array<int, 2>& signs, bool supplementary = false);

CONSTRUE_API_SKETCH_API Json supplementaryAngleChanges(const sketch::Constraint& c, int sign, bool supplementary, const std::string& plainValue,
                               const std::optional<std::array<double, 2>>& labelOffset);

struct DimFootprint {
    Point2 lo, hi;
    std::vector<std::pair<Point2, Point2>> dimension, extension;
};
CONSTRUE_API_SKETCH_API std::optional<Point2> dimensionAnchor(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c);
CONSTRUE_API_SKETCH_API std::optional<Point2> dimensionLabelPoint(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c);
CONSTRUE_API_SKETCH_API std::optional<std::array<double, 2>> labelOffsetFor(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c,
                                                    const Point2& label);
CONSTRUE_API_SKETCH_API FullyDefineLayout resolvedLayout(const sketch::SketchData& d, const sketch::SolvedState& st, const FullyDefineLayout& m);
CONSTRUE_API_SKETCH_API std::optional<DimFootprint> dimensionFootprint(const sketch::SketchData& d, const sketch::SolvedState& st, const sketch::Constraint& c,
                                               const Point2& label, const FullyDefineLayout& m);
CONSTRUE_API_SKETCH_API std::vector<std::pair<Point2, Point2>> geometrySegments(const sketch::SketchData& d, const sketch::SolvedState& st);
CONSTRUE_API_SKETCH_API void addWeakBaseEntities(sketch::SketchData& d, const SketchState& st);
CONSTRUE_API_SKETCH_API std::vector<Point2> layoutDimensionLabels(const sketch::SketchData& d, const sketch::SolvedState& st,
                                          const std::vector<sketch::Constraint>& added, const FullyDefineLayout& m);

CONSTRUE_API_SKETCH_API Result<std::vector<sketch::GroupItem>> groupItems(const sketch::SketchData& d, const std::string& type,
                                                  const std::vector<std::string>& sources, const Json& params,
                                                  const expr::DocumentUnits& units, const expr::Env& env = {});
CONSTRUE_API_SKETCH_API Json groupAddItems(const std::vector<sketch::GroupItem>& items, std::map<std::string, std::string>* byRole = nullptr);
CONSTRUE_API_SKETCH_API std::optional<std::pair<Point2, Point2>> patternAxis(const sketch::SketchData& d, const std::string& id);

CONSTRUE_API_SKETCH_API std::optional<sketch::ElementGeometry> elementGeometry(const sketch::SketchData& d, const std::string& id);
CONSTRUE_API_SKETCH_API std::vector<std::string> curveEnds(const sketch::Entity& e);
CONSTRUE_API_SKETCH_API std::optional<Point2> tangentAtEnd(const sketch::SketchData& d, const sketch::Entity& e, const std::string& end,
                                   const sketch::SolvedState* st);
CONSTRUE_API_SKETCH_API bool isAxisProjection(const sketch::Entity& e);
CONSTRUE_API_SKETCH_API std::vector<Point2> projectionPoints(const sketch::Projection& p, int steps);
CONSTRUE_API_SKETCH_API std::vector<Point2> curveIntersections(const sketch::SketchData& d, const sketch::SolvedState& st, const std::string& a,
                                       const std::string& b);

}
