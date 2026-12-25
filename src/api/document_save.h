// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "api/session_types.h"

#include <functional>
#include <optional>
#include <string>

namespace construe::api {

class Session;

CONSTRUE_API_API Status saveDocumentInBackground(Session& s, const std::optional<std::string>& path,
                                                 std::function<void(const Status&)> done = {});

}
