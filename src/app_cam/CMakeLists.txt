# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

if(NOT CONSTRUE_BUILD_APP)
  return()
endif()

set(CMAKE_AUTOMOC ON)
construe_add_module(app_cam SHARED
  SOURCES
    app_cam_export.h
    machining_mode.cpp
    machining_mode.h
  DEPS
    construe::api_cam
    construe::app_view
    construe::base_error
    Qt6::Core Qt6::Gui Qt6::Widgets
  PRIVATE_DEPS
    construe::api
    construe::app_widgets
    construe::base_geom
    construe::doc
)
target_link_libraries(construe_app_lib PUBLIC construe_app_cam)
