# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

file(GLOB _module_lists CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
     "${CMAKE_CURRENT_SOURCE_DIR}/*/CMakeLists.txt")
list(SORT _module_lists)
set(CONSTRUE_PREBUILT_DIR "" CACHE PATH "Unpacked records of the module store; empty — build all modules")
set(CONSTRUE_PREBUILT_BIN_DIR "${CMAKE_BINARY_DIR}/bin/Release" CACHE PATH
    "The output folder of the programs where the libraries of the module store records are copied")
if(CONSTRUE_PREBUILT_DIR AND EXISTS "${CONSTRUE_PREBUILT_DIR}/index.txt")
  set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
               "${CONSTRUE_PREBUILT_DIR}/index.txt")
endif()
set(CONSTRUE_MODULES)
foreach(_list IN LISTS _module_lists)
  get_filename_component(_module "${_list}" DIRECTORY)
  if(CONSTRUE_PREBUILT_DIR AND EXISTS "${CONSTRUE_PREBUILT_DIR}/${_module}/import.cmake")
    construe_import_module(${_module})
  else()
    add_subdirectory(${_module})
    construe_module_target(${_module})
  endif()
  list(APPEND CONSTRUE_MODULES ${_module})
endforeach()
set(CONSTRUE_MODULES ${CONSTRUE_MODULES} PARENT_SCOPE)
