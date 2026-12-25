// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "version/version_export.h"

#include <string>

namespace construe::version {

CONSTRUE_VERSION_API const char* number();

CONSTRUE_VERSION_API const char* prerelease();

CONSTRUE_VERSION_API std::string full();

}
