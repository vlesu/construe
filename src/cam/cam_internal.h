// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

namespace construe::cam {

inline constexpr double CAM_NEW_MARGIN = 1;
inline constexpr double CAM_NEW_FACE_MARGIN = 2;
inline constexpr double CAM_PARALLEL_COS = 0.999;
inline constexpr double CAM_FACE_OFFSET = 1e-3;
inline constexpr double CAM_FULL_TURN = 5.5;
inline constexpr double CAM_SERIES_TOL = 0.01;
inline constexpr double CAM_ZERO_TOL = 1e-6;
inline constexpr double CAM_CLEARANCE = 10;
inline constexpr double CAM_RETRACT = 2;
inline constexpr double CAM_STEPOVER = 0.5;
inline constexpr double CAM_STEPDOWN = 0.5;
inline constexpr double CAM_FACE_STEPOVER = 0.7;
inline constexpr double CAM_FINISH_STEPOVER = 0.1;
inline constexpr double CAM_SPOT_DEPTH = 1;
inline constexpr double CAM_THREAD_DEPTH = 0.6134;
inline constexpr int CAM_THREAD_PASSES = 6;
inline constexpr double CAM_CHORD = 0.01;
inline constexpr double CAM_WALL_STOCK = 0.2;
inline constexpr double CAM_TURN_STOCK = 0.3;

}
