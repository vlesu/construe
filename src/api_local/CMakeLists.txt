# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_local SHARED
  SOURCES
    local_session.cpp
  DEPS
    construe::api
  PRIVATE_DEPS
    construe::kernel_occt
    construe::kernel_occt_exchange
)
