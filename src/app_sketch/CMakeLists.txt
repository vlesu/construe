# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

if(NOT CONSTRUE_BUILD_APP)
  return()
endif()

set(CMAKE_AUTOMOC ON)
construe_add_module(app_sketch SHARED
  SOURCES
    app_sketch_export.h
    contract.cpp
    curves.h
    draw_input_edit.h
    editor.h
    formula_curve_dialog.cpp
    formula_curve_dialog.h
    inline_dimension_edit.cpp
    inline_dimension_edit.h
    sketch3d.h
    sketch3d_tool.cpp
    sketch3d_tool.h
    sketch_annotations.cpp
    sketch_annotations.h
    sketch_editor.cpp
    sketch_editor.h
    sketch_editor_formula.cpp
    sketch_editor_freedom.cpp
    sketch_editor_offset.cpp
    sketch_editor_pattern.cpp
    sketch_editor_transform.cpp
    sketch_editor_primitive.cpp
    sketch_editor_import.cpp
    sketch_editor_underlay.cpp
    sketch_geometry.cpp
    sketch_geometry.h
    sketch_picker.cpp
    sketch_picker.h
    sketch_tool_traits.cpp
    sketch_tool_traits.h
    sketch_underlay_panel.cpp
    sketch_underlay_panel.h
    sketch_vector_import_panel.cpp
    sketch_vector_import_panel.h
    snap.cpp
    snap.h
    tools.h
    underlay_panel.h
    vector_import_panel.h
  DEPS
    construe::api_sketch
    construe::app_view
    construe::app_widgets
    Qt6::Core Qt6::Gui Qt6::Widgets
  PRIVATE_DEPS
    construe::api_annotations
    construe::api_drawing
    construe::api_geometry
    construe::api_variables
)
target_precompile_headers(construe_app_sketch PRIVATE
  <QtWidgets> <QtGui> <nlohmann/json.hpp> <Eigen/Core> <Eigen/Geometry>
  <algorithm> <functional> <map> <memory> <optional> <set> <string> <vector>)
