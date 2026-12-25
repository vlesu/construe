# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

set(CONSTRUE_FITS ${PROJECT_SOURCE_DIR}/src/pmi/fit-tables.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_FITS})
file(READ ${CONSTRUE_FITS} CONSTRUE_FITS_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_FITS_HEX "${CONSTRUE_FITS_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/pmi/fit_tables_data.inc "${CONSTRUE_FITS_HEX}")
set(CONSTRUE_WELDS ${PROJECT_SOURCE_DIR}/src/pmi/weld-types.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_WELDS})
file(READ ${CONSTRUE_WELDS} CONSTRUE_WELDS_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_WELDS_HEX "${CONSTRUE_WELDS_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/pmi/weld_types_data.inc "${CONSTRUE_WELDS_HEX}")

construe_add_module(pmi SHARED
  SOURCES
    pmi.cpp
    weld.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::base_json
  PRIVATE_DEPS
    construe::base_util
)
target_include_directories(construe_pmi PRIVATE ${CMAKE_BINARY_DIR}/generated)
