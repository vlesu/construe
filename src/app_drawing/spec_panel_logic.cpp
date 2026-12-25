// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/spec_panel_logic.h"

#include "app_widgets/messages.h"

namespace construe::app {

QString specSectionLabel(const std::string& section) {
    const std::string key = "ui.spec.section." + section;
    const QString t = text(key);
    return t == QString::fromStdString(key) ? QString::fromStdString(section) : t;
}

bool specOverridable(const std::string& field) {
    return field == "section" || field == "position" || field == "note" || field == "format" || field == "zone";
}

std::vector<nlohmann::ordered_json> specRowsWithOverride(const std::vector<nlohmann::ordered_json>& rows, const std::string& key, const std::string& field,
                                                 const std::optional<nlohmann::ordered_json>& value) {
    std::vector<nlohmann::ordered_json> out;
    bool found = false;
    auto apply = [&](nlohmann::ordered_json& rec) {
        if (value) rec[field] = *value;
        else rec.erase(field);
    };
    for (const auto& r : rows) {
        nlohmann::ordered_json rec = r;
        if (!found && rec.is_object() && rec.value("key", std::string()) == key) {
            found = true;
            apply(rec);
            if (rec.size() == 1) continue;
        }
        out.push_back(std::move(rec));
    }
    if (!found) {
        nlohmann::ordered_json rec{{"key", key}};
        apply(rec);
        if (rec.size() > 1) out.push_back(std::move(rec));
    }
    return out;
}

bool specRowOverridden(const std::vector<nlohmann::ordered_json>& rows, const std::string& key) {
    for (const auto& r : rows)
        if (r.is_object() && r.value("key", std::string()) == key) return r.size() > 1;
    return false;
}

std::vector<nlohmann::ordered_json> specRowsWithout(const std::vector<nlohmann::ordered_json>& rows, const std::string& key) {
    std::vector<nlohmann::ordered_json> out;
    for (const auto& r : rows)
        if (!(r.is_object() && r.value("key", std::string()) == key)) out.push_back(r);
    return out;
}

}
