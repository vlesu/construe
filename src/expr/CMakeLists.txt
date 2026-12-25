# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(expr SHARED
  SOURCES
    expr.cpp
    variables.cpp
    format.cpp
    contract.cpp
  DEPS
    construe::base_error
  PRIVATE_DEPS
    construe::base_util
)
