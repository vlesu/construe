// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "base_json/json.h"
#include "doc/types.h"

#include <string>
#include <vector>

namespace construe::api {

struct ElementObject {
    std::string kind;
    std::string id;
    std::string name;
};

CONSTRUE_API_API std::vector<ElementObject> deletionDependents(const doc::Element& e, const std::vector<ElementObject>& removed);

}
