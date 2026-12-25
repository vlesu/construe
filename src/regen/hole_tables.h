// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/tables.h"

#include "base_json/json.h"

#include <optional>
#include <string>

namespace construe::regen {

std::optional<Json> threadSystemRow(const std::string& system, double d);
bool threadExternalOnly(const std::string& designation);

std::optional<double> threadRowGaugeTol(const Json& row);
std::optional<double> threadRowWorkLength(const Json& row);
double threadTapDrill(double d, double P);

}
