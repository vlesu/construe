// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/connection_scheme_api.h"
#include "app_assembly/connection_scheme.h"
#include "app_assembly/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_assembly {

namespace {

class ConnectionSchemeAdapter final : public detail::ConnectionSchemeFwd<ConnectionScheme, app::ConnectionScheme> {
public:
    using detail::ConnectionSchemeFwd<ConnectionScheme, app::ConnectionScheme>::ConnectionSchemeFwd;
};

}

ConnectionScheme::~ConnectionScheme() = default;
ConnectionScheme* createConnectionScheme(api::Session& s, QWidget* parent) { return detail::adapt<ConnectionSchemeAdapter>(new app::ConnectionScheme(s, parent)); }

}
