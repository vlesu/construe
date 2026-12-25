# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_sheet SHARED
  SOURCES
    catalog_bindings.cpp
    develop_commands.cpp
    flat_dxf_commands.cpp
    form_tool_commands.cpp
    host.cpp
    plates_commands.cpp
    round_all_commands.cpp
    sheet_metal.cpp
    sheet_state_commands.cpp
    shell_sheets_commands.cpp
    weld_commands.cpp
    weld_hooks.cpp
    weld_state.cpp
  DEPS
    construe::api
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::io_mesh
    construe::kernel
    construe::sheet
  PRIVATE_DEPS
    construe::api_catalog
    construe::base_ids
    construe::base_util
    construe::doc
    construe::drawing_annotate
    construe::io_sheet
    construe::pmi
    construe::regen
    construe::sketch
)
