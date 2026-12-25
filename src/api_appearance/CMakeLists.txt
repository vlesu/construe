# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_appearance SHARED
  SOURCES
    appearance.cpp
    catalog_bindings.cpp
  DEPS
    construe::api
    construe::appearance
    construe::base_error
    construe::base_json
  PRIVATE_DEPS
    construe::api_catalog
    construe::base_geom
    construe::base_ids
    construe::doc
    construe::io_mesh
    construe::kernel
    construe::regen
)
