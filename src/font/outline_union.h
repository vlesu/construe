// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "font/font.h"
#include "font/font_export.h"

#include <optional>
#include <vector>

namespace construe::font {

using Contour = std::vector<Curve2>;

CONSTRUE_FONT_API bool contoursIntersect(const std::vector<Contour>& contours);
CONSTRUE_FONT_API bool contoursIntersect(const std::vector<Contour>& a, const std::vector<Contour>& b);
CONSTRUE_FONT_API std::optional<std::vector<Contour>> unionNonzero(const std::vector<Contour>& contours);
CONSTRUE_FONT_API Contour reversed(const Contour& c);
CONSTRUE_FONT_API double signedArea(const std::vector<Contour>& contours);

}
