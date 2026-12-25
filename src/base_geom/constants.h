// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <numbers>

namespace construe {

inline constexpr double PI = std::numbers::pi;
inline constexpr double TWO_PI = 2 * std::numbers::pi;
inline constexpr double DEG = std::numbers::pi / 180.0;
inline constexpr double RAD_TO_DEG = 180.0 / std::numbers::pi;

}
