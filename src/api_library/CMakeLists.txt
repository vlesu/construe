# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_library SHARED
  SOURCES
    catalog_catalogs.cpp
    catalog_library.cpp
    catalogs.cpp
    library_api.cpp
    library_recognize.cpp
    parts.cpp
    spring_select.cpp
    thread_tolerance.cpp
  DEPS
    construe::api
    construe::base_error
    construe::base_json
    construe::doc
    construe::kernel
    construe::library
    construe::regen
  PRIVATE_DEPS
    construe::api_catalog
    construe::api_features
    construe::elastic
    construe::drawing_views
    construe::solutions
)
