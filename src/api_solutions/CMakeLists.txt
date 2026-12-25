# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_solutions SHARED
  SOURCES
    catalog_bindings.cpp
    commands.cpp
    solution_catalog.cpp
  DEPS
    construe::api
    construe::base_error
    construe::base_json
    construe::solutions
  PRIVATE_DEPS
    construe::api_catalog
    construe::doc
    construe::expr
    construe::kernel
    construe::library
    construe::regen
)
