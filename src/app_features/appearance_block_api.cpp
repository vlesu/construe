// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/appearance_block_api.h"
#include "app_features/appearance_block.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class AppearanceBlockAdapter final : public detail::AppearanceBlockFwd<AppearanceBlock, app::AppearanceBlock> {
public:
    using detail::AppearanceBlockFwd<AppearanceBlock, app::AppearanceBlock>::AppearanceBlockFwd;
};

}

AppearanceBlock::~AppearanceBlock() = default;
AppearanceBlock* createAppearanceBlock(app::PanelModel& model, const char* objectPrefix, QWidget* parent) { return detail::adapt<AppearanceBlockAdapter>(new app::AppearanceBlock(model, objectPrefix, parent)); }

void refreshAppearanceBlocks(QWidget& root) {
    for (app::AppearanceBlock* b : root.findChildren<app::AppearanceBlock*>()) b->refresh();
}

}
