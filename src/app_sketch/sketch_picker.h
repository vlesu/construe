// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/app_sketch_export.h"
#include "app_sketch/sketch_annotations.h"
#include "app_sketch/sketch_geometry.h"
#include "app_view/view.h"
#include "api/geometry_types.h"
#include "sketch/data.h"
#include "regen/part_model.h"

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::app {

CONSTRUE_APP_SKETCH_API std::optional<Point2> curveAxisPoint(const SketchGeometry& g, const std::string& curve, int axis, double value, const Point2& near);

CONSTRUE_APP_SKETCH_API bool alignMidAllowed(const Point2& a, const Point2& b);

CONSTRUE_APP_SKETCH_API std::optional<Point2> curveMidpoint(const SketchGeometry& g, const std::string& curve);

struct DragSnapPoint {
    std::string id;
    Point2 start = Point2::Zero();
};
struct DragSnap {
    Snap snap;
    std::string point;
    Point2 target = Point2::Zero();
};
CONSTRUE_APP_SKETCH_API DragSnap dragSnapAt(const SketchGeometry& g, const std::vector<DragSnapPoint>& points, const Point2& grab, const Point2& cursor,
                    const std::function<Snap(const QPointF&)>& snapAtScreen);
CONSTRUE_APP_SKETCH_API std::set<std::string> dragSnapExclude(const sketch::SketchData& d, const std::vector<std::string>& points);

CONSTRUE_APP_SKETCH_API Snap snapAt(const SketchGeometry& g, const std::vector<DrawBody>& bodies, const QPointF& screen, bool suppress,
            const std::set<std::string>& exclude = {}, const std::vector<DrawBody>* extra = nullptr,
            SelectionFilter filter = SelectionFilter::All, const std::set<std::string>& dismissed = {});
CONSTRUE_APP_SKETCH_API std::vector<DrawBody> bodyTargetsBodies(const std::vector<regen::BodyTarget>& targets, const Plane& frame);
CONSTRUE_APP_SKETCH_API Hit hitAt(const SketchGeometry& g, const SketchAnnotations& a, const QPointF& screen);
CONSTRUE_APP_SKETCH_API std::vector<Hit> hitsAt(const SketchGeometry& g, const SketchAnnotations& a, const QPointF& screen);
struct ToolTarget {
    Hit hit;
    PickTarget view;
};
struct TargetSpec {
    bool points = true;
    bool curves = true;
    bool linesOnly = false;
    bool curveCenters = false;
    bool labels = true;
    bool bodyEdges = true;
    bool bodyVertices = true;
    bool refAxes = true;
    bool sketchAxes = true;
    bool dimension = false;
    SelectionFilter filter = SelectionFilter::All;
};
struct ToolTargetSources {
    std::function<Hit()> sketch;
    std::function<const sketch::Entity*(const std::string&)> entity;
    std::function<PickTarget()> view;
    std::function<std::optional<std::pair<std::string, bool>>()> body;
    std::function<std::string()> refAxis;
    std::function<std::string()> axis;
    std::function<bool(const std::string&)> straight;
};
CONSTRUE_APP_SKETCH_API ToolTarget toolTargetAt(const TargetSpec& spec, const std::vector<std::string>& picked, const ToolTargetSources& src);
CONSTRUE_APP_SKETCH_API ToolTarget toolTargetAt(bool dimension, const std::vector<std::string>& picked, const ToolTargetSources& src);
CONSTRUE_APP_SKETCH_API std::string toolTargetId(const ToolTarget& t);
CONSTRUE_APP_SKETCH_API std::optional<QPointF> screenPosOfEntity(const SketchGeometry& g, const SketchAnnotations& a, const std::string& id);

}
