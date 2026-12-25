// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/session.h"
#include "api/session_state.h"
#include "api/theme_host.h"

namespace construe::api {

Status SessionState::updateWeld(const std::string& id, const Json& def) {
    if (!owner_) return Error("API_STATE_UNAVAILABLE").with("detail", std::string("welds"));
    return ThemeHost(*owner_).updateWeld(id, def);
}

regen::StatePtr SessionState::weldVirtual() const {
    if (!owner_) return nullptr;
    return ThemeHost(*owner_).weldVirtualState();
}

std::vector<std::pair<const doc::Element*, kernel::MassProperties>> SessionState::weldMasses(const regen::AssemblyState& a) const {
    if (!owner_) return {};
    return ThemeHost(*owner_).weldMasses(a);
}

}
