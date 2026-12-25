// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_features/tree_node_ops.h"
#include "doc/types.h"
#include "base_json/json.h"

#include <vector>

namespace construe::app {

CONSTRUE_APP_FEATURES_API std::vector<TreeNodeRef> deletionDependents(const doc::Element& e, const std::vector<TreeNodeRef>& removed);

}
