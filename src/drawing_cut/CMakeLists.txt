# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

add_library(construe_drawing_cut_objects OBJECT
  cut_list.cpp
  cut_nesting.cpp
  cut_part.cpp
  frame_cut_list.cpp)
target_include_directories(construe_drawing_cut_objects PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_drawing_cut_objects PUBLIC
  construe::base_error
  construe::base_geom
  construe::base_ids
  construe::base_util
  construe::doc
  construe::expr
  construe::kernel
  construe::regen
  construe::sheet)
target_compile_definitions(construe_drawing_cut_objects PRIVATE CONSTRUE_DRAWING_CUT_BUILD)
set_target_properties(construe_drawing_cut_objects PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC)
  target_compile_options(construe_drawing_cut_objects PRIVATE $<$<CONFIG:Release>:-g>)
endif()

construe_add_module(drawing_cut SHARED
  SOURCES
    $<TARGET_OBJECTS:construe_drawing_cut_objects>
  DEPS
    construe::base_error
    construe::base_geom
    construe::base_ids
    construe::base_util
    construe::doc
    construe::expr
    construe::kernel
    construe::regen
    construe::sheet
)

add_library(construe_drawing_cut_internal STATIC $<TARGET_OBJECTS:construe_drawing_cut_objects>)
target_include_directories(construe_drawing_cut_internal PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_drawing_cut_internal PUBLIC
  construe::base_error
  construe::base_geom
  construe::base_ids
  construe::base_util
  construe::doc
  construe::expr
  construe::kernel
  construe::regen
  construe::sheet)
add_library(construe::drawing_cut_internal ALIAS construe_drawing_cut_internal)
