# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(io_sheet SHARED
  SOURCES
    sheet_export.cpp
    sheet_dxf.cpp
    dxf_writer.cpp
    dxf_binary.cpp
    flat_dxf.cpp
    deflate.cpp
    file_write.cpp
    vector_geom.cpp
    vector_dxf_read.cpp
    vector_svg_read.cpp
    vector_write.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::drawing_views
    construe::kernel
  PRIVATE_DEPS
    construe::appearance
    construe::base_util
)
