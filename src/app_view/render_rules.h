// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"
#include "app_view/view_types.h"

#include <QColor>
#include <QVector3D>

#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace construe::app {

struct StyleLayout {
    bool drawFaces = true;
    bool shadedFaces = true;
    bool visibleEdges = true;
    bool hiddenEdges = false;
    bool hiddenDashed = false;
    bool edgesOverFacesInId = false;
    bool textures = false;
};
CONSTRUE_APP_VIEW_API StyleLayout styleLayout(DisplayStyle s);

inline constexpr double SECTION_HATCH_STEP_PX = 8.0;
inline constexpr double SECTION_HATCH_WIDTH_PX = 1.0;

inline constexpr double ANALYSIS_DRAFT_DEG = 1.0;
inline constexpr double ANALYSIS_CURV_REF_MM = 10.0;
inline constexpr int ANALYSIS_ZEBRA_STRIPES = 12;

inline const QColor ANALYSIS_POSITIVE{0x2E, 0x9D, 0x3F};
inline const QColor ANALYSIS_NEGATIVE{0xC8, 0x37, 0x2D};
inline const QColor ANALYSIS_NEUTRAL{0xE8, 0xC2, 0x1A};
inline const QColor ANALYSIS_FLAT{0x3C, 0xB3, 0x71};
inline const QColor ANALYSIS_CONVEX{0xD9, 0x48, 0x2B};
inline const QColor ANALYSIS_CONCAVE{0x2B, 0x6C, 0xB0};
inline const QColor ANALYSIS_ZEBRA_LIGHT{0xFF, 0xFF, 0xFF};
inline const QColor ANALYSIS_ZEBRA_DARK{0x1A, 0x1A, 0x1A};

CONSTRUE_APP_VIEW_API double draftAngleDeg(const QVector3D& n, const QVector3D& pull);
CONSTRUE_APP_VIEW_API QColor draftColor(const QVector3D& n, const QVector3D& pull, double thresholdDeg = ANALYSIS_DRAFT_DEG);
CONSTRUE_APP_VIEW_API double dominantCurvature(double k1, double k2);
CONSTRUE_APP_VIEW_API QColor curvatureColor(double k, double refR = ANALYSIS_CURV_REF_MM);
CONSTRUE_APP_VIEW_API bool zebraLight(const QVector3D& d, const QVector3D& n, int stripes = ANALYSIS_ZEBRA_STRIPES);

struct DrawRun {
    int first = 0, count = 0;
    int style = 0;
};
CONSTRUE_APP_VIEW_API std::vector<DrawRun> drawRuns(const std::vector<std::pair<int, int>>& ranges, const std::function<int(size_t)>& styleOf);

struct InstanceGroup {
    size_t first = 0, count = 0;
};
CONSTRUE_APP_VIEW_API std::vector<InstanceGroup> instanceGroups(size_t n, const std::function<std::string(size_t)>& keyOf);

}
