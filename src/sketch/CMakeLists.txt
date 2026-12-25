# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(sketch SHARED
  SOURCES
    data.cpp
    sketch.cpp
    profiles.cpp
    region.cpp
    trim.cpp
    groups.cpp
    primitives.cpp
    offset.cpp
    curves.cpp
    transfer.cpp
    formula_curve.cpp
    spline_edit.cpp
    corner_fillet.cpp
    sketch3d.cpp
    text_path.cpp
    import.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::expr
    construe::solver
    construe::font
  PRIVATE_DEPS
    construe::base_ids
)

construe_module_key(sketch)
