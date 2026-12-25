# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(femesh SHARED
  SOURCES
    predicates.cpp
    surface.cpp
    tetra.cpp
    femesh.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::kernel
  PRIVATE_DEPS
    construe::base_util
    Eigen3::Eigen
)
