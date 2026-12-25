# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

set(CONSTRUE_HOLES ${PROJECT_SOURCE_DIR}/src/regen/hole-tables.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_HOLES})
file(READ ${CONSTRUE_HOLES} CONSTRUE_HOLES_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_HOLES_HEX "${CONSTRUE_HOLES_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/regen/hole_tables_data.inc "${CONSTRUE_HOLES_HEX}")
set(CONSTRUE_THREADS ${PROJECT_SOURCE_DIR}/src/regen/thread-tables.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_THREADS})
file(READ ${CONSTRUE_THREADS} CONSTRUE_THREADS_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_THREADS_HEX "${CONSTRUE_THREADS_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/regen/thread_tables_data.inc "${CONSTRUE_THREADS_HEX}")
set(CONSTRUE_MATERIALS ${PROJECT_SOURCE_DIR}/src/regen/materials.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_MATERIALS})
file(READ ${CONSTRUE_MATERIALS} CONSTRUE_MATERIALS_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_MATERIALS_HEX "${CONSTRUE_MATERIALS_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/regen/materials_data.inc "${CONSTRUE_MATERIALS_HEX}")
set(CONSTRUE_SPLINE_TABLES ${PROJECT_SOURCE_DIR}/src/regen/spline-tables.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_SPLINE_TABLES})
file(READ ${CONSTRUE_SPLINE_TABLES} CONSTRUE_SPLINE_TABLES_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_SPLINE_TABLES_HEX "${CONSTRUE_SPLINE_TABLES_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/regen/spline_tables_data.inc "${CONSTRUE_SPLINE_TABLES_HEX}")
set(CONSTRUE_SHEET_STOCK ${PROJECT_SOURCE_DIR}/src/regen/sheet-stock.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_SHEET_STOCK})
file(READ ${CONSTRUE_SHEET_STOCK} CONSTRUE_SHEET_STOCK_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_SHEET_STOCK_HEX "${CONSTRUE_SHEET_STOCK_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/regen/sheet_stock_data.inc "${CONSTRUE_SHEET_STOCK_HEX}")

add_library(construe_regen_objects OBJECT
  looks.cpp
  naming.cpp
  sheet_stock.cpp
  resolve_ref.cpp
  inactive.cpp
  regen.cpp
  regen_part.cpp
  regen_drawing.cpp
  explode_lines.cpp
  eval_tools.cpp
  eval_pattern.cpp
  eval_ref_geometry.cpp
  sketch_projection.cpp
  dimension_names.cpp
  elastic_part.cpp
  resolve_axis.cpp
  eval_csys.cpp
  eval_param.cpp
  eval_sheet_ops.cpp
  eval_mold.cpp
  eval_pattern_ext.cpp
  instance_vars.cpp
  eval_shell.cpp
  eval_sketch3d.cpp
  eval_sweep.cpp
  eval_import.cpp
  eval_assembly_features.cpp
  eval_connection.cpp
  eval_tab_slot.cpp
  eval_frame.cpp
  eval_extent.cpp
  eval_hole.cpp
  eval_gear.cpp
  eval_sprocket.cpp
  eval_pulley.cpp
  eval_drive.cpp
  eval_helical_sweep.cpp
  eval_loft.cpp
  eval_extrude.cpp
  eval_rib.cpp
  eval_freeform.cpp
  freeform_record.cpp
  thin_profile.cpp
  eval_edge.cpp
  eval_sheet.cpp
  sheet_blank.cpp
  sketch_free_curve.cpp
  assembly_ref.cpp
  hole_tables.cpp
  spline_tables.cpp
  thread_tolerance.cpp
  state_io.cpp
  section_cut.cpp
  flat_pattern.cpp
  sheet_round_all.cpp
  rebuild.cpp
  code_keys.cpp
  sub_results.cpp)
target_include_directories(construe_regen_objects PUBLIC ${PROJECT_SOURCE_DIR}/src PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(construe_regen_objects PUBLIC
  construe::base_error
  construe::base_geom
  construe::base_ids
  construe::base_json
  construe::base_util
  construe::appearance
  construe::expr
  construe::sketch
  construe::doc
  construe::kernel
  construe::mold
  construe::sheet
  construe::gear
  construe::drive
  construe::solutions
  construe::freeform
  construe::elastic)
target_compile_definitions(construe_regen_objects PRIVATE CONSTRUE_REGEN_BUILD)
set_target_properties(construe_regen_objects PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC)
  target_compile_options(construe_regen_objects PRIVATE $<$<CONFIG:Release>:-g>)
endif()
target_precompile_headers(construe_regen_objects PRIVATE <nlohmann/json.hpp> <Eigen/Core> <Eigen/Geometry> <map> <set> <string> <vector>)

construe_add_module(regen SHARED
  SOURCES
    $<TARGET_OBJECTS:construe_regen_objects>
  DEPS
    construe::base_error
    construe::base_geom
    construe::base_ids
    construe::base_json
    construe::base_util
    construe::appearance
    construe::expr
    construe::sketch
    construe::doc
    construe::kernel
    construe::mold
    construe::sheet
    construe::gear
    construe::drive
  construe::drive
    construe::solutions
    construe::freeform
    construe::elastic
)

add_library(construe_regen_internal STATIC $<TARGET_OBJECTS:construe_regen_objects>)
target_include_directories(construe_regen_internal PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_regen_internal PUBLIC
  construe::base_error
  construe::base_geom
  construe::base_ids
  construe::base_json
  construe::base_util
  construe::appearance
  construe::expr
  construe::sketch
  construe::doc
  construe::kernel
  construe::mold
  construe::sheet
  construe::gear
  construe::drive
  construe::solutions
  construe::freeform
  construe::elastic)
add_library(construe::regen_internal ALIAS construe_regen_internal)

construe_module_key(regen)
