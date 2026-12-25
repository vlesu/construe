# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_variables SHARED
  SOURCES
    variables.cpp
    variable_edit.cpp
    catalog_bindings.cpp
  DEPS
    construe::api
    construe::api_catalog
    construe::base_error
    construe::doc
    construe::expr
  PRIVATE_DEPS
    construe::base_json
    construe::base_util
    construe::library
    construe::regen
    construe::sketch
)
