# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

add_library(construe_solver_objects OBJECT
  active_set.cpp
  catalog.cpp
  linalg.cpp
  core.cpp
  diagnose.cpp
  drag.cpp
  equations.cpp
  problem.cpp
  sketch_problem.cpp
  system.cpp)
target_include_directories(construe_solver_objects PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_solver_objects PUBLIC construe::base_error construe::base_geom Eigen3::Eigen)
target_compile_definitions(construe_solver_objects PUBLIC EIGEN_MPL2_ONLY PRIVATE CONSTRUE_SOLVER_BUILD)
set_target_properties(construe_solver_objects PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC)
  target_compile_options(construe_solver_objects PRIVATE $<$<CONFIG:Release>:-g>)
endif()

construe_add_module(solver SHARED
  SOURCES
    $<TARGET_OBJECTS:construe_solver_objects>
  DEPS
    construe::base_error
    construe::base_geom
    Eigen3::Eigen
)
target_compile_definitions(construe_solver PUBLIC EIGEN_MPL2_ONLY)

add_library(construe_solver_internal STATIC $<TARGET_OBJECTS:construe_solver_objects>)
target_include_directories(construe_solver_internal PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_solver_internal PUBLIC construe::base_error construe::base_geom Eigen3::Eigen)
target_compile_definitions(construe_solver_internal PUBLIC EIGEN_MPL2_ONLY)
add_library(construe::solver_internal ALIAS construe_solver_internal)
