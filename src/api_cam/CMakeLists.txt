# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(api_cam SHARED
  SOURCES
    cam.cpp
    catalog_bindings.cpp
  DEPS
    construe::api
    construe::io_mesh
  PRIVATE_DEPS
    construe::api_catalog
    construe::base_util
    construe::cam
    construe::cutsim
    construe::doc
    construe::kernel
    construe::regen
    construe::toolpath
)
