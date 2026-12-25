# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(io_mesh SHARED
  SOURCES
    stl.cpp
    mesh_export.cpp
    mesh_formats.cpp
    mesh_appearance.cpp
    mesh_import.cpp
    deflate.cpp
    png_write.cpp
    exchange.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::appearance
    construe::kernel
  PRIVATE_DEPS
    construe::base_util
    construe::expr
)
