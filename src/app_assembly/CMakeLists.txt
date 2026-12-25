# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

if(NOT CONSTRUE_BUILD_APP)
  return()
endif()

set(CMAKE_AUTOMOC ON)
construe_add_module(app_assembly SHARED
  SOURCES
    adapters.h
    app_assembly_export.h
    connection_scheme.cpp
    connection_scheme.h
    connection_scheme_api.cpp
    connection_scheme_api.h
    drive_dialog.cpp
    drive_dialog_api.h
    elastic_table.cpp
    elastic_table_api.h
    instance_pattern_panel.cpp
    instance_pattern_panel.h
    instance_pattern_panel_api.cpp
    instance_pattern_panel_api.h
    mate_logic.cpp
    mate_logic.h
    mate_logic_api.cpp
    mate_logic_api.h
    mate_panel.cpp
    mate_panel.h
    mate_panel_api.cpp
    mate_panel_api.h
    motion_dynamics.cpp
    motion_panel.cpp
    motion_panel.h
    motion_panel_api.h
    weld_panel.cpp
    weld_panel.h
    weld_panel_api.cpp
    weld_panel_api.h
    widgets.h
  DEPS
    construe::app_features
    construe::app_widgets
    construe::app_view
    construe::api
    construe::api_assembly
    construe::api_geometry
    construe::api_library
    construe::api_sheet
    construe::api_solutions
    construe::api_variables
    construe::drive
    construe::regen
    construe::regen_assembly
    construe::dynamics
    Qt6::Core Qt6::Gui Qt6::Widgets
  PRIVATE_DEPS
    construe::io_video
    construe::io_mesh)
target_link_libraries(construe_app_lib PUBLIC construe_app_assembly)
target_precompile_headers(construe_app_assembly PRIVATE
  <QtWidgets> <QtGui> <nlohmann/json.hpp> <Eigen/Core> <Eigen/Geometry>
  <algorithm> <functional> <map> <memory> <optional> <set> <string> <vector>)
