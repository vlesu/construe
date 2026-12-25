# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(version SHARED
  SOURCES
    version.cpp
)
target_compile_definitions(construe_version PRIVATE CONSTRUE_VERSION="${PROJECT_VERSION}"
                           CONSTRUE_VERSION_PRERELEASE="${CONSTRUE_VERSION_PRERELEASE}")
