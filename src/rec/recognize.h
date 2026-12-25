// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/queries.h"
#include "kernel/shape.h"
#include "rec/congruence.h"
#include "rec/plan.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::rec {

inline constexpr double REC_SMOOTH_ANGLE = 1e-3;
inline constexpr double REC_HOLE_TOL = 1e-3;
inline constexpr double REC_MATCH_REL = 1e-6;
inline constexpr double REC_SECTION_PRIMITIVE_TOL = 1e-4;
inline constexpr double REC_SECTION_PRIMITIVE_REL = 2.5e-3;
inline constexpr int REC_SECTION_DENSE_POLES = 32;
inline constexpr double REC_MATCH_SKIN = 1e-5;
inline constexpr double REC_REMOVE_MIN_REL = 1e-9;
inline constexpr double REC_FILL_GROW = 1e-3;
inline constexpr double REC_AXIS_TOL_FACTOR = 2;
inline constexpr int TEXT_MIN_LOOPS = 3;
inline constexpr double TEXT_ROW_GAP_REL = 0.6;
inline constexpr size_t TEXT_ROWS_MAX = 8;
inline constexpr double TEXT_CURVED_LINE_REL = 0.5;
inline constexpr double TEXT_CURVED_CIRCLE_REL = 0.25;
inline constexpr double TEXT_MAX_LOOP_REL = 0.25;
inline constexpr double TEXT_DISTINCT_REL = 1e-3;
inline constexpr double TEXT_FIT_TOL_REL = 2e-3;
inline constexpr double TEXT_FIT_TOL_MIN = 1e-3;
inline constexpr double TEXT_MATCH_REL = 0.15;
inline constexpr double TEXT_AREA_REL = 0.2;
inline constexpr double TEXT_ERR_TIE = 0.02;
inline constexpr double TEXT_SNAP_REL = 0.25;
inline constexpr int TEXT_MAX_SPACES = 3;
inline constexpr double REC_CHAMFER_MIN_ANGLE = 0.2618;
inline constexpr double REC_CHAMFER_MAX_LEG_REL = 0.25;
inline constexpr double REC_RIBBON_REL = 0.02;
inline constexpr double REC_RIB_MAX_REL = 0.1;
inline constexpr double REC_DRAFT_MAX = 0.2618;
inline constexpr double REC_RULED_TOL = 1e-6;
inline constexpr double REC_DUP_REL = 1e-5;
inline constexpr double REC_DUP_DIST = 1e-3;
inline constexpr int REC_DUP_MAX_CAND = 256;
inline constexpr double REC_REMOVE_MAX_SECONDS = 30;
inline constexpr int REC_HOLE_RAYS = 8;
inline constexpr int REC_MAX_REMOVALS = 600;
inline constexpr int REC_REORDER_VARIANTS = 2;
inline constexpr int REC_FINISH_MOVE_POSITIONS = 4;
inline constexpr double REC_CONE_AXIS_TOL = 1e-3;
inline constexpr double REC_CONE_ANGLE_TOL = 1e-4;
inline constexpr long REC_SEARCH_MAX_WORK = 60000;
inline constexpr long REC_SEARCH_AFTER_PLAN = 4;
inline constexpr int REC_SEARCH_MAX_FACES = 300;
inline constexpr int REC_SEARCH_MAX_NODES = 200;
inline constexpr int REC_SEARCH_MAX_GROUPS = 30;
inline constexpr int REC_SEARCH_MAX_DIRS = 6;
inline constexpr int REC_SEARCH_MAX_PIECES = 64;
inline constexpr int REC_SEARCH_ENVELOPE_ANGLES = 36;
inline constexpr double REC_SEARCH_ENVELOPE_AREA = 0.3;
inline constexpr size_t REC_SEARCH_ENVELOPE_CURVES = 200;
inline constexpr int REC_SEARCH_MAX_FACE_TOOLS = 24;
inline constexpr int REC_SEARCH_ENVELOPES = 4;
inline constexpr int REC_SEARCH_MAX_RISE = 4;
inline constexpr double REC_SEARCH_CURVE_COST = 0.1;
inline constexpr double REC_SEARCH_HIDDEN_FINISH_COST = 1.2;
inline constexpr double REC_SEARCH_HIDDEN_FINISH_LEN = 0.5;
inline constexpr double REC_SEARCH_ADD_COST = 0.5;
inline constexpr int REC_SEARCH_ADD_RANK = 2;
inline constexpr double REC_SEARCH_LAYER_COST = 0.5;
inline constexpr double REC_SEARCH_MIN_BASE_COST = 1.0;

Vec3 canonicalAxis(const Vec3& a);

}
