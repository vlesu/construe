# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(fea SHARED
  SOURCES
    element.cpp
    solve.cpp
    results.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::femesh
  PRIVATE_DEPS
    construe::base_util
    Eigen3::Eigen
)
