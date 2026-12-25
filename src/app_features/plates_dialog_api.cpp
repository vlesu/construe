// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/plates_dialog_api.h"
#include "app_features/plates_dialog.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class PlatesDialogAdapter final : public detail::PlatesDialogFwd<PlatesDialog, app::PlatesDialog> {
public:
    using detail::PlatesDialogFwd<PlatesDialog, app::PlatesDialog>::PlatesDialogFwd;
};

}

PlatesDialog::~PlatesDialog() = default;
PlatesDialog* createPlatesDialog(api::Session& session, QWidget* parent) { return detail::adapt<PlatesDialogAdapter>(new app::PlatesDialog(session, parent)); }

void openPlatesDialog(PlatesDialog& d, const std::string& source, const std::string& assembly) {
    static_cast<app::PlatesDialog*>(d.dialog())->open(source, assembly);
}

}
