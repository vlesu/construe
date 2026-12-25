// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/shell_sheets_dialog_api.h"
#include "app_features/shell_sheets_dialog.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class ShellSheetsDialogAdapter final : public detail::ShellSheetsDialogFwd<ShellSheetsDialog, app::ShellSheetsDialog> {
public:
    using detail::ShellSheetsDialogFwd<ShellSheetsDialog, app::ShellSheetsDialog>::ShellSheetsDialogFwd;
};

}

ShellSheetsDialog::~ShellSheetsDialog() = default;
ShellSheetsDialog* createShellSheetsDialog(api::Session& session, QWidget* parent) { return detail::adapt<ShellSheetsDialogAdapter>(new app::ShellSheetsDialog(session, parent)); }

void openShellSheetsDialog(ShellSheetsDialog& d, const std::string& source, const std::string& assembly) {
    static_cast<app::ShellSheetsDialog*>(d.dialog())->open(source, assembly);
}

}
