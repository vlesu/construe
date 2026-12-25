// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "regen/regen_export.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace construe::regen {

enum class FeatureStatus { Ok, Warning, Error, Suppressed, RolledBack };
CONSTRUE_REGEN_API const char* featureStatusName(FeatureStatus s);

struct Message {
    bool error = true;
    Error e;
};

struct FeatureResult {
    FeatureStatus status = FeatureStatus::Ok;
    std::vector<Message> messages;
};

struct RegenSummary {
    uint64_t revision = 0;
    std::map<std::string, FeatureResult> features;
};

}
