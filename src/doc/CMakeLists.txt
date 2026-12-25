# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

set(CONSTRUE_SCHEMA ${PROJECT_SOURCE_DIR}/src/doc/document.schema.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_SCHEMA})
file(READ ${CONSTRUE_SCHEMA} CONSTRUE_SCHEMA_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_SCHEMA_HEX "${CONSTRUE_SCHEMA_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/doc/schema_data.inc "${CONSTRUE_SCHEMA_HEX}")

construe_add_module(doc SHARED
  SOURCES
    schema.cpp
    unknown_fields.cpp
    document.cpp
    object_json.cpp
    json_read.cpp
    semantic_check.cpp
    migrations.cpp
    element_copy.cpp
    table_text.cpp
    undo.cpp
    document_file.cpp
    traverse.cpp
    model_access.cpp
  DEPS
    construe::base_error
    construe::base_ids
    construe::base_json
    construe::font
    construe::sketch
    nlohmann_json::nlohmann_json
  PRIVATE_DEPS
    construe::base_geom
    construe::base_util
    construe::appearance
    construe::pmi
)
target_include_directories(construe_doc PRIVATE ${CMAKE_BINARY_DIR}/generated)
