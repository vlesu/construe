// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/pick_cycle.h"

namespace construe::app {

CycleStep cycleStep(bool samePoint, bool alt, int prevIndex, int count) {
    if (count <= 1 || !(samePoint || alt)) return {0, false};
    const int prev = samePoint ? prevIndex : 0;
    return {(prev + 1) % count, true};
}

int tabStep(int index, int count, bool back) {
    if (count <= 0) return 0;
    return ((index + (back ? -1 : 1)) % count + count) % count;
}

PickTarget instanceLevel(const std::string& path) { return {PickTarget::Kind::None, path, INSTANCE_LEVEL_NAME}; }

bool isInstanceLevel(const PickTarget& t) {
    return t.kind == PickTarget::Kind::None && !t.body.empty() && t.name == INSTANCE_LEVEL_NAME;
}

std::vector<std::string> instanceLevelsOf(const std::string& body) {
    std::vector<std::string> out;
    for (auto slash = body.rfind('/'); slash != std::string::npos && slash > 0; slash = body.rfind('/', slash - 1)) {
        out.push_back(body.substr(0, slash));
    }
    return out;
}

}
