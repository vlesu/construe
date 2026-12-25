// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"

#include <QImage>

#include <string>

namespace construe::api {
class Session;
}

namespace construe::app {

Result<QImage> sheetImage(api::Session& s, const std::string& sheet, int width, int height);

}
