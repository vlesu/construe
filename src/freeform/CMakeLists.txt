# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(freeform SHARED
  SOURCES
    bindings.cpp
    cage.cpp
    subd.cpp
  DEPS
    construe::base_error
    construe::base_geom
  PRIVATE_DEPS
    construe::base_ids
)

construe_module_key(freeform)
