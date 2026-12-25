// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/app_assembly_export.h"

#include <optional>
#include <string>
#include <vector>

class QDialog;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app_assembly {

CONSTRUE_APP_ASSEMBLY_API QDialog* createDriveDialog(api::Session& s, const std::vector<std::string>& shafts,
                                                     const std::optional<std::string>& editing, QWidget* parent = nullptr);

}
