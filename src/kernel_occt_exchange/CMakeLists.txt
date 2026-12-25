# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

find_package(OpenCASCADE CONFIG REQUIRED)
set(CONSTRUE_KERNEL_OCCT_EXCHANGE_OCCT_LIBS
  TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKGeomAlgo TKTopAlgo TKShHealing TKDESTEP TKDEIGES TKXCAF TKLCAF TKCAF
  TKCDF TKXSBase TKDE TKService TKV3d)

add_library(construe_kernel_occt_exchange_objects OBJECT
  kernel_occt_exchange.cpp
  occt_exchange.cpp)
target_include_directories(construe_kernel_occt_exchange_objects PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(construe_kernel_occt_exchange_objects PUBLIC construe::kernel
  ${CONSTRUE_KERNEL_OCCT_EXCHANGE_OCCT_LIBS})
target_compile_definitions(construe_kernel_occt_exchange_objects PRIVATE CONSTRUE_KERNEL_OCCT_EXCHANGE_BUILD)
set_target_properties(construe_kernel_occt_exchange_objects PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC)
  set_source_files_properties(kernel_occt_exchange.cpp PROPERTIES COMPILE_OPTIONS $<$<CONFIG:Release>:-g>)
endif()

construe_add_module(kernel_occt_exchange SHARED
  SOURCES
    $<TARGET_OBJECTS:construe_kernel_occt_exchange_objects>
  DEPS
    construe::kernel
  PRIVATE_DEPS
    construe::base_util
    ${CONSTRUE_KERNEL_OCCT_EXCHANGE_OCCT_LIBS}
)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(construe_kernel_occt_exchange PRIVATE LINKER:--exclude-libs,ALL
    LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/kernel_occt_exchange.map)
  set_property(TARGET construe_kernel_occt_exchange APPEND PROPERTY LINK_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/kernel_occt_exchange.map)
endif()
