# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

set(_notes ${PROJECT_SOURCE_DIR}/src/api_catalog/catalog_notes.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_notes})
file(READ ${_notes} _hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _hex "${_hex}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/api_catalog/catalog_notes_data.inc "${_hex}")
construe_add_module(api_catalog SHARED
  SOURCES
    catalog.cpp
    client.cpp
    codec_hand.cpp
    forms.cpp
    generated_bindings.cpp
  DEPS
    construe::api
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::doc
    construe::kernel
    construe::regen
    construe::sketch
  PRIVATE_DEPS
    construe::base_util
    construe::pmi
    construe::solutions
)
target_include_directories(construe_api_catalog PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_precompile_headers(construe_api_catalog PRIVATE <nlohmann/json.hpp> <Eigen/Core> <Eigen/Geometry> <functional> <map> <set> <string> <tuple> <vector>)
