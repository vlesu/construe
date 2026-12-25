# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

cmake_minimum_required(VERSION 3.25)

project(construe VERSION 0.1.0 LANGUAGES CXX)
set(CONSTRUE_VERSION_PRERELEASE "alpha")
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/prerelease.cmake)
construe_check_prerelease("${CONSTRUE_VERSION_PRERELEASE}")
if(CONSTRUE_VERSION_PRERELEASE STREQUAL "")
  set(CONSTRUE_VERSION_FULL "${PROJECT_VERSION}")
else()
  set(CONSTRUE_VERSION_FULL "${PROJECT_VERSION}-${CONSTRUE_VERSION_PRERELEASE}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(CONSTRUE_BUILD_APP "Build the Qt application and e2e tests" ON)
option(CONSTRUE_BUILD_TESTS "Build unit and conformance tests" ON)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
  set(CONSTRUE_HAVE_TESTS ON)
else()
  set(CONSTRUE_HAVE_TESTS OFF)
endif()

if(MSVC)
  add_compile_options(/utf-8 /permissive- /W4 /EHsc /Zc:__cplusplus /bigobj)
  add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
  option(CONSTRUE_MSVC_ERRORS "gcc/clang: -Werror for the diagnostics that are errors on MSVC" OFF)
  if(CONSTRUE_MSVC_ERRORS)
    add_compile_options(-Werror=narrowing -Werror=vla)
  endif()
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

find_package(Eigen3 CONFIG REQUIRED)
add_compile_definitions(EIGEN_MAX_STATIC_ALIGN_BYTES=0)
find_package(nlohmann_json CONFIG REQUIRED)

include(cmake/ConstrueModule.cmake)
include(cmake/Instrument.cmake)
include(cmake/ReleaseAsserts.cmake)
include(cmake/BuildCache.cmake)
include(cmake/WriteIfChanged.cmake)
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(CMAKE_CXX_COMPILER_LAUNCHER "${Python3_EXECUTABLE}" -I -E "${PROJECT_SOURCE_DIR}/tools/cl_launcher.py"
      ${CONSTRUE_CCACHE_LAUNCHER})
endif()

if(CONSTRUE_BUILD_APP)
  set(construe_qt_test)
  if(CONSTRUE_HAVE_TESTS)
    set(construe_qt_test Test)
  endif()
  find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Network PrintSupport ${construe_qt_test} GuiPrivate)
endif()

include(cmake/ModuleStore.cmake)
add_subdirectory(src)

if(CONSTRUE_BUILD_TESTS AND CONSTRUE_HAVE_TESTS)
  enable_testing()
  find_package(GTest CONFIG REQUIRED)
  include(GoogleTest)
  add_subdirectory(tests)
endif()
