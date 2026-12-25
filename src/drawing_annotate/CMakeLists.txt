# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

add_library(construe_drawing_annotate_objects OBJECT
  constructions.cpp
  cut_engrave.cpp
  cut_plan.cpp
  cut_plan_assembly.cpp
  cutting.cpp
  designation.cpp
  dimensions.cpp
  model_dimensions.cpp
  parts_list_std.cpp
  sheet.cpp
  sheet_marks.cpp
  sheet_parts.cpp
  sheet_room.cpp
  sheet_signs.cpp
  sheet_tables.cpp
  hole_table.cpp
  sheet_texts.cpp
  sketch_tolerance.cpp
  specification.cpp
  title_block.cpp
  title_block_ansi.cpp
  title_block_gb.cpp
  title_block_iso.cpp
  view_pmi.cpp
  weld_annotations.cpp
  weld_geometry.cpp
  welding.cpp)
target_include_directories(construe_drawing_annotate_objects PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_drawing_annotate_objects PUBLIC
  construe::appearance
  construe::base_error
  construe::base_geom
  construe::base_ids
  construe::base_json
  construe::base_util
  construe::doc
  construe::drawing_cut
  construe::drawing_views
  construe::expr
  construe::font
  construe::gear
  construe::kernel
  construe::pmi
  construe::regen
  construe::regen_assembly
  construe::sheet
  construe::sketch)
target_compile_definitions(construe_drawing_annotate_objects PRIVATE CONSTRUE_DRAWING_ANNOTATE_BUILD)
set_target_properties(construe_drawing_annotate_objects PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC)
  target_compile_options(construe_drawing_annotate_objects PRIVATE $<$<CONFIG:Release>:-g>)
endif()

construe_add_module(drawing_annotate SHARED
  SOURCES
    $<TARGET_OBJECTS:construe_drawing_annotate_objects>
  DEPS
    construe::appearance
    construe::base_error
    construe::base_geom
    construe::base_ids
    construe::base_json
    construe::base_util
    construe::doc
    construe::drawing_cut
    construe::drawing_views
    construe::expr
    construe::font
    construe::gear
    construe::kernel
    construe::pmi
    construe::regen
    construe::regen_assembly
    construe::sheet
    construe::sketch
)

add_library(construe_drawing_annotate_internal STATIC $<TARGET_OBJECTS:construe_drawing_annotate_objects>)
target_include_directories(construe_drawing_annotate_internal PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_drawing_annotate_internal PUBLIC
  construe::appearance
  construe::base_error
  construe::base_geom
  construe::base_ids
  construe::base_json
  construe::base_util
  construe::doc
  construe::drawing_cut
  construe::drawing_views
  construe::expr
  construe::font
  construe::gear
  construe::kernel
  construe::pmi
  construe::regen
  construe::regen_assembly
  construe::sheet
  construe::sketch)
add_library(construe::drawing_annotate_internal ALIAS construe_drawing_annotate_internal)
