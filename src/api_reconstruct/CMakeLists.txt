# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_reconstruct SHARED
  SOURCES
    catalog_bindings.cpp
    reconstruct_commands.cpp
    reconstruction.cpp
  DEPS
    construe::api
    construe::api_catalog
    construe::base_error
    construe::base_geom
    construe::doc
  PRIVATE_DEPS
    construe::api_elements
    construe::api_features
    construe::api_sketch
    construe::base_json
    construe::base_util
    construe::expr
    construe::kernel
    construe::rec
    construe::regen
    construe::sketch
)
