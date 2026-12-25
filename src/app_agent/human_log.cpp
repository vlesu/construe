// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/human_log.h"

namespace construe::app {

namespace {

Json targetJson(const HumanLog::Target& t) { return {{"kind", t.kind}, {"body", t.body}, {"name", t.name}}; }
Json vec(const std::array<double, 3>& v) { return Json::array({v[0], v[1], v[2]}); }

}

void HumanLog::push(Json r) {
    records_.push_back(std::move(r));
    while (records_.size() > HUMAN_LOG_DEPTH) records_.pop_front();
}

void HumanLog::click(int64_t timeMs, const Target& target, const std::optional<std::array<double, 3>>& point, const std::string& button) {
    push({{"time", timeMs}, {"kind", "click"}, {"target", targetJson(target)}, {"point", point ? vec(*point) : Json()}, {"button", button}});
}

void HumanLog::selection(int64_t timeMs, const std::vector<Target>& items) {
    Json a = Json::array();
    for (const auto& t : items) a.push_back(targetJson(t));
    push({{"time", timeMs}, {"kind", "selection"}, {"items", a}});
}

void HumanLog::camera(int64_t timeMs, const std::array<double, 3>& direction, const std::array<double, 3>& up,
                      const std::array<double, 3>& center, double scale, bool perspective) {
    push({{"time", timeMs},
          {"kind", "camera"},
          {"view", {{"direction", vec(direction)}, {"up", vec(up)}, {"center", vec(center)}, {"scale", scale}, {"perspective", perspective}}}});
}

Json HumanLog::query(int64_t nowMs, std::optional<double> seconds, size_t limit) const {
    Json out = Json::array();
    const int64_t from = seconds ? nowMs - int64_t(*seconds * 1000) : INT64_MIN;
    for (const auto& r : records_)
        if (r["time"].get<int64_t>() >= from) out.push_back(r);
    while (out.size() > limit) out.erase(out.begin());
    return out;
}

}
