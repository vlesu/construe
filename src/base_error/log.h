// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/base_error_export.h"

#include <functional>
#include <string_view>

namespace construe::log {

enum class Level { Trace, Debug, Info, Warn, Error };

using Sink = std::function<void(Level, std::string_view)>;

CONSTRUE_BASE_ERROR_API void setSink(Sink sink);
CONSTRUE_BASE_ERROR_API void write(Level level, std::string_view message);

CONSTRUE_BASE_ERROR_API void warn(std::string_view m);
CONSTRUE_BASE_ERROR_API void error(std::string_view m);
CONSTRUE_BASE_ERROR_API void info(std::string_view m);

}
