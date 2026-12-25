// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/app_sketch_export.h"
#include "app_sketch/curves.h"
#include "app_view/camera.h"
#include "api_sketch/sketch_types.h"
#include "sketch/data.h"
#include "base_geom/math.h"
#include "app_view/view.h"

#include <QLineF>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

struct Snap {
    enum class Kind { None, Point, Midpoint, Curve, Center, Intersection };
    Kind kind = Kind::None;
    std::string target;
    std::string source;
    std::string target2, source2;
    Point2 at = Point2::Zero();
    std::optional<Point2> alignX, alignY;
    std::string alignXId, alignYId;
    std::string alignXSource, alignYSource;
    std::string extLine;
};

CONSTRUE_APP_SKETCH_API void appendSnapConstraints(Json& items, const std::string& tempId, const Snap& snap,
                           const std::function<std::string(Json&, const std::string&)>& projectionFor);

CONSTRUE_APP_SKETCH_API Snap arcThroughPointSnap(const Snap& sn, const Point2& cursor);

CONSTRUE_APP_SKETCH_API std::string snapTargetKey(const std::string& id, const std::string& source);
CONSTRUE_APP_SKETCH_API std::vector<std::string> snapHintKeys(const Snap& sn);

CONSTRUE_APP_SKETCH_API Snap gridSnap(const Snap& sn, double step);
CONSTRUE_APP_SKETCH_API int gridStride(double stepPx);

struct Hit {
    enum class Kind { None, Label, Point, Curve };
    Kind kind = Kind::None;
    std::string id;
    bool operator==(const Hit&) const = default;
};

struct Glyph {
    std::string constraint;
    QRectF rect;
    QString symbol;
    std::optional<QLineF> leader;
};

class CONSTRUE_APP_SKETCH_API SketchGeometry {
public:
    SketchGeometry(const sketch::SketchData* data, const api::SketchState* base, const api::SketchState* active, const Camera& camera);

    bool valid() const;
    const sketch::SketchData* data() const;
    const api::SketchState& base() const;
    const api::SketchState& active() const;

    Point2 pointPos(const std::string& id) const;
    double radius(const sketch::Entity& e) const;
    std::optional<std::pair<Point2, Point2>> lineEnds(const std::string& id) const;
    std::optional<std::pair<Point2, double>> circleOf(const std::string& id) const;
    std::optional<std::pair<Point2, sketch::SolvedState::EllipseShape>> ellipseOf(const std::string& id) const;
    std::vector<Point2> ellipseEntityPolyline(const sketch::Entity& e, int n) const;
    std::vector<Point2> splineEntityPolyline(const sketch::Entity& e) const;
    const sketch::Projection* curvedProjection(const std::string& id) const;
    QPointF toScreen(const Point2& local) const;
    std::optional<Point2> toLocal(const QPointF& screen) const;

    std::vector<QPointF> projectedScreen(const std::string& id) const;
    double distToEntity(const sketch::Entity& e, const QPointF& s) const;
    std::vector<Point2> screenPolyline(const sketch::Entity& e) const;
    std::string trimCurveAt(const QPointF& screen) const;

private:
    const sketch::SketchData* data_;
    const api::SketchState* base_;
    const api::SketchState* active_;
    const Camera& camera_;
};

CONSTRUE_APP_SKETCH_API double segDist(const QPointF& p, const QPointF& a, const QPointF& b);

CONSTRUE_APP_SKETCH_API double ellipseParam(const Point2& c, const sketch::SolvedState::EllipseShape& sh, const Point2& p);
CONSTRUE_APP_SKETCH_API Point2 ellipsePoint(const Point2& c, const sketch::SolvedState::EllipseShape& sh, double t);

CONSTRUE_APP_SKETCH_API std::vector<std::string> massSelectable(const sketch::SketchData& d);

CONSTRUE_APP_SKETCH_API void markNewConstruction(Json& items, bool curves, bool texts);

CONSTRUE_APP_SKETCH_API std::vector<std::string> addDimensionPick(std::vector<std::string> picks, const std::string& pick);
CONSTRUE_APP_SKETCH_API bool dimensionPlaceable(const sketch::SketchData& d, const std::vector<std::string>& picks);

}
