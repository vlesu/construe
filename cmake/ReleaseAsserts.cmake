# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

option(CONSTRUE_RELEASE_ASSERTS "Release keeps assert(): NDEBUG is not defined" ON)
if(CONSTRUE_RELEASE_ASSERTS)
  foreach(_flags CMAKE_CXX_FLAGS_RELEASE CMAKE_C_FLAGS_RELEASE CMAKE_CXX_FLAGS_RELWITHDEBINFO CMAKE_C_FLAGS_RELWITHDEBINFO)
    string(REGEX REPLACE "(^| )[/-]DNDEBUG( |$)" " " ${_flags} "${${_flags}}")
  endforeach()
endif()
if(NOT CONSTRUE_INSTRUMENTED)
  add_compile_definitions($<$<NOT:$<CONFIG:Debug>>:CONSTRUE_OPTIMIZED_BUILD>)
endif()
