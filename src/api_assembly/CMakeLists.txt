# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_assembly SHARED
  SOURCES
    catalog_bindings.cpp
    catalog_assembly_state.cpp
    assembly_state.cpp
    assembly_session.cpp
    assembly_commands.cpp
    context_commands.cpp
    drive_commands.cpp
    elastic_commands.cpp
    frame_commands.cpp
    frame_report.cpp
    mold_commands.cpp
    pattern_commands.cpp
    subassembly_commands.cpp
    xref_commands.cpp
    motion_commands.cpp
    dynamics_commands.cpp
    catalog_motion.cpp
  DEPS
    construe::api
    construe::api_catalog
    construe::base_error
    construe::base_json
    construe::doc
    construe::drawing_cut
    construe::io_mesh
    construe::kernel
    construe::library
    construe::mold
    construe::regen
    construe::regen_assembly
    construe::dynamics
  PRIVATE_DEPS
    construe::base_geom
    construe::elastic
    construe::base_ids
    construe::base_util
    construe::expr
    construe::font
    construe::sheet
    construe::sketch
    construe::solutions
    construe::version
)
