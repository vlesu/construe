// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"
#include "app_view/camera.h"
#include "app_view/view_types.h"

#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"

#include <QColor>
#include <QImage>
#include <QRect>
#include <QString>
#include <QVector3D>

#include <functional>
#include <optional>
#include <string>
#include <vector>

class QPainter;

namespace construe::api {
class Session;
}

namespace construe::app {

class View;

inline constexpr int RESULT_DIVISIONS = 10;
inline constexpr int RESULT_SMOOTH_BANDS = 64;
inline constexpr float RESULT_OUTLINE_ALPHA = 0.18f;
inline constexpr int RESULT_LEGEND_WIDTH_PX = 22;
inline constexpr int RESULT_LEGEND_HEIGHT_PX = 260;
inline constexpr int RESULT_LEGEND_MARGIN_PX = 12;
inline constexpr int RESULT_MARK_PX = 7;
inline constexpr int RESULT_ARROW_PX = 46;
inline constexpr int RESULT_CAPTION_PX = 28;

CONSTRUE_APP_VIEW_API QColor resultColor(double t, bool reversed = false);

struct ResultViewOptions {
    std::string quantity = "vonMises";
    bool bands = false;
    std::optional<double> min, max;
    std::optional<double> deform;
    bool mesh = false;
    bool outline = true;
    bool reversed = false;
    std::optional<Json> section;
};

struct ResultMark {
    enum class Kind { Max, Min, Probe, Fixture, Load };
    Kind kind = Kind::Probe;
    QVector3D at;
    QVector3D dir;
    QString text;
};

struct ResultScene {
    std::vector<DrawBody> bodies;
    double min = 0, max = 0;
    double deform = 0;
    std::string unit;
    Json field;
};

CONSTRUE_APP_VIEW_API Result<ResultScene> buildResultScene(api::Session& s, const std::string& study, const ResultViewOptions& o);

CONSTRUE_APP_VIEW_API std::optional<Point3> resultPointAt(const ResultScene& scene, const Camera& camera, const QPointF& p);

CONSTRUE_APP_VIEW_API std::vector<ResultMark> extremeMarks(const ResultScene& scene, const std::function<QString(double)>& text);

CONSTRUE_APP_VIEW_API std::vector<ResultMark> studyMarks(const std::vector<DrawBody>& bodies, const Json& study);

CONSTRUE_APP_VIEW_API void paintResultLegend(QPainter& p, const QRect& area, const QString& title, double min, double max,
                                             const ResultViewOptions& o, const std::function<QString(double)>& text);

CONSTRUE_APP_VIEW_API void paintResultMarks(QPainter& p, const Camera& camera, const std::vector<ResultMark>& marks);

CONSTRUE_APP_VIEW_API QImage resultImage(View& view, const QString& caption, const std::function<void(QPainter&)>& overlay = {});

}
