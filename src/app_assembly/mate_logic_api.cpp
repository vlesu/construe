// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/mate_logic_api.h"
#include "app_assembly/mate_logic.h"
#include "app_assembly/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_assembly {

namespace {

class ScreenTurnAdapter final : public detail::ScreenTurnFwd<ScreenTurn, app::ScreenTurn> {
public:
    using detail::ScreenTurnFwd<ScreenTurn, app::ScreenTurn>::ScreenTurnFwd;
};

}

ScreenTurn::~ScreenTurn() = default;
std::unique_ptr<ScreenTurn> createScreenTurn() { return std::make_unique<ScreenTurnAdapter>(std::make_unique<app::ScreenTurn>()); }

}
