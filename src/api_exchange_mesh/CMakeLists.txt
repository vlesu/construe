# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_exchange_mesh SHARED
  SOURCES
    catalog_bindings.cpp
    mesh.cpp
    mesh_commands.cpp
    mesh_export_commands.cpp
    mesh_library.cpp
  DEPS
    construe::api
    construe::api_catalog
    construe::base_error
    construe::base_util
    construe::io_mesh
    construe::kernel
    construe::library
    construe::printprep
  PRIVATE_DEPS
    construe::api_library
    construe::appearance
    construe::doc
    construe::drawing_annotate
    construe::meshfit
    construe::pmi
    construe::regen
    construe::sheet
)
