// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <nlohmann/json.hpp>

#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace construe::app {

QString specSectionLabel(const std::string& section);

bool specOverridable(const std::string& field);

std::vector<nlohmann::ordered_json> specRowsWithOverride(const std::vector<nlohmann::ordered_json>& rows, const std::string& key, const std::string& field,
                                                 const std::optional<nlohmann::ordered_json>& value);

bool specRowOverridden(const std::vector<nlohmann::ordered_json>& rows, const std::string& key);

std::vector<nlohmann::ordered_json> specRowsWithout(const std::vector<nlohmann::ordered_json>& rows, const std::string& key);

}
