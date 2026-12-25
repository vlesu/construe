# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

find_package(OpenCASCADE CONFIG REQUIRED)
set(CONSTRUE_KERNEL_OCCT_OCCT_LIBS
  TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKGeomAlgo TKTopAlgo TKPrim TKBO TKBool TKFillet TKOffset TKMesh
  TKShHealing TKHLR)

add_library(construe_kernel_occt_objects OBJECT
  kernel_occt.cpp
  occt_kernel.cpp
  occt_guard.cpp
  occt_brep.cpp
  occt_hlr.cpp
  occt_section.cpp
  occt_build.cpp
  occt_develop.cpp
  occt_face_blend.cpp
  occt_section_blend.cpp
  occt_heal.cpp
  occt_knurl.cpp)
target_include_directories(construe_kernel_occt_objects PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_kernel_occt_objects PUBLIC construe::kernel construe::base_error construe::base_geom
  construe::base_ids ${CONSTRUE_KERNEL_OCCT_OCCT_LIBS})
target_compile_definitions(construe_kernel_occt_objects PRIVATE CONSTRUE_KERNEL_OCCT_BUILD)
set_target_properties(construe_kernel_occt_objects PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC)
  set_source_files_properties(kernel_occt.cpp PROPERTIES COMPILE_OPTIONS $<$<CONFIG:Release>:-g>)
endif()

construe_add_module(kernel_occt SHARED
  SOURCES
    $<TARGET_OBJECTS:construe_kernel_occt_objects>
  DEPS
    construe::kernel
    construe::base_error
    construe::base_geom
    construe::base_ids
  PRIVATE_DEPS
    ${CONSTRUE_KERNEL_OCCT_OCCT_LIBS}
)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(construe_kernel_occt PRIVATE LINKER:--exclude-libs,ALL
    LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/kernel_occt.map)
  set_property(TARGET construe_kernel_occt APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/kernel_occt.map)
endif()

construe_module_key(kernel_occt)
