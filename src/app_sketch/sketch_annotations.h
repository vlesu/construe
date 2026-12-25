// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/app_sketch_export.h"
#include "app_sketch/sketch_geometry.h"

#include <QColor>
#include <QLineF>
#include <QPainter>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

struct DimPrims {
    std::vector<QLineF> extension, dimension;
    std::vector<std::pair<QPointF, QPointF>> arrows;
};

CONSTRUE_APP_SKETCH_API std::array<int, 2> sketchAngleSigns(const Point2& d1, const Point2& d2, const std::optional<sketch::Branch>& branch,
                                    std::optional<double> value);
CONSTRUE_APP_SKETCH_API double clampIntoArc(double theta, double a0, double sweep);

class CONSTRUE_APP_SKETCH_API SketchAnnotations {
public:
    SketchAnnotations(SketchGeometry g, api::Session& session, std::function<bool(const std::string&)> isSelected, Hit hover,
                      bool glyphsShown, std::optional<std::pair<std::string, Point2>> labelOverride = std::nullopt);

    QString dimText(const sketch::Constraint& c) const;
    QString dimBaseText(const sketch::Constraint& c) const;
    std::optional<double> dimValue(const sketch::Constraint& c) const;
    std::optional<Json> dimTolerance(const sketch::Constraint& c) const;
    QString toleranceSuffix(const sketch::Constraint& c) const;
    QPointF labelPos(const sketch::Constraint& c) const;
    Point2 clampLabel(const sketch::Constraint& c, const Point2& at) const;
    std::optional<Point2> supplementaryLabel(const sketch::Constraint& c) const;
    std::optional<Point2> anchor(const sketch::Constraint& c) const;
    std::optional<QRectF> labelRect(const std::string& constraintId) const;
    std::vector<Glyph> glyphs() const;
    std::optional<QRectF> glyphRect(const std::string& constraintId) const;
    void setGlyphDrag(const std::string& constraintId, const Point2& offset);
    Point2 glyphOffsetOf(const sketch::Constraint& c) const;
    std::optional<DimPrims> dimensionPrims(const sketch::Constraint& c, const QPointF& label) const;
    bool drawDimensionGeometry(QPainter& p, const sketch::Constraint& c, const QPointF& label, const QColor& col) const;
    double dimensionLineDistance(const sketch::Constraint& c, const QPointF& s) const;

private:
    struct AngleFrame {
        Point2 O, d1, d2;
        std::array<int, 2> signs;
    };
    std::optional<AngleFrame> angleFrame(const sketch::Constraint& c) const;
    struct ArcFrame {
        Point2 center;
        double radius = 0, a0 = 0, sweep = 0;
        double r0 = -1, r1 = -1;
    };
    std::optional<std::pair<Point2, Point2>> curveDistancePoints(const sketch::Constraint& c) const;
    std::optional<ArcFrame> arcFrame(const sketch::Constraint& c) const;
    QPointF clampScreen(const sketch::Constraint& c, const QPointF& s) const;

    SketchGeometry g_;
    api::Session& session_;
    std::function<bool(const std::string&)> isSelected_;
    Hit hover_;
    bool glyphsShown_;
    std::optional<std::pair<std::string, Point2>> labelOverride_;
    std::optional<std::pair<std::string, Point2>> glyphDrag_;
};

}
