# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

if(NOT CONSTRUE_BUILD_APP)
  return()
endif()

set(CMAKE_AUTOMOC ON)
construe_add_module(app_library SHARED
  SOURCES
    app_library_export.h
    candidate_menu.cpp
    candidate_menu.h
    candidates_api.h
    component_candidates.cpp
    component_candidates.h
    contract.cpp
    library_api.h
    library_panel.cpp
    library_panel.h
    solution_recorder.cpp
    solution_recorder.h
    solution_wizard.cpp
    solution_wizard.h
    solutions_api.h
    spring_wizard.cpp
    spring_wizard.h
  DEPS
    construe::app_features
    construe::app_view
    construe::app_widgets
    construe::api
    construe::base_json
    construe::kernel
    construe::api_library
    construe::api_solutions
    Qt6::Core Qt6::Gui Qt6::Widgets
  PRIVATE_DEPS
    construe::app_assembly
    construe::api_variables
    construe::doc
    construe::drawing_views
    construe::library
    construe::solutions)
target_link_libraries(construe_app_lib PUBLIC construe_app_library)
target_precompile_headers(construe_app_library PRIVATE
  <QtWidgets> <QtGui> <nlohmann/json.hpp> <Eigen/Core> <Eigen/Geometry>
  <algorithm> <functional> <map> <memory> <optional> <set> <string> <vector>)
