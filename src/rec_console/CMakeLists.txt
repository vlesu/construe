# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(rec_console SHARED
  SOURCES
    console.cpp
    console_program.cpp
  DEPS
    construe::base_json
  PRIVATE_DEPS
    construe::api
    construe::api_local
    construe::api_elements
    construe::api_exchange_brep
    construe::base_error
    construe::api_geometry
    construe::api_reconstruct
    construe::kernel
    construe::rec
)
add_executable(construe_rec_cli main.cpp)
construe_long_paths(construe_rec_cli)
target_link_libraries(construe_rec_cli PRIVATE construe::rec_console)
