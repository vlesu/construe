// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <optional>
#include <string>

namespace construe::exchange::dxf {

enum class ValueType { String, Double, Int16, Int32, Int64, Bool, Binary };
ValueType valueType(int code);

std::optional<std::string> toBinary(const std::string& ascii);

}

namespace construe::io {
namespace dxf = construe::exchange::dxf;
}
