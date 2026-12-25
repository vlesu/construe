# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_analysis SHARED
  SOURCES
    analysis.cpp
    input.cpp
    results.cpp
    catalog_bindings.cpp
  DEPS
    construe::api
  PRIVATE_DEPS
    construe::api_catalog
    construe::base_util
    construe::doc
    construe::expr
    construe::fea
    construe::femesh
    construe::kernel
    construe::regen
)
