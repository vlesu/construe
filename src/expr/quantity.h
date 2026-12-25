// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "expr/expr_export.h"

#include <optional>
#include <string>

namespace construe::expr {

struct Dim {
    int L = 0;
    int A = 0;
    int M = 0;
    int T = 0;
    bool operator==(const Dim&) const = default;
    bool dimensionless() const { return L == 0 && A == 0 && M == 0 && T == 0; }
};

inline constexpr Dim DIMLESS{0, 0};
inline constexpr Dim LENGTH{1, 0};
inline constexpr Dim ANGLE{0, 1};
inline constexpr Dim MASS{0, 0, 1, 0};
inline constexpr Dim TIME{0, 0, 0, 1};
inline constexpr Dim AREA{2, 0};
inline constexpr Dim VOLUME{3, 0};
inline constexpr Dim FORCE{1, 0, 1, -2};
inline constexpr Dim PRESSURE{-1, 0, 1, -2};

CONSTRUE_EXPR_API std::string dimToString(Dim d);
CONSTRUE_EXPR_API std::string dimDigest(Dim d);

struct Quantity {
    double value = 0.0;
    Dim dim;
};

enum class LengthUnit { mm, cm, m, in, ft };
enum class AngleUnit { deg, rad };

struct DocumentUnits {
    LengthUnit length = LengthUnit::mm;
    AngleUnit angle = AngleUnit::deg;
};

CONSTRUE_EXPR_API double lengthFactor(LengthUnit u);
CONSTRUE_EXPR_API double angleFactor(AngleUnit u);
CONSTRUE_EXPR_API const char* lengthUnitName(LengthUnit u);
CONSTRUE_EXPR_API const char* angleUnitName(AngleUnit u);
CONSTRUE_EXPR_API std::optional<LengthUnit> parseLengthUnit(const std::string& s);
CONSTRUE_EXPR_API std::optional<AngleUnit> parseAngleUnit(const std::string& s);
CONSTRUE_EXPR_API std::string unitSuffix(Dim d);
CONSTRUE_EXPR_API double unitSuffixFactor(Dim d);

using Expected = std::optional<Dim>;

}
