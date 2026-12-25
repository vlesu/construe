// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "font/font_export.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::font {

inline constexpr double TEXT_CURVE_TOL_REL = 1e-3;
inline constexpr double TEXT_CURVE_TOL_MIN = 1e-4;
inline constexpr int TEXT_APPROX_DEPTH = 10;
inline constexpr double TEXT_LINE_SPACING = 1.6;
inline constexpr double TEXT_BOLD_SHIFT = 0.03;
inline constexpr double TEXT_ITALIC_SLANT = 0.21255656167002213;
inline constexpr double TEXT_UNDERLINE_TOP = 0.15;
inline constexpr double TEXT_UNDERLINE_GAP = 0.1;
inline constexpr double TEXT_UNDERLINE_THICKNESS = 0.07;
inline constexpr double TEXT_BOLD_MAX_MITER = 4;

struct StyleSpan {
    int from = 0, to = 0;
    bool bold = false, italic = false, underline = false;
    bool operator==(const StyleSpan&) const = default;
};

struct Curve2 {
    enum class Kind { Line, Arc, Bezier };
    Kind kind = Kind::Line;
    Point2 a = Point2::Zero(), b = Point2::Zero(), center = Point2::Zero();
    std::vector<Point2> poles;
};

struct PlacedGlyph {
    int font = 0;
    int glyph = 0;
    uint32_t codepoint = 0;
    int line = 0;
    Point2 origin = Point2::Zero();
    double advance = 0;
    double em = 0;
};

struct Layout {
    std::vector<std::vector<Curve2>> contours;
    std::vector<Error> warnings;
    std::vector<PlacedGlyph> glyphs;
};

class Font;
using FontPtr = std::shared_ptr<const Font>;

CONSTRUE_FONT_API void setFontDirectories(std::vector<std::string> dirs);
CONSTRUE_FONT_API std::vector<std::string> fontDirectories();
CONSTRUE_FONT_API std::vector<std::string> defaultFontDirectories();
CONSTRUE_FONT_API void setLicensedFontDirectories(std::vector<std::string> dirs);
CONSTRUE_FONT_API std::vector<std::string> licensedFontDirectories();
inline const std::vector<std::string> EXCLUDED_FONTS = {"DraughtsmanARegular.ttf", "DraughtsmanAItalic.ttf"};
CONSTRUE_FONT_API bool isExcludedFont(const std::string& name);
CONSTRUE_FONT_API std::vector<std::string> availableFonts();
inline const std::vector<std::string> TEXT_DEFAULT_FONTS = {"Sowjetschablone.ttf"};
CONSTRUE_FONT_API void setPreferredFont(std::string name);
CONSTRUE_FONT_API std::string preferredFont();
CONSTRUE_FONT_API std::string defaultFont();
CONSTRUE_FONT_API std::string builtinDefaultFont();
enum class DrawingStandard { Gost, Iso };
inline const std::vector<std::string> DRAWING_DEFAULT_FONTS_GOST = {"OpenGostTypeB-Regular.ttf", "OpenGostTypeA-Regular.ttf"};
inline const std::vector<std::string> DRAWING_DEFAULT_FONTS_ISO = {"osifont-lgpl3fe.ttf"};
CONSTRUE_FONT_API const std::vector<std::string>& drawingDefaultFonts(DrawingStandard s);
CONSTRUE_FONT_API std::string defaultDrawingFont(DrawingStandard s);
CONSTRUE_FONT_API Result<FontPtr> loadFont(const std::string& name);
CONSTRUE_FONT_API Result<FontPtr> parseFont(std::vector<uint8_t> bytes, const std::string& name);

inline const std::vector<std::vector<std::string>> TEXT_FALLBACK_CHAINS = {
    {},
    {"NotoSansSC-GB2312.ttf", "NotoSansSC-Ext.ttf", "NotoSansJP-Kana.ttf", "NotoSansKR-Hangul.ttf"},
};
CONSTRUE_FONT_API int textFallbackVersion();
CONSTRUE_FONT_API const std::vector<std::string>& textFallbackFonts();
inline const std::vector<std::string>& TEXT_FALLBACK_FONTS = textFallbackFonts();
CONSTRUE_FONT_API std::vector<FontPtr> fallbackFonts(int version = textFallbackVersion());

enum class TextAlign { Left, Center, Right };
struct LayoutOptions {
    bool kerning = false;
    TextAlign align = TextAlign::Left;
    bool styleFiles = false;
    bool exactCurves = false;
    bool ligatures = false;
};

CONSTRUE_FONT_API Layout layoutText(const Font& f, const std::string& text, double height, const Point2& anchor,
                                    double angle, const std::vector<StyleSpan>& spans = {},
                                    const std::vector<FontPtr>& fallbacks = {}, const LayoutOptions& options = {});
struct PathPoint {
    Point2 point = Point2::Zero();
    Point2 tangent = Point2(1, 0);
};
struct TextPath {
    double length = 0;
    bool closed = false;
    std::function<PathPoint(double)> at;
    double start = 0;
};
CONSTRUE_FONT_API Layout layoutTextOnPath(const Font& f, const std::string& text, double height, const TextPath& path,
                                          const std::vector<StyleSpan>& spans = {}, const std::vector<FontPtr>& fallbacks = {},
                                          const LayoutOptions& options = {});
struct FileStyle {
    bool bold = false, italic = false;
    bool operator==(const FileStyle&) const = default;
};
CONSTRUE_FONT_API FileStyle fileStyle(const Font& f);
CONSTRUE_FONT_API FontPtr styleFont(const Font& f, bool bold, bool italic);
CONSTRUE_FONT_API double kerning(const Font& f, uint32_t left, uint32_t right);
CONSTRUE_FONT_API bool isCff(const Font& f);
CONSTRUE_FONT_API bool cffCidKeyed(const Font& f);
CONSTRUE_FONT_API int cffCid(const Font& f, int glyph);

CONSTRUE_FONT_API std::optional<double> advanceWidth(const Font& f, uint32_t codepoint);
CONSTRUE_FONT_API int unitsPerEm(const Font& f);
CONSTRUE_FONT_API double capHeight(const Font& f);
CONSTRUE_FONT_API std::string familyName(const Font& f);
CONSTRUE_FONT_API const std::vector<uint8_t>& fontBytes(const Font& f);
CONSTRUE_FONT_API const std::string& fontFileName(const Font& f);
CONSTRUE_FONT_API bool embeddingAllowed(const Font& f);
CONSTRUE_FONT_API int glyphCount(const Font& f);
struct FontMetrics {
    int xMin = 0, yMin = 0, xMax = 0, yMax = 0;
    int ascent = 0, descent = 0;
};
CONSTRUE_FONT_API FontMetrics fontMetrics(const Font& f);
CONSTRUE_FONT_API int glyphAdvance(const Font& f, int glyph);

}
