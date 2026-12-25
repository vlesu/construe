# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_features SHARED
  SOURCES
    features.cpp
    catalog_bindings.cpp
    elastic_commands.cpp
    elastic_json.cpp
  DEPS
    construe::api
    construe::doc
    construe::elastic
  PRIVATE_DEPS
    construe::api_catalog
    construe::base_util
    construe::kernel
    construe::mold
    construe::regen
    construe::sketch
)
