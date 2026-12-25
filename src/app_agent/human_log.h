// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/app_agent_export.h"
#include "base_json/json.h"

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

inline constexpr size_t HUMAN_LOG_DEPTH = 500;
inline constexpr int HUMAN_CAMERA_SETTLE_MS = 400;

class CONSTRUE_APP_AGENT_API HumanLog {
public:
    struct Target {
        std::string kind, body, name;
    };
    void click(int64_t timeMs, const Target& target, const std::optional<std::array<double, 3>>& point, const std::string& button);
    void selection(int64_t timeMs, const std::vector<Target>& items);
    void camera(int64_t timeMs, const std::array<double, 3>& direction, const std::array<double, 3>& up, const std::array<double, 3>& center,
                double scale, bool perspective);
    Json query(int64_t nowMs, std::optional<double> seconds, size_t limit) const;
    size_t size() const { return records_.size(); }

private:
    void push(Json r);
    std::deque<Json> records_;
};

}
