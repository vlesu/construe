// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <string>

namespace construe::exchange {

std::string zlibCompress(const std::string& data);

}

namespace construe::io {
using construe::exchange::zlibCompress;
}
