// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/delete_dependents.h"

#include "api/deletion_dependents.h"

namespace construe::app {

std::vector<TreeNodeRef> deletionDependents(const doc::Element& e, const std::vector<TreeNodeRef>& removed) {
    std::vector<api::ElementObject> in;
    for (const auto& n : removed) in.push_back({n.kind.toStdString(), n.id, n.name.toStdString()});
    std::vector<TreeNodeRef> out;
    for (const auto& d : api::deletionDependents(e, in)) out.push_back({QString::fromStdString(d.kind), d.id, QString::fromStdString(d.name)});
    return out;
}

}
