// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/sheet_views.h"

#include <functional>
#include <string>
#include <vector>

namespace construe::regen {
struct PartState;
}

namespace construe::drawing {

inline constexpr double FRAME_SCHEME_TEXT_MM = 3.5;
inline constexpr double FRAME_SCHEME_GAP_MM = 1;
inline constexpr double FRAME_SCHEME_MIN_MM = 0.5;
inline constexpr int FRAME_SCHEME_ARC_STEPS = 64;

void appendFrameScheme(const regen::PartState& s, const Vec3& r, const Vec3& u, const std::function<Point2(const Point2&)>& toSheet,
                       const std::string& prefix, std::vector<Primitive>& out);

}
