# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_exchange_brep SHARED
  SOURCES
    catalog_bindings.cpp
    step_commands.cpp
    model_check_commands.cpp
    library_recognize.cpp
  DEPS
    construe::api
    construe::api_catalog
    construe::base_error
    construe::base_geom
    construe::base_util
    construe::kernel
    construe::library
  PRIVATE_DEPS
    construe::api_library
    construe::doc
    construe::regen
    construe::rec
)
