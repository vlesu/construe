# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_freeform SHARED
  SOURCES
    forms.cpp
    freeform_commands.cpp
    record_edit.cpp
    catalog_bindings.cpp
  DEPS
    construe::api
    construe::base_error
    construe::base_json
  PRIVATE_DEPS
    construe::api_catalog
    construe::base_geom
    construe::doc
    construe::freeform
    construe::kernel
    construe::regen
)
