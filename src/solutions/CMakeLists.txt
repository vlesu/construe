# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

set(CONSTRUE_SOLUTION_SCHEMA ${PROJECT_SOURCE_DIR}/src/solutions/solution.schema.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_SOLUTION_SCHEMA})
file(READ ${CONSTRUE_SOLUTION_SCHEMA} CONSTRUE_SOLUTION_SCHEMA_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_SOLUTION_SCHEMA_HEX "${CONSTRUE_SOLUTION_SCHEMA_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/solutions/solution_schema_data.inc "${CONSTRUE_SOLUTION_SCHEMA_HEX}")

construe_add_module(solutions SHARED
  SOURCES
    solutions.cpp
    recording.cpp
  DEPS
    construe::base_error
    construe::base_json
    construe::expr
    construe::doc
  PRIVATE_DEPS
    construe::base_ids
    construe::base_util
    construe::library
)
target_include_directories(construe_solutions PRIVATE ${CMAKE_BINARY_DIR}/generated)

construe_module_key(solutions)
