# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

foreach(_cam_data machines tools posts cutting-data)
  set(_cam_file ${CMAKE_CURRENT_SOURCE_DIR}/data/${_cam_data}.json)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_cam_file})
  file(READ ${_cam_file} _cam_hex HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _cam_hex "${_cam_hex}")
  string(REPLACE "-data" "" _cam_name ${_cam_data})
  construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/cam/${_cam_name}_data.inc "${_cam_hex}")
endforeach()
construe_add_module(cam SHARED
  SOURCES
    library.cpp
    machining.cpp
    analysis.cpp
    check.cpp
    planning.cpp
    paths.cpp
    post.cpp
    simulate.cpp
    document.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::kernel
    construe::toolpath
    construe::cutsim
  PRIVATE_DEPS
    construe::base_util
    construe::doc
    construe::expr
    construe::regen
    construe::rec
)
target_include_directories(construe_cam PRIVATE ${CMAKE_BINARY_DIR}/generated)
