// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QColor>
#include <QList>
#include <QPalette>
#include <QString>

#include <shared_mutex>

namespace construe::app {

inline constexpr int WINDOW_DEFAULT_W = 1600, WINDOW_DEFAULT_H = 980;
inline constexpr int WINDOW_MIN_W = 1024, WINDOW_MIN_H = 700;
inline constexpr int TEST_WINDOW_W = 1280, TEST_WINDOW_H = 800;
inline constexpr int WINDOW_FRAME_ALLOWANCE_SIDE = 8, WINDOW_FRAME_ALLOWANCE_TOP = 44;
inline constexpr int WINDOW_CASCADE_STEP = 32;
inline constexpr int RIBBON_MIN_H = 72;
inline constexpr int RIBBON_ICON_PX = 24;
inline constexpr int QUICK_ICON_PX = RIBBON_ICON_PX;
inline constexpr int RIBBON_TAB_MIN_H = QUICK_ICON_PX + 8;
inline constexpr int SETTINGS_SECTIONS_W_PX = 180, SETTINGS_LABEL_MAX_W_PX = 280, SETTINGS_GROUP_GAP_PX = 12, SETTINGS_ROW_PAD_PX = 3;
inline constexpr int SETTINGS_WINDOW_W = 820, SETTINGS_WINDOW_H = 600;
inline constexpr int LEFT_PANEL_W = 300, LEFT_PANEL_MIN_W = 220;
inline constexpr double LEFT_PANEL_MAX_FRACTION = 0.5;
inline constexpr double PROPS_HEIGHT_FRACTION = 0.6;
inline constexpr int PANEL_ROW_SPACING_PX = 2;
inline constexpr int RIGHT_PANEL_W = 360;
inline constexpr int PANEL_CLOSE_PX = 28;
inline constexpr int STATUSBAR_H = 24;
inline constexpr int LONG_OP_SHOW_DELAY_MS = 400, LONG_OP_POLL_MS = 30;
inline constexpr int BUSY_SHOW_DELAY_MS = 1000, BUSY_BAR_H = 3, BUSY_PERIOD_MS = 1400, BUSY_TRACK_ALPHA = 60;
inline constexpr double BUSY_SEGMENT_FRACTION = 0.3;
inline constexpr int BUSY_POLL_MS = 100, BUSY_FRAME_MS = 40;
inline constexpr int CONFIRM_CORNER_BTN_PX = 32, CONFIRM_CORNER_MARGIN_PX = 12;
inline constexpr int CONFLICT_PANEL_W_PX = 320;
inline constexpr int TOAST_W_PX = 360, TOAST_MARGIN_PX = 16, TOAST_MAX = 3;
inline constexpr int TOAST_TEXT_MAX_H_PX = 200;
inline constexpr int DIM_FIELD_W_PX = 120;
inline constexpr int COMPLETE_MAX_ROWS = 12;
inline constexpr int FEATURE_DIM_OFFSET_PX = 24, FEATURE_DIM_EXT_PX = 6;
inline constexpr int FIELD_MARK_BORDER_PX = 1;
inline constexpr int DIM_TOL_FIELD_W_PX = 100;
inline constexpr double PATTERN_STEP_FACTOR = 1.5, PATTERN_STEP_DEFAULT_MM = 10;
inline constexpr double SIZE_FIT_STEP_MM = 0.1;

inline constexpr int DRAG_THRESHOLD_PX = 4;
inline constexpr int BOX_FILL_ALPHA = 40;
inline constexpr double VIEW_PICK_MARGIN_MM = 2;
inline constexpr int PICK_WINDOW_PX = 10;
inline constexpr int PICK_POINT_PX = 8;
inline constexpr int PICK_CURVE_PX = 6;
inline constexpr int SNAP_POINT_PX = 10;
inline constexpr int SNAP_CURVE_PX = 8;
inline constexpr int SNAP_HINT_OFFSET_PX = 14;
inline constexpr double SNAP_PLANE_TOL = 1e-4;
inline constexpr int SNAP_ALIGN_PX = 6;
inline constexpr int SKETCH_GRID_MIN_PX = 12;
inline constexpr double SNAP_TIE_PX = 1;
inline constexpr int TARGET_CIRCLE_SEGMENTS = 64;
inline constexpr int PROJECTION_CURVE_SEGMENTS = 128;
inline constexpr int TARGET_ARC_MIN_SEGMENTS = 8;
inline constexpr double SNAP_ANGLE_DEG = 4;
inline constexpr double SNAP_TANGENT_DEG = 20;
inline constexpr double AUTO_COLLAPSE_RATIO = 1e-3;
inline constexpr double ALIGN_MID_AXIS_TOL_DEG = 1;
inline constexpr double PARALLEL_DIM_TOL_DEG = 0.5;
inline constexpr int MIN_ELEMENT_PX = 3;
inline constexpr int WAKE_HOVER_MS = 400;
inline constexpr int MANIP_ARROW_PX = 60, MANIP_SNAP_PX = 20;
inline constexpr double MANIP_ANGLE_MIN_DEG = 0.1, MANIP_ANGLE_MAX_DEG = 360.0;
inline constexpr int FREE_MANIP_PX = 28;
inline constexpr double FREE_MANIP_RING_FRACTION = 0.75;
inline constexpr double FREE_MANIP_CENTER_FRACTION = 0.25;
inline constexpr double ROTATE_DEG_PER_PX = 0.4;
inline constexpr double ZOOM_STEP_FACTOR = 1.2;
inline constexpr double ZOOM_MIN_HEIGHT_MM = 0.01, ZOOM_MAX_HEIGHT_MM = 100000;
inline constexpr double PERSPECTIVE_FOV_DEG = 30, PERSPECTIVE_NEAR_FRACTION = 0.01;
inline constexpr double KEY_ROTATE_DEG = 15, KEY_PAN_FRACTION = 0.1;
inline constexpr double FIT_MARGIN_FRACTION = 0.1;
inline constexpr double SELECTION_FRAME_FRACTION = 0.3;
inline constexpr int SLOT_NODE_PAD_PX = 4;
inline constexpr double EXTRUDE_DEFAULT_DEPTH = 10;
inline constexpr double REVOLVE_DEFAULT_ANGLE_DEG = 90;
inline constexpr double FILLET_DEFAULT_RADIUS = 1, CHAMFER_DEFAULT_DISTANCE = 1;
inline constexpr double SKETCH_FILLET_DEFAULT = 2;
inline constexpr double PLANE_MIN_HALF_MM = 50, PLANE_BBOX_FACTOR = 0.6;
inline constexpr int UI_DECIMALS = 3;
inline constexpr int DIM_DECIMALS = UI_DECIMALS;
inline constexpr double STL_COARSE_FACTOR = 10, STL_COARSE_ANGLE_DEG = 17;
inline constexpr double STL_FINE_FACTOR = 0.1, STL_FINE_ANGLE_DEG = 3;

inline constexpr int ANIM_VIEW_MS = 400;
inline constexpr int ANIM_EXPLODE_MS = 400;
inline constexpr int explodeAnimationStartMs(bool testMode) { return testMode ? 0 : ANIM_EXPLODE_MS; }
inline constexpr double NORMAL_TO_REPEAT_TOL_DEG = 1.0;
inline constexpr int ANIM_TOAST_MS = 150;
inline constexpr int TOOLTIP_DELAY_MS = 500;
inline constexpr int FILTER_BLINK_MS = 400;
inline constexpr int PICK_CYCLE_SAME_POINT_PX = 3;
inline constexpr int BUTTON_TOOLTIP_DELAY_MS = 300;
inline constexpr int CONTEXT_BAR_DELAY_MS = 250;
inline constexpr int CONTEXT_BAR_OFFSET_X_PX = 16, CONTEXT_BAR_OFFSET_Y_PX = -16;
inline constexpr int CONTEXT_BAR_ICON_PX = 24, CONTEXT_BAR_MAX_ICONS = 10;
inline constexpr int SEARCH_W_PX = 480, SEARCH_MAX_ROWS = 10;
inline constexpr int CONTEXT_BAR_FADE_NEAR_PX = 40, CONTEXT_BAR_FADE_FAR_PX = 160;
inline constexpr int PREVIEW_DEBOUNCE_MS = 150;
inline constexpr int TARGETS_LIST_MAX_H = 120;
inline constexpr int EXPR_CHECK_DEBOUNCE_MS = 300;
inline constexpr int REGEN_INDICATOR_DELAY_MS = 300;
inline constexpr int DIM_PREVIEW_DELAY_MS = 400;
inline constexpr int DIM_PREVIEW_MOVE_PX = 3;
inline constexpr int DIM_PREVIEW_ALPHA = 150;
inline constexpr int WEAK_LAYOUT_ROWS = 4;
inline constexpr int TOAST_INFO_MS = 4000, TOAST_WARNING_MS = 8000;

inline constexpr double EDGE_WIDTH_PX = 1.5;
inline constexpr double EDGE_HOVER_WIDTH_PX = 3, EDGE_SELECTED_WIDTH_PX = 5;
inline constexpr int ROTATE_CENTER_MARK_PX = 6;
inline constexpr double ERROR_PLACE_WIDTH_PX = 3, ERROR_PLACE_HOVER_WIDTH_PX = 5;
inline constexpr int ERROR_PLACE_ALPHA = 150, ERROR_PLACE_POINT_PX = 10;
inline constexpr int SHEET_OVERLAP_FILL_ALPHA = 110;
inline constexpr double SHEET_OVERLAP_EDGE_WIDTH_PX = 2;
inline constexpr double EDGE_ID_WIDTH_PX = 3;
inline constexpr int CANDIDATE_POINT_PX = 10;
inline constexpr double CANDIDATE_ALPHA = 0.25;
inline constexpr double CANDIDATE_GHOST_ALPHA = 0.45;
inline constexpr double SK_LINE_PX = 2;
inline constexpr double FREEDOM_ARROW_PX = 22;
inline constexpr double FREEDOM_HEAD_PX = 6;
inline constexpr double WIGGLE_AMPLITUDE_PX = 18;
inline constexpr int WIGGLE_PERIOD_MS = 700;
inline constexpr int WIGGLE_FRAME_MS = 16;
inline const QList<qreal> CONSTRUCTION_DASH = {8, 4}, RUBBER_DASH = {4, 4}, PROJECTED_DASH = {10, 3, 2, 3};
inline QList<qreal> dashInWidths(const QList<qreal>& px, qreal width) {
    QList<qreal> out;
    const qreal w = width > 0 ? width : 1;
    for (qreal v : px) out << v / w;
    return out;
}
inline constexpr int SK_POINT_PX = 5, SK_CENTER_PX = 7;
inline constexpr int SK_STANDALONE_POINT_PX = 9;
inline constexpr double SK_POINT_OUTLINE_PX = 1.5;
inline constexpr int VERTEX_HOVER_PX = 8, VERTEX_SELECTED_PX = 8;
inline constexpr int MATE_HANDLE_PX = 14;
inline constexpr int ORIGIN_TRIAD_PX = 40;
inline constexpr int CSYS_ARROW_PX = 60;
inline constexpr int GLYPH_PX = 16, GLYPH_OFFSET_PX = 12;
inline constexpr int SNAP_HINT_PX = 24;
inline constexpr int SNAP_MARK_PX = 9;
inline constexpr int SNAP_MARK_WIDTH_PX = 3;
inline constexpr int SNAP_SAMPLE_WIDTH_PX = 4;
inline constexpr int DIM_ARROW_PX = 8, DIM_TEXT_PX = 12;
inline constexpr int DIM_ARROWS_INSIDE_MIN_PX = 24, DIM_ARROW_STUB_PX = 16;
inline constexpr int DOF_DOT_PX = 10;
inline constexpr int ROLLBACK_BAR_H_PX = 3;
inline constexpr int TREE_STATUS_COLUMN_PX = 24;
inline constexpr double AMBIENT = 0.35;
inline constexpr double FACE_HOVER_ALPHA = 0.35, FACE_SELECTED_ALPHA = 0.45, REGION_HOVER_ALPHA = 0.25;
inline constexpr double LIST_HOVER_ALPHA = 0.75;
inline constexpr double PREVIEW_ALPHA = 0.5;
inline constexpr double SURFACE_ALPHA = 0.4;
inline constexpr double INSTANCE_TRANSPARENT_ALPHA = 0.35;
inline constexpr float HIDDEN_DASH_ON_PX = 6, HIDDEN_DASH_OFF_PX = 4;
inline constexpr int PMI_TEXT_PX = 12, PMI_LEADER_PX = 48, PMI_STACK_PX = 36, PMI_ARROW_PX = 8;
inline constexpr int PMI_REST_MARGIN_PX = 16;
inline constexpr double PMI_NORMAL_MIN = 0.2;
inline constexpr double PMI_DEPTH_LIFT_PX = 3.0, PMI_DEPTH_LIFT_MM = 0.1;

struct ColorToken {
    const char* name;
    QColor color;
};
#define CONSTRUE_COLOR(NAME, HEX) extern CONSTRUE_APP_WIDGETS_API ColorToken NAME;
#include "app_widgets/theme_colors.inc"
#undef CONSTRUE_COLOR
inline const ColorToken& COLOR_CANDIDATE = COLOR_DIM_WEAK;

inline constexpr double PLANE_FILL_OPACITY = 0.15;
inline constexpr int TREE_SEARCH_TEXT_MARGIN_PX = 2, TREE_SEARCH_FRAME_PAD_PX = 1, TREE_TOOL_ICON_PX = 12;

inline constexpr double VIEW_CHORD_PX = 0.5;
inline constexpr double VIEW_CHORD_BASE_MM = 1;
inline constexpr double VIEW_CHORD_STEP = 1.4142135623730951;
inline constexpr double VIEW_CHORD_REUSE = 1.4142135623730951;
inline constexpr double VIEW_MIN_CHORD_REL = 1e-4, VIEW_MAX_CHORD_REL = 1e-2;
inline constexpr double VIEW_ANGLE_TOL = 0.25;
inline constexpr int VIEW_RETESS_DEBOUNCE_MS = 200;
inline constexpr int THREAD_MAX_RINGS = 200;
inline constexpr int THREAD_RING_SEGMENTS = 48;
inline constexpr double THREAD_RING_GAP = 0.002;

inline constexpr int TEST_IDLE_TIMEOUT_MS = 30000;
inline constexpr int TEST_IDLE_TIMEOUT_HEAVY_MS = 60000;
inline constexpr int TEST_IDLE_WALL_FACTOR = 4;
inline constexpr int FRAME_STALL_REQUESTS = 3;

inline constexpr int TEXT_EDIT_MIN_LINES = 6;
inline constexpr double TEXT_EDIT_MAX_FRACTION = 0.5;
inline constexpr int TEXT_EDIT_GRIP_PX = 12;
inline constexpr int TEXT_EDIT_MIN_WIDTH_PX = 320;
inline constexpr int SHEET_TEXT_EDITOR_MIN_W_PX = 260;
inline constexpr int SHEET_TABLE_EDITOR_MIN_W_PX = 160;
inline constexpr double SHEET_TABLE_COPY_OFFSET_MM = 10;
inline constexpr int TEXT_FRAME_HANDLE_PX = 8;

enum class Theme { Light, Dark };
CONSTRUE_APP_WIDGETS_API void applyTheme(Theme t);
CONSTRUE_APP_WIDGETS_API std::shared_lock<std::shared_mutex> themeReading();
CONSTRUE_APP_WIDGETS_API Theme currentTheme();
CONSTRUE_APP_WIDGETS_API ColorToken* colorToken(const QString& name);
CONSTRUE_APP_WIDGETS_API QColor tokenColor(const QString& name, Theme t);
CONSTRUE_APP_WIDGETS_API const QList<ColorToken*>& colorTokens();
CONSTRUE_APP_WIDGETS_API QPalette themePalette(Theme t, const QPalette& standard);
CONSTRUE_APP_WIDGETS_API Theme themeForSetting(const QString& value, bool systemDark);
CONSTRUE_APP_WIDGETS_API double contrastRatio(const QColor& a, const QColor& b);
CONSTRUE_APP_WIDGETS_API QColor screenSheetInk(const QColor& c);

}
