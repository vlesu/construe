// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::kernel {

std::optional<std::string> shellResultDefect(const Kernel& k, const Shape& body, const Shape& res, const std::vector<int>& removeFaces,
                                             double t, bool outward);

}
