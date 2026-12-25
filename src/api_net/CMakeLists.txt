# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_net SHARED
  SOURCES
    net_server.cpp
    agent.cpp
    server.cpp
    session_ops.cpp
  DEPS
    construe::base_error
    construe::base_json
  PRIVATE_DEPS
    construe::api
    construe::api_catalog
    construe::api_mcp
    construe::base_geom
    construe::base_util
    construe::doc
    construe::io_mesh
    construe::kernel
    construe::regen
)
