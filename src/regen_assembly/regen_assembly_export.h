// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#if defined(_WIN32)
#  if defined(CONSTRUE_REGEN_ASSEMBLY_BUILD)
#    define CONSTRUE_REGEN_ASSEMBLY_API __declspec(dllexport)
#  elif defined(CONSTRUE_REGEN_ASSEMBLY_SHARED)
#    define CONSTRUE_REGEN_ASSEMBLY_API __declspec(dllimport)
#  else
#    define CONSTRUE_REGEN_ASSEMBLY_API
#  endif
#else
#  define CONSTRUE_REGEN_ASSEMBLY_API __attribute__((visibility("default")))
#endif
