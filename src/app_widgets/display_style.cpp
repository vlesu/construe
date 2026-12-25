// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/display_style.h"

#include <array>

namespace construe::app {

namespace {
constexpr std::array ALL_DISPLAY_STYLES = {DisplayStyle::ShadedEdges, DisplayStyle::Shaded, DisplayStyle::HiddenRemoved,
                                           DisplayStyle::HiddenDashed, DisplayStyle::Wireframe, DisplayStyle::Textured};
}

std::span<const DisplayStyle> allDisplayStyles() { return ALL_DISPLAY_STYLES; }

const char* styleName(DisplayStyle s) {
    switch (s) {
    case DisplayStyle::ShadedEdges: return "shadedEdges";
    case DisplayStyle::Shaded: return "shaded";
    case DisplayStyle::HiddenRemoved: return "hiddenRemoved";
    case DisplayStyle::HiddenDashed: return "hiddenDashed";
    case DisplayStyle::Wireframe: return "wireframe";
    case DisplayStyle::Textured: return "textured";
    }
    return "shadedEdges";
}

std::optional<DisplayStyle> styleFromName(std::string_view n) {
    for (DisplayStyle s : ALL_DISPLAY_STYLES)
        if (n == styleName(s)) return s;
    return std::nullopt;
}

}
