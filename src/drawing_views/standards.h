// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "doc/types.h"
#include "drawing_views/build.h"
#include "drawing_views/drawing_views_export.h"
#include "drawing_views/graphics.h"
#include "font/font.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {
namespace contract {

inline constexpr std::array<const char*, 4> DRAWING_STANDARD_KEYS{"gost", "iso", "ansi", "gb"};

enum class DrawingKind { Gost, Iso, Ansi, Gb };
CONSTRUE_DRAWING_VIEWS_API DrawingKind drawingKind(const doc::Element& drawing);
CONSTRUE_DRAWING_VIEWS_API font::DrawingStandard drawingStandard(const doc::Element& drawing);

enum class ProjectionMethod { First, Third };
CONSTRUE_DRAWING_VIEWS_API ProjectionMethod projectionMethod(const doc::Element& drawing);
CONSTRUE_DRAWING_VIEWS_API bool projectionFixed(const doc::Element& drawing);

CONSTRUE_DRAWING_VIEWS_API void setPreferredDrawingFont(font::DrawingStandard s, std::string name);
CONSTRUE_DRAWING_VIEWS_API std::string drawingFontFor(font::DrawingStandard s);
CONSTRUE_DRAWING_VIEWS_API std::string drawingFont(const doc::Element& drawing);

class CONSTRUE_DRAWING_VIEWS_API DrawingFontScope {
public:
    explicit DrawingFontScope(std::string font);
    ~DrawingFontScope();
    DrawingFontScope(const DrawingFontScope&) = delete;
    DrawingFontScope& operator=(const DrawingFontScope&) = delete;
};
CONSTRUE_DRAWING_VIEWS_API void applyDrawingFont(std::vector<Primitive>& prims, const std::string& font);

CONSTRUE_DRAWING_VIEWS_API const std::vector<std::string>& sheetFormats();
CONSTRUE_DRAWING_VIEWS_API const std::vector<std::string>& standardScales();
CONSTRUE_DRAWING_VIEWS_API std::optional<std::string> fixedOrientation(const doc::Element& drawing, const doc::Sheet& sheet);

}
using namespace contract;
}
