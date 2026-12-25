// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <optional>
#include <span>
#include <string_view>

namespace construe::app {

enum class DisplayStyle { ShadedEdges, Shaded, HiddenRemoved, HiddenDashed, Wireframe, Textured };
CONSTRUE_APP_WIDGETS_API std::span<const DisplayStyle> allDisplayStyles();
CONSTRUE_APP_WIDGETS_API const char* styleName(DisplayStyle s);
CONSTRUE_APP_WIDGETS_API std::optional<DisplayStyle> styleFromName(std::string_view n);

}
