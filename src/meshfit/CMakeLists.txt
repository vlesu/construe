# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(meshfit SHARED
  SOURCES
    surface.cpp
    segment.cpp
    snap.cpp
    topology.cpp
    noise.cpp
    spline.cpp
    meshfit.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::kernel
  PRIVATE_DEPS
    Eigen3::Eigen
)
