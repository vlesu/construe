// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "pmi/pmi.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::pmi {

inline constexpr int WELD_DECIMALS = 3;
inline constexpr double WELD_CIRCLE_R = 0.5;

CONSTRUE_PMI_API const Json& weldTypes();
CONSTRUE_PMI_API const Json* weldStandard(const std::string& id);
CONSTRUE_PMI_API const Json* weldTypeInfo(const std::string& standard, const std::string& type);
CONSTRUE_PMI_API bool weldSpotType(const Json& type);
CONSTRUE_PMI_API std::string weldJoining(const Json& w);
CONSTRUE_PMI_API bool weldSeamType(const Json& type);
struct WeldSpotMinimum {
    double s = 0, d = 0;
    double overlapSteel = 0, overlapLight = 0;
    std::optional<double> pitch, rows;
};
CONSTRUE_PMI_API std::optional<WeldSpotMinimum> weldSpotMinimum(const std::string& process, const std::string& group, double s);
CONSTRUE_PMI_API const char* weldRefKey(const Json& w);

CONSTRUE_PMI_API std::optional<std::string> weldCheck(const Json& w);
struct WeldViolation {
    std::string name, detail;
    std::vector<std::string> allowed;
};
CONSTRUE_PMI_API std::optional<WeldViolation> weldViolation(const Json& w);

struct WeldLabelItem {
    enum class Kind { Text, Glyph };
    Kind kind = Kind::Text;
    std::string text;
    std::string glyph;
    bool operator==(const WeldLabelItem&) const = default;
};
struct WeldTexts {
    std::optional<std::string> leg, length, pitch;
    std::optional<std::string> reverseLeg;
    std::optional<std::string> diameter;
    bool noStandard = false;
};
CONSTRUE_PMI_API std::vector<WeldLabelItem> weldLabel(const Json& w, const WeldTexts& texts);
CONSTRUE_PMI_API std::vector<WeldLabelItem> weldReverseLabel(const Json& w, const WeldTexts& texts);
CONSTRUE_PMI_API std::string weldLabelText(const std::vector<WeldLabelItem>& items);
CONSTRUE_PMI_API std::string weldLineText(const Json& w, const WeldTexts& texts);

struct WeldGlyph {
    Glyph glyph;
    double advance = 0;
};
CONSTRUE_PMI_API WeldGlyph weldGlyph(const std::string& kind);
CONSTRUE_PMI_API Glyph weldFlagGlyph(bool withCircle);
CONSTRUE_PMI_API Glyph weldOpenLineGlyph();

CONSTRUE_PMI_API std::vector<std::string> weldIsoSymbols(const Json& type);
struct WeldIsoSide {
    std::vector<std::string> symbols;
    std::string size;
    std::string length;
    std::vector<std::string> contour;
    std::optional<std::string> roughness;
};
struct WeldIso {
    WeldIsoSide arrow;
    std::optional<WeldIsoSide> other;
    bool centered = false;
    bool staggered = false;
    std::string tail;
};
CONSTRUE_PMI_API std::optional<WeldIso> weldIso(const Json& w, const WeldTexts& texts);
CONSTRUE_PMI_API WeldGlyph weldIsoGlyph(const std::string& kind);

}
