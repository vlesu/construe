// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/thread_tolerance.h"

#include "regen/hole_tables.h"

#include <algorithm>
#include <cctype>

namespace construe::regen {

namespace {
struct Field {
    int grade = 0;
    char deviation = 0;
};
bool readField(const std::string& t, size_t& i, Field& f) {
    size_t j = i;
    int g = 0;
    while (j < t.size() && std::isdigit(static_cast<unsigned char>(t[j]))) g = g * 10 + (t[j] - '0'), ++j;
    if (j == i || j >= t.size() || !std::isalpha(static_cast<unsigned char>(t[j])) || g > 99) return false;
    f.grade = g, f.deviation = t[j];
    i = j + 1;
    return true;
}
}

bool threadToleranceValid(const std::string& t, bool internal) {
    size_t i = 0;
    Field pitch, crest;
    if (!readField(t, i, pitch)) return false;
    if (i < t.size()) {
        if (!readField(t, i, crest) || i != t.size()) return false;
        if (crest.deviation != pitch.deviation) return false;
    } else {
        crest = pitch;
    }
    const std::string devs = internal ? "EFGH" : "defgh";
    if (devs.find(pitch.deviation) == std::string::npos) return false;
    if (internal) return pitch.grade >= 4 && pitch.grade <= 9 && crest.grade >= 4 && crest.grade <= 9;
    return pitch.grade >= 3 && pitch.grade <= 10 && (crest.grade == 4 || crest.grade == 6 || crest.grade == 8);
}

const std::vector<std::string>& threadRecommendedTolerances(bool internal) {
    static const std::vector<std::string> external = {"6g", "6h", "6f", "6e", "6d", "5g6g", "5h6h", "7g6g", "7h6h", "7e6e",
                                                      "4h", "3h4h", "4g", "5h4h", "8g", "8e", "9g8g", "9e8e", "4h6h", "8h", "8h6h"};
    static const std::vector<std::string> internalList = {"6H", "5H", "6G", "5G", "7H", "7G", "4H", "8H", "8G", "5H6H"};
    return internal ? internalList : external;
}

std::optional<std::vector<std::string>> threadUnifiedClasses(const std::string& designation, bool internal) {
    std::vector<std::string> all;
    const std::string uns = " UNS";
    if (designation.size() > uns.size() && designation.compare(designation.size() - uns.size(), uns.size(), uns) == 0) {
        all = {"1A", "2A", "3A", "1B", "2B", "3B"};
    } else {
        const auto row = threadSpec(designation);
        if (!row || threadRowSystem(*row) != "unified") return std::nullopt;
        if (row->contains("classes"))
            for (const auto& x : (*row)["classes"]) all.push_back(x.get<std::string>());
    }
    std::vector<std::string> out;
    const char kind = internal ? 'B' : 'A';
    for (const auto& x : all)
        if (!x.empty() && x.back() == kind) out.push_back(x);
    return out;
}

std::optional<std::string> threadToleranceProblem(const std::string& designation, bool metric, const std::string& t, bool internal) {
    if (const auto classes = threadUnifiedClasses(designation, internal)) {
        if (std::find(classes->begin(), classes->end(), t) == classes->end()) return std::string("class");
        return std::nullopt;
    }
    if (!metric) return std::string("not metric");
    if (!threadToleranceValid(t, internal)) return std::string("class");
    return std::nullopt;
}

}
