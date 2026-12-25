// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_util/base_util_export.h"

#include <string>

namespace construe {

CONSTRUE_BASE_UTIL_API std::string canonicalNumber(double value);

CONSTRUE_BASE_UTIL_API std::string fixedTrimmed(double v, int digits);
CONSTRUE_BASE_UTIL_API void trimFractionZeros(std::string& s);
CONSTRUE_BASE_UTIL_API std::string roundTrip(double v);
CONSTRUE_BASE_UTIL_API std::string significantDigits(double v, int digits);

CONSTRUE_BASE_UTIL_API std::string decimalComma(std::string s);

CONSTRUE_BASE_UTIL_API char displayDecimalSeparator();
CONSTRUE_BASE_UTIL_API void setDisplayDecimalSeparator(char c);
class CONSTRUE_BASE_UTIL_API ScopedDecimalSeparator {
public:
    explicit ScopedDecimalSeparator(char c);
    ~ScopedDecimalSeparator();
    ScopedDecimalSeparator(const ScopedDecimalSeparator&) = delete;
    ScopedDecimalSeparator& operator=(const ScopedDecimalSeparator&) = delete;
};
CONSTRUE_BASE_UTIL_API std::string withDecimalSeparator(std::string s);
CONSTRUE_BASE_UTIL_API std::string localizeNumber(const std::string& s);

}
