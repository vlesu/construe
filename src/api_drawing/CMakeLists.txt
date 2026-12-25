# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_drawing SHARED
  SOURCES
    host.cpp
    projection_cache.cpp
    presentation.cpp
    drawings.cpp
    drawing_commands.cpp
    mold_drawing_commands.cpp
    drawing_export_commands.cpp
    specification_commands.cpp
    catalog_drawing.cpp
    catalog_presentation.cpp
  DEPS
    construe::api
    construe::base_error
    construe::base_geom
    construe::base_json
    construe::doc
    construe::drawing_annotate
    construe::drawing_cut
    construe::drawing_views
    construe::font
    construe::io_sheet
    construe::regen
  PRIVATE_DEPS
    construe::api_catalog
    construe::base_util
    construe::expr
    construe::kernel
    construe::sketch
    construe::solutions
)
target_precompile_headers(construe_api_drawing PRIVATE <nlohmann/json.hpp> <Eigen/Core> <Eigen/Geometry> <map> <set> <string> <vector>)
