# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

set(CONSTRUE_LIBRARY_SCHEMA ${PROJECT_SOURCE_DIR}/src/library/library-part.schema.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_LIBRARY_SCHEMA})
file(READ ${CONSTRUE_LIBRARY_SCHEMA} CONSTRUE_LIBRARY_SCHEMA_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_LIBRARY_SCHEMA_HEX "${CONSTRUE_LIBRARY_SCHEMA_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/library/library_schema_data.inc "${CONSTRUE_LIBRARY_SCHEMA_HEX}")

construe_add_module(library SHARED
  SOURCES
    library.cpp
    agent.cpp
    catalog.cpp
    translations.cpp
  DEPS
    construe::base_error
    construe::base_json
    construe::doc
    construe::expr
  PRIVATE_DEPS
    construe::base_ids
    construe::base_util
    construe::sketch
)
target_include_directories(construe_library PRIVATE ${CMAKE_BINARY_DIR}/generated)
