# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(kernel SHARED
  SOURCES
    profile_check.cpp
    canonical.cpp
    hlr_contour.cpp
    through_all.cpp
    axial_range.cpp
    face_outline.cpp
    nearest_param.cpp
    origins.cpp
    kernel.cpp
    kernel_faults.cpp
    kernel_defaults.cpp
    kernel_sheet.cpp
    profile_build.cpp
    surface_axis.cpp
    tolerances.cpp
    kernel_hlr_select.cpp
  DEPS
    construe::base_error
    construe::base_geom
  PRIVATE_DEPS
    construe::base_ids
)
