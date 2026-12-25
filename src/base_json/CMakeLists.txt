# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(base_json SHARED
  SOURCES
    json.cpp
  DEPS
    construe::base_error
    nlohmann_json::nlohmann_json
  PRIVATE_DEPS
    construe::base_util
)
