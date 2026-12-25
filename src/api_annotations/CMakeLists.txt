# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_annotations SHARED
  SOURCES
    annotations.cpp
    annotation_commands.cpp
    annotation_record.cpp
    catalog_bindings.cpp
  DEPS
    construe::api
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::pmi
    construe::regen
  PRIVATE_DEPS
    construe::api_catalog
    construe::doc
    construe::drawing_annotate
    construe::kernel
    construe::sketch
)
