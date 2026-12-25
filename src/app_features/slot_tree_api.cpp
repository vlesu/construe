// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/slot_tree_api.h"
#include "app_features/slot_tree.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class SlotSetAdapter final : public detail::SlotSetFwd<SlotSet, app::SlotSet> {
public:
    using detail::SlotSetFwd<SlotSet, app::SlotSet>::SlotSetFwd;
};

class SlotTreeAdapter final : public detail::SlotTreeFwd<SlotTree, app::SlotTree> {
public:
    using detail::SlotTreeFwd<SlotTree, app::SlotTree>::SlotTreeFwd;
};

}

SlotSet::~SlotSet() = default;
std::unique_ptr<SlotSet> createSlotSet() {
    return std::make_unique<SlotSetAdapter>(std::make_unique<app::SlotSet>());
}
std::unique_ptr<SlotSet> createSlotSet(std::vector<app::SlotSpec> specs) {
    return std::make_unique<SlotSetAdapter>(std::make_unique<app::SlotSet>(specs));
}

SlotTree::~SlotTree() = default;
SlotTree* createSlotTree(const QString& name, QWidget* parent) { return detail::adapt<SlotTreeAdapter>(new app::SlotTree(name, parent)); }

}
