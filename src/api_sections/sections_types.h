// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"

#include <optional>
#include <string>

namespace construe::api_sections {

struct SectionInfo {
    std::string id, name;
    construe::Json def;
    bool hidden = false;
    std::optional<construe::Error> error;
};

}
