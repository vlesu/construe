# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

set(CONSTRUE_APPEARANCES ${PROJECT_SOURCE_DIR}/src/appearance/appearances.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_APPEARANCES})
file(READ ${CONSTRUE_APPEARANCES} CONSTRUE_APPEARANCES_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_APPEARANCES_HEX "${CONSTRUE_APPEARANCES_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/appearance/appearances_data.inc "${CONSTRUE_APPEARANCES_HEX}")
construe_add_module(appearance SHARED
  SOURCES
    appearance.cpp
    library.cpp
    look.cpp
    png.cpp
    resolve.cpp
    shading.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::base_json
    nlohmann_json::nlohmann_json
)
target_include_directories(construe_appearance PRIVATE ${CMAKE_BINARY_DIR}/generated)
