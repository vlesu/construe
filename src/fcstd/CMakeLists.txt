# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

set(CONSTRUE_FC_MATERIALS ${PROJECT_SOURCE_DIR}/src/fcstd/freecad-materials.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_FC_MATERIALS})
file(READ ${CONSTRUE_FC_MATERIALS} CONSTRUE_FC_MATERIALS_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_FC_MATERIALS_HEX "${CONSTRUE_FC_MATERIALS_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/fcstd/freecad_materials_data.inc "${CONSTRUE_FC_MATERIALS_HEX}")

construe_add_module(fcstd SHARED
  SOURCES
    xml.cpp
    fcstd.cpp
    brep_index.cpp
    import.cpp
    import_sketch.cpp
    import_features.cpp
    import_assembly.cpp
    import_names.cpp
    writer.cpp
    export.cpp
    export_sketch.cpp
    export_names.cpp
    export_features.cpp
    export_assembly.cpp
    expressions.cpp
    contract.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::doc
    construe::io_mesh
    construe::kernel
    construe::regen
  PRIVATE_DEPS
    construe::base_util
    construe::expr
    construe::font
    construe::regen_assembly
    construe::sketch
)
target_include_directories(construe_fcstd PRIVATE ${CMAKE_BINARY_DIR}/generated)
