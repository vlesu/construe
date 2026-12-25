// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_mcp/guide.h"

#include <algorithm>
#include <cctype>

namespace construe::api_mcp {

namespace {

const unsigned char GUIDE[] = {
#include "api_mcp/agent_guide_data.inc"
};

const std::string& text() {
    static const std::string t(reinterpret_cast<const char*>(GUIDE), sizeof(GUIDE));
    return t;
}

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct Section {
    std::string title, body;
};

std::vector<Section> sections() {
    std::vector<Section> out;
    const std::string& t = text();
    size_t pos = 0;
    while ((pos = t.find("## ", pos)) != std::string::npos) {
        if (pos != 0 && t[pos - 1] != '\n') {
            pos += 3;
            continue;
        }
        const size_t eol = t.find('\n', pos);
        size_t next = t.find("\n## ", pos);
        Section s{t.substr(pos + 3, eol - pos - 3), t.substr(pos, (next == std::string::npos ? t.size() : next + 1) - pos)};
        out.push_back(std::move(s));
        if (next == std::string::npos) break;
        pos = next + 1;
    }
    return out;
}

std::string topicList() {
    std::string list = "Topics (construe_help {topic}):";
    for (const auto& s : sections()) list += "\n- " + s.title;
    return list + "\n";
}

}

std::string guideAnswer(const std::string& topic) {
    if (!topic.empty()) return guide(topic);
    const auto all = sections();
    return (all.empty() ? std::string() : all.front().body) + "\n" + topicList();
}

std::vector<std::string> guideTopics() {
    std::vector<std::string> out;
    for (const auto& s : sections()) out.push_back(s.title);
    return out;
}

std::string guide(const std::string& topic) {
    if (topic.empty()) return text();
    for (const auto& s : sections())
        if (lower(s.title) == lower(topic)) return s.body;
    return topicList();
}

}
