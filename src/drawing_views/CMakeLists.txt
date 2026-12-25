# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

add_library(construe_drawing_views_objects OBJECT
  body_projection.cpp
  build.cpp
  compose_memo.cpp
  drive_view.cpp
  flat_view.cpp
  frame_scheme.cpp
  kinematic_pairs.cpp
  gear_view.cpp
  primitive_builders.cpp
  render.cpp
  section_ribs.cpp
  sections.cpp
  spring_diagram.cpp
  spring_view.cpp
  standard.cpp
  view_decor.cpp
  view_moves.cpp
  view_refs.cpp
  view_render.cpp
  view_conventions.cpp
  views.cpp)
target_include_directories(construe_drawing_views_objects PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_drawing_views_objects PUBLIC
  construe::appearance
  construe::base_error
  construe::base_geom
  construe::base_json
  construe::base_util
  construe::doc
  construe::drive
  construe::elastic
  construe::expr
  construe::font
  construe::gear
  construe::kernel
  construe::pmi
  construe::regen
  construe::sheet
  construe::sketch)
target_compile_definitions(construe_drawing_views_objects PRIVATE CONSTRUE_DRAWING_VIEWS_BUILD)
set_target_properties(construe_drawing_views_objects PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC)
  target_compile_options(construe_drawing_views_objects PRIVATE $<$<CONFIG:Release>:-g>)
endif()

construe_add_module(drawing_views SHARED
  SOURCES
    $<TARGET_OBJECTS:construe_drawing_views_objects>
  DEPS
    construe::appearance
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::base_util
    construe::doc
    construe::drive
    construe::elastic
    construe::expr
    construe::font
    construe::gear
    construe::kernel
    construe::pmi
    construe::regen
    construe::sheet
    construe::sketch
)

add_library(construe_drawing_views_internal STATIC $<TARGET_OBJECTS:construe_drawing_views_objects>)
target_include_directories(construe_drawing_views_internal PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_drawing_views_internal PUBLIC
  construe::appearance
  construe::base_error
  construe::base_geom
  construe::base_json
  construe::base_util
  construe::doc
  construe::drive
  construe::elastic
  construe::expr
  construe::font
  construe::gear
  construe::kernel
  construe::pmi
  construe::regen
  construe::sheet
  construe::sketch)
add_library(construe::drawing_views_internal ALIAS construe_drawing_views_internal)
