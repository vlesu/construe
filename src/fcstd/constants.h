// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <cstdint>

namespace construe::fcstd {

inline constexpr int FCSTD_MIN_MAJOR = 1;
inline constexpr int SKETCH_GEO_UNDEF = -2000;
inline constexpr double FCSTD_GEOM_TOL = 1e-6;
inline constexpr double FCSTD_MATCH_TOL = 1e-5;
inline constexpr uint32_t FCSTD_DEFAULT_SHAPE_COLOR = 0xCCCCE6;
inline constexpr const char* FCSTD_DEFAULT_MATERIAL_UUID = "7f9fd73b-50c9-41d8-b7b2-575a030c1eeb";
inline constexpr const char* FCSTD_MATERIAL_GROUP = "Material";
inline constexpr double FCSTD_HOLE_MARK_RADIUS = 0.5;
inline constexpr double FCSTD_VOLUME_REL_TOL = 1e-6;
inline constexpr double FCSTD_VALUE_TOL = 1e-7;
inline constexpr int FCSTD_VALUE_DIGITS = 9;

}
