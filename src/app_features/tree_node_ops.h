// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "base_error/error.h"
#include "doc/types.h"
#include "base_json/json.h"

#include <QString>

#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

struct TreeNodeOps {
    using Rename = Status (*)(api::Session& s, const std::string& id, const std::string& name);
    using Remove = Status (*)(api::Session& s, const std::string& id);
    Rename rename = nullptr;
    Remove remove = nullptr;
    const char* undoKey = "";
    int removeOrder = 0;
    bool feature = false;
    bool stripPrefixes = false;
};

CONSTRUE_APP_FEATURES_API const TreeNodeOps* treeNodeOps(const QString& kind);
CONSTRUE_APP_FEATURES_API const std::vector<QString>& treeNodeKinds();

struct TreeNodeRef {
    QString kind;
    std::string id;
    QString name;
    bool operator==(const TreeNodeRef& o) const { return kind == o.kind && id == o.id; }
};
struct TreeDeletionPlan {
    std::vector<TreeNodeRef> remove, skipped;
    std::string undoKey;
    bool features = false;
};
CONSTRUE_APP_FEATURES_API TreeDeletionPlan treeDeletionPlan(const std::vector<TreeNodeRef>& selected);
CONSTRUE_APP_FEATURES_API void skipAliveOwnedCuts(TreeDeletionPlan& plan, const doc::Document& d);

CONSTRUE_APP_FEATURES_API std::vector<std::string> elementUsers(const doc::Document& d, const std::string& id);

}
