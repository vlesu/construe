// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "sketch/data.h"

#include <string>
#include <vector>

namespace construe::sketch {

CONSTRUE_SKETCH_API std::vector<std::string> refKindNames(const SketchData& s, const std::vector<std::string>& refs);
CONSTRUE_SKETCH_API std::vector<std::vector<std::string>> refSignatureNames(const std::string& type);

}
