// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"
#include "app_widgets/display_style.h"
#include "app_widgets/pick_target.h"
#include "base_ids/ids.h"
#include "io_mesh/body_mesh.h"
#include "kernel/history.h"
#include "kernel/operation_params.h"
#include "api/geometry_types.h"

#include <QColor>
#include <QMatrix4x4>
#include <QString>
#include <QVector3D>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace construe::appearance {
struct Looks;
}

namespace construe::app {

struct DrawBody {
    std::string key;
    exchange::BodyMesh mesh;
    QColor color;
    float alpha = 1.0f;
    bool pickable = true;
    std::optional<QColor> edgeColor;
    std::map<std::string, QColor> faceColors;
    std::optional<PickTarget> pickAs;
    bool pickFaces = false;
    double diag = 0;
    std::string meshKey;
    std::shared_ptr<const exchange::BodyMesh> local;
    QMatrix4x4 model;
    std::shared_ptr<const appearance::Looks> looks;
    int look = -1;
    std::vector<size_t> hatchFaces;
};

struct DrawPlane {
    std::string id;
    QString label;
    Plane frame;
    QVector3D center;
};

struct DrawAxis {
    std::string id;
    QString label;
    QVector3D point, dir;
};

struct DrawCsys {
    std::string id;
    QString label;
    QVector3D origin, x, y, z;
};

struct DrawRefPoint {
    std::string id;
    QString label;
    QVector3D point;
};

struct DrawForceLabel {
    std::string instance;
    QString text;
    QVector3D point;
};

struct DrawCurve {
    std::string id;
    QString label;
    std::vector<QVector3D> points;
};

struct DrawNestedReference {
    std::vector<DrawPlane> planes;
    std::vector<DrawAxis> axes;
    std::vector<std::vector<QVector3D>> sketchLines;
    std::vector<DrawAxis> partAxes;
    std::vector<std::pair<std::string, QVector3D>> partOrigins;
};

struct DrawWeld {
    std::string id;
    std::vector<std::vector<QVector3D>> polylines;
};

struct DrawSketchPick {
    std::string sketch, entity;
    enum class Kind { Point, Line, Curve } kind = Kind::Point;
    bool construction = false;
    std::vector<QVector3D> points;
};

struct DrawErrorPlace {
    std::vector<std::vector<QVector3D>> lines;
    bool hovered = false;
};

struct DrawPolyline {
    std::vector<QVector3D> points;
    QColor color;
    float width = 1.5f;
    bool dashed = false;
};

struct DrawOverlap {
    std::vector<QVector3D> triangles;
    std::vector<std::vector<QVector3D>> lines;
};

struct DrawRegion {
    std::string sketch, regionId;
    std::vector<QVector3D> triangles;
};

enum class ViewAnalysis { None, Draft, Curvature, Zebra };
CONSTRUE_APP_VIEW_API const char* analysisName(ViewAnalysis a);

}
