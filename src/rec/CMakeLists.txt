# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(rec SHARED
  SOURCES
    recognize.cpp
    rec_base.cpp
    rec_cuts.cpp
    rec_pattern.cpp
    rec_text.cpp
    rec_text_fit.cpp
    rec_loft.cpp
    rec_holes_rev.cpp
    rec_search.cpp
    rec_dedup.cpp
    rec_blend.cpp
    rec_shell.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::kernel
  PRIVATE_DEPS
    construe::base_util
    construe::font
    construe::regen
)
