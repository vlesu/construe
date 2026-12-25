# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_exchange_freecad SHARED
  SOURCES
    catalog_bindings.cpp
    fcstd_commands.cpp
  DEPS
    construe::api
    construe::api_catalog
    construe::base_error
    construe::base_util
    construe::doc
    construe::fcstd
    construe::io_mesh
  PRIVATE_DEPS
    construe::kernel
    construe::regen
    construe::version
)
