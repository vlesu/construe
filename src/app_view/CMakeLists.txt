# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

if(NOT CONSTRUE_BUILD_APP)
  return()
endif()

set(CMAKE_AUTOMOC ON)
construe_add_module(app_view SHARED
  SOURCES
    annotations.h
    camera.cpp
    camera.h
    foreground.cpp
    foreground.h
    gl_renderer.cpp
    gl_renderer.h
    gl_setup.cpp
    gl_setup.h
    gl_textures.cpp
    gl_textures.h
    part_picture.cpp
    part_picture.h
    part_picture_view.h
    place_pick.cpp
    place_pick.h
    pmi_overlay.cpp
    pmi_overlay.h
    render_rules.cpp
    render_rules.h
    result_view.cpp
    result_view.h
    scene.h
    scene_builder.cpp
    scene_builder.h
    selection_bubble.cpp
    selection_bubble.h
    selection_filter.cpp
    selection_filter.h
    selection_hint.h
    view.h
    view_frame.cpp
    view_types.cpp
    view_types.h
    viewport.cpp
    viewport.h
    viewport_types.h
  DEPS
    construe::api
    construe::api_annotations
    construe::api_geometry
    construe::api_library
    construe::api_sections
    construe::app_widgets
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets
  PRIVATE_DEPS
    construe::api_analysis
    construe::api_appearance
    construe::elastic
    construe::api_assembly
    construe::api_elements
    construe::api_features
    construe::api_sheet
    construe::api_sketch
)
if(WIN32)
  target_link_libraries(construe_app_view PRIVATE dwmapi)
endif()
