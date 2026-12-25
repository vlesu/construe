// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_library/component_candidates.h"

namespace construe::app_library {

bool isComponentKind(const std::string& kind) { return kind == "part" || kind == "body" || kind == "assembly"; }

std::vector<ComponentCandidate> componentCandidates(const std::vector<ComponentCandidate>& all,
                                                    const std::function<bool(const std::string&)>& excluded) {
    std::vector<ComponentCandidate> out;
    for (const auto& e : all)
        if (isComponentKind(e.kind) && !(excluded && excluded(e.id))) out.push_back(e);
    return out;
}

}
