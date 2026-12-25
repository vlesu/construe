# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

add_library(construe_api_sketch_objects OBJECT
    sketch.cpp
    host.cpp
    sketch_feature.cpp
    sketch_tool_commands.cpp
    sketch_commands.cpp
    sketch_ops.cpp
    sketch_relations.cpp
    constraint_signature.cpp
    vector_import.cpp
    catalog_bindings.cpp
    catalog_bindings_tools.cpp
)
target_include_directories(construe_api_sketch_objects PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_api_sketch_objects PUBLIC
    construe::api
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::doc
    construe::expr
    construe::regen
    construe::sketch
 PRIVATE
    construe::api_catalog
    construe::base_ids
    construe::base_util
    construe::drawing_annotate
    construe::font
    construe::io_sheet
    construe::kernel
    Eigen3::Eigen
)
target_compile_definitions(construe_api_sketch_objects PRIVATE CONSTRUE_API_SKETCH_BUILD)
set_target_properties(construe_api_sketch_objects PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC)
  target_compile_options(construe_api_sketch_objects PRIVATE $<$<CONFIG:Release>:-g>)
endif()

construe_add_module(api_sketch SHARED
  SOURCES
    $<TARGET_OBJECTS:construe_api_sketch_objects>
  DEPS
    construe::api
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::doc
    construe::expr
    construe::regen
    construe::sketch
  PRIVATE_DEPS
    construe::api_catalog
    construe::base_ids
    construe::base_util
    construe::drawing_annotate
    construe::font
    construe::io_sheet
    construe::kernel
    Eigen3::Eigen
)

add_library(construe_api_sketch_internal STATIC $<TARGET_OBJECTS:construe_api_sketch_objects>)
target_include_directories(construe_api_sketch_internal PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_api_sketch_internal PUBLIC
    construe::api
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::doc
    construe::expr
    construe::regen
    construe::sketch
    construe::api_catalog
    construe::base_ids
    construe::base_util
    construe::drawing_annotate
    construe::font
    construe::io_sheet
    construe::kernel
    Eigen3::Eigen
)
add_library(construe::api_sketch_internal ALIAS construe_api_sketch_internal)
