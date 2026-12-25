# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(sheet SHARED
  SOURCES
    sheet.cpp
    build.cpp
    perforation.cpp
    corner.cpp
    form.cpp
    recognize.cpp
    shell_sheets.cpp
    tab_slot.cpp
    end_relief.cpp
    plates.cpp
    develop.cpp
    develop_sheets.cpp
    loft.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::kernel
  PRIVATE_DEPS
    construe::base_ids
)

construe_module_key(sheet)
