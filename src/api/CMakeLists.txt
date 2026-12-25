# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

add_library(construe_api_objects OBJECT
    core.cpp
    theme_host.cpp
    session.cpp
    session_handle.cpp
    freeform_keep.cpp
    catalogs_api.cpp
    kernel_faults_api.cpp
    export_api.cpp
    session_sketch.cpp
    sketch_core.cpp
    session_assembly.cpp
    units.cpp
    rename_refs.cpp
    session_welds.cpp
    session_repair.cpp
    session_refs.cpp
    seam_migration.cpp
    error_place.cpp
    sections.cpp
    feature_commands.cpp
    sketch_groups.cpp
    document_read.cpp
    deletion_dependents.cpp
    export_commands.cpp
    export_common.cpp
    body_mesh.cpp
    job_runner.cpp
    tess_cache.cpp
    regen_disk_cache.cpp
    cache_sections.cpp
    projection_cache.cpp
    drawing_core.cpp
    specification_commands.cpp
    library_core.cpp
    owned_cuts.cpp
    solution_commands.cpp
)
target_include_directories(construe_api_objects PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_api_objects PUBLIC
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::doc
    construe::io_mesh
    construe::kernel
    construe::regen
    construe::sketch
 PRIVATE
    construe::base_ids
    construe::base_util
    construe::appearance
    construe::version
    construe::expr
    construe::drawing_views
    construe::drawing_cut
    construe::drawing_annotate
    construe::io_sheet
    construe::regen_assembly
    construe::pmi
    construe::rec
    construe::library
    construe::solutions
)
target_compile_definitions(construe_api_objects PRIVATE CONSTRUE_API_BUILD)
set_target_properties(construe_api_objects PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC)
  target_compile_options(construe_api_objects PRIVATE $<$<CONFIG:Release>:-g>)
endif()
target_precompile_headers(construe_api_objects PRIVATE <nlohmann/json.hpp> <Eigen/Core> <Eigen/Geometry> <map> <set> <string> <vector>)

construe_add_module(api SHARED
  SOURCES
    $<TARGET_OBJECTS:construe_api_objects>
  DEPS
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::doc
    construe::io_mesh
    construe::kernel
    construe::regen
    construe::sketch
  PRIVATE_DEPS
    construe::base_ids
    construe::base_util
    construe::appearance
    construe::version
    construe::expr
    construe::drawing_views
    construe::drawing_cut
    construe::drawing_annotate
    construe::io_sheet
    construe::regen_assembly
    construe::pmi
    construe::rec
    construe::library
    construe::solutions
)

add_library(construe_api_internal STATIC $<TARGET_OBJECTS:construe_api_objects>)
target_include_directories(construe_api_internal PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_api_internal PUBLIC
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::doc
    construe::io_mesh
    construe::kernel
    construe::regen
    construe::sketch
    construe::base_ids
    construe::base_util
    construe::appearance
    construe::version
    construe::expr
    construe::drawing_views
    construe::drawing_cut
    construe::drawing_annotate
    construe::io_sheet
    construe::regen_assembly
    construe::pmi
    construe::rec
    construe::library
    construe::solutions
)
add_library(construe::api_internal ALIAS construe_api_internal)
