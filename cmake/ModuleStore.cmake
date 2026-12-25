# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

set(CONSTRUE_OWN_MODULES "" CACHE STRING "Module folders built here from the sources, through commas; the rest from the module store")
if(DEFINED CONSTRUE_MODULE_STORE)
  set(_construe_store "${CONSTRUE_MODULE_STORE}")
else()
  set(_construe_store "$ENV{CONSTRUE_MODULE_STORE}")
endif()
set(CONSTRUE_STORE_PREBUILT "" CACHE INTERNAL "The records folder of the module store fetch of the last configuration")

set(_construe_store_tool "${PROJECT_SOURCE_DIR}/tools/module_store.py")
if(CONSTRUE_PREBUILT_DIR)
  message(STATUS "хранилище модулей: задан CONSTRUE_PREBUILT_DIR=${CONSTRUE_PREBUILT_DIR}, без загрузки")
elseif(_construe_store STREQUAL "off")
  message(STATUS "хранилище модулей: CONSTRUE_MODULE_STORE=off — все модули собираются из исходников")
elseif(MSVC AND ("Debug" IN_LIST CMAKE_CONFIGURATION_TYPES OR CMAKE_BUILD_TYPE STREQUAL "Debug"))
  message(WARNING "хранилище модулей: MSVC с конфигурацией Debug — записи хранилища только Release (другая CRT), все "
                  "модули собираются из исходников")
elseif(CONSTRUE_SANITIZE OR CONSTRUE_COVERAGE)
  message(STATUS "хранилище модулей: инструментированная сборка — все модули собираются из исходников")
elseif(NOT EXISTS "${_construe_store_tool}")
  message(STATUS "хранилище модулей: нет ${_construe_store_tool} — все модули собираются из исходников")
else()
  find_package(Python3 COMPONENTS Interpreter)
  if(NOT Python3_Interpreter_FOUND)
    message(WARNING "хранилище модулей: нет Python 3 — все модули собираются из исходников")
  else()
    if(CONSTRUE_PREBUILT_BIN_DIR)
      set(_construe_store_bin "${CONSTRUE_PREBUILT_BIN_DIR}")
    else()
      set(_construe_store_bin "${CMAKE_BINARY_DIR}/bin/Release")
    endif()
    set(_construe_store_dest "${CMAKE_BINARY_DIR}/prebuilt")
    string(REPLACE ";" "," _construe_own "${CONSTRUE_OWN_MODULES}")
    message(STATUS "хранилище модулей: загрузка, здесь собираются: ${_construe_own}")
    execute_process(COMMAND "${Python3_EXECUTABLE}" -I "${_construe_store_tool}" --root "${PROJECT_SOURCE_DIR}" fetch
                            "--own=${_construe_own}" --dest "${_construe_store_dest}" --bin "${_construe_store_bin}"
                    RESULT_VARIABLE _construe_store_rc)
    if(_construe_store_rc EQUAL 0)
      set(CONSTRUE_PREBUILT_DIR "${_construe_store_dest}")
      set(CONSTRUE_STORE_PREBUILT "${_construe_store_dest}" CACHE INTERNAL
          "The records folder of the module store fetch of the last configuration")
      file(STRINGS "${_construe_store_dest}/depends.txt" _construe_store_depends)
      list(TRANSFORM _construe_store_depends PREPEND "${PROJECT_SOURCE_DIR}/")
      set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_construe_store_depends})
    else()
      message(WARNING "хранилище модулей недоступно (tools/module_store.py fetch, код ${_construe_store_rc}) — все "
                      "модули собираются из исходников")
    endif()
  endif()
endif()
