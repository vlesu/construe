// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/errors.h"
#include "api/session_state.h"
#include "base_util/files.h"

#include <filesystem>
#include <string>

namespace construe::api {

inline Result<std::string> outputPath(const SessionState& s, const std::string& p) {
    const std::filesystem::path path = u8path(p);
    if (p.empty() || path.is_absolute()) return p;
    if (!s.path()) return apiError("API_NO_PATH");
    return u8str((u8path(*s.path()).parent_path() / path).lexically_normal());
}

}
