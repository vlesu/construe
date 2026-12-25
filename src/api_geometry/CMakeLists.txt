# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_geometry SHARED
  SOURCES
    geometry.cpp
    catalog_bindings.cpp
    measure.cpp
    selection.cpp
    chain.cpp
  DEPS
    construe::api
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::base_util
    construe::drive
    construe::gear
    construe::io_mesh
    construe::kernel
    construe::regen
    construe::sheet
  PRIVATE_DEPS
    construe::api_catalog
    construe::doc
    construe::expr
    construe::sketch
    Eigen3::Eigen
)
