# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

find_package(Clipper2 CONFIG REQUIRED)
construe_add_module(toolpath SHARED
  SOURCES
    tool_shape.cpp
    moves.cpp
    regions.cpp
    milling.cpp
    surface.cpp
    turning.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::kernel
  PRIVATE_DEPS
    Clipper2::Clipper2
)
