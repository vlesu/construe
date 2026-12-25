// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/drawing_views_export.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "drawing_views/sheet_views.h"

#include <functional>
#include <string>
#include <vector>

namespace construe::drawing {

inline constexpr double BEND_NOTE_TEXT_MM = 3.5;
inline constexpr double BEND_NOTE_LEADER_MM = 7;
inline constexpr double BEND_NOTE_STEP_MM = 6;
inline constexpr int BEND_NOTE_TRIES = 12;
inline constexpr double BEND_NOTE_GAP_MM = 1;
inline constexpr double FLAT_FACING_TOL = 1e-6;
inline constexpr int FLAT_OVERLAY_SEGMENTS = 64;

struct FlatBend {
    std::string name;
    Point3 a = Point3::Zero(), b = Point3::Zero();
    Vec3 normal = Vec3::UnitZ();
    bool up = true;
    double angle = 0, radius = 0;
};

CONSTRUE_DRAWING_VIEWS_API std::vector<FlatBend> flatBends(const ModelProvider& models, const doc::DrawingView& base);

CONSTRUE_DRAWING_VIEWS_API bool isBendPart(const FlatBend& b);

CONSTRUE_DRAWING_VIEWS_API bool facesFlat(const std::vector<FlatBend>& bends, const Vec3& n);

std::pair<std::string, std::string> bendNoteText(const FlatBend& b, const Vec3& n, bool gost);

void appendFlatBends(const std::vector<FlatBend>& bends, const Vec3& n, const std::function<Point2(const Point3&)>& toView,
                     const std::function<Point2(const Point2&)>& toSheet, bool gost, bool notes, const std::string& prefix,
                     std::vector<Primitive>& prims);

struct FlatOverlay {
    enum class Status { None, Lost, View, Ok };
    Status status = Status::None;
    std::vector<std::vector<Point3>> loops;
};
CONSTRUE_DRAWING_VIEWS_API FlatOverlay flatOverlay(const ModelProvider& models, const doc::DrawingView& base, const Vec3& n);

}
