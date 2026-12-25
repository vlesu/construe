// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/develop_dialog_api.h"
#include "app_features/develop_dialog.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class DevelopDialogAdapter final : public detail::DevelopDialogFwd<DevelopDialog, app::DevelopDialog> {
public:
    using detail::DevelopDialogFwd<DevelopDialog, app::DevelopDialog>::DevelopDialogFwd;
};

}

DevelopDialog::~DevelopDialog() = default;
DevelopDialog* createDevelopDialog(api::Session& session, QWidget* parent) { return detail::adapt<DevelopDialogAdapter>(new app::DevelopDialog(session, parent)); }

void openDevelopDialog(DevelopDialog& d, const std::string& source, const std::string& assembly) {
    static_cast<app::DevelopDialog*>(d.dialog())->open(source, assembly);
}

}
