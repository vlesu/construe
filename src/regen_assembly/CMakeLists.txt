# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(regen_assembly SHARED
  SOURCES
    mates.cpp
    mate_drive.cpp
    mate_refs.cpp
    mate_start.cpp
    mate_equations.cpp
    mate_cam.cpp
    mate_three.cpp
    mate_distance.cpp
    mate_pull.cpp
    mate_coinc.cpp
    mate_general.cpp
    mate_gear.cpp
    mate_kinematics.cpp
    mate_dynamics.cpp
    motion.cpp
    motion_collisions.cpp
    instance_patterns.cpp
    install.cpp
    flex_measure.cpp
  DEPS
    construe::base_error
    construe::base_geom
    construe::base_ids
    construe::base_json
    construe::base_util
    construe::doc
    construe::drive
    construe::expr
    construe::kernel
    construe::regen
  PRIVATE_DEPS
    construe::solver
)

construe_module_key(regen_assembly)
