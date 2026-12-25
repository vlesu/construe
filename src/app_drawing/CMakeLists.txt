# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

if(NOT CONSTRUE_BUILD_APP)
  return()
endif()

set(CMAKE_AUTOMOC ON)
construe_add_module(app_drawing SHARED
  SOURCES
    contract.cpp
    cut_nest_panel.cpp
    cut_nest_panel.h
    drawing_constructions.cpp
    drawing_constructions.h
    drawing_dims.cpp
    drawing_dims.h
    drawing_marks.cpp
    drawing_marks.h
    drawing_tables.cpp
    drawing_tables.h
    drawing_texts.cpp
    drawing_texts.h
    drawing_view.cpp
    drawing_view.h
    export_panel.cpp
    export_panel.h
    import_panel.cpp
    import_panel.h
    panels.h
    sheet_canvas.h
    sheet_object_tool.cpp
    sheet_object_tool.h
    sheet_objects.h
    sheet_output.h
    sheet_print.cpp
    sheet_print.h
    sheet_selection.cpp
    sheet_selection.h
    sheet_snap.cpp
    sheet_snap.h
    sign_commands.cpp
    sign_commands.h
    spec_panel_logic.cpp
    spec_panel_logic.h
    title_block_form.cpp
    view_conventions.cpp
    title_block_form.h
  DEPS
    construe::app_widgets
    construe::api_drawing
    construe::api_exchange_brep
    construe::api_exchange_mesh
    construe::api_sheet
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::PrintSupport
  PRIVATE_DEPS
    construe::api
    construe::api_geometry
    construe::api_variables
    construe::doc
    construe::drawing_annotate
    construe::drawing_cut
    construe::drawing_views
    construe::kernel
    construe::pmi
    construe::printprep
)
target_precompile_headers(construe_app_drawing PRIVATE
  <QtWidgets> <QtGui> <nlohmann/json.hpp> <Eigen/Core> <Eigen/Geometry>
  <algorithm> <functional> <map> <memory> <optional> <set> <string> <vector>)
