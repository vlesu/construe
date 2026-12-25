# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

function(construe_check_prerelease label)
  if(label STREQUAL "")
    return()
  endif()
  string(LENGTH "${label}" len)
  if(len GREATER 32 OR NOT label MATCHES "^[A-Za-z][0-9A-Za-z]*(\\.(0|[1-9][0-9]*|[0-9]*[A-Za-z][0-9A-Za-z]*))*$")
    message(FATAL_ERROR "CONSTRUE_VERSION_PRERELEASE \"${label}\": неверная метка предвыпуска (docs/product/modules/app_service.md §2: "
                        "идентификаторы через точку из [0-9A-Za-z], первый — с буквы, числа без ведущих нулей, ≤ 32 символов)")
  endif()
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  construe_check_prerelease("${LABEL}")
endif()
