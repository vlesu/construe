// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_util/number_format.h"

#include <atomic>
#include <cassert>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace construe {

std::string canonicalNumber(double value) {
    assert(std::isfinite(value));
    if (value == 0.0) return "0";

    char buf[64];
    auto res = std::to_chars(buf, buf + sizeof(buf), std::abs(value), std::chars_format::scientific);
    assert(res.ec == std::errc());
    std::string_view s(buf, static_cast<size_t>(res.ptr - buf));

    const size_t ePos = s.find('e');
    std::string digits;
    for (char c : s.substr(0, ePos))
        if (c != '.') digits.push_back(c);
    const int exp10 = std::atoi(std::string(s.substr(ePos + 1)).c_str());

    const int k = static_cast<int>(digits.size());
    const int n = exp10 + 1;

    std::string out;
    if (value < 0) out.push_back('-');

    if (k <= n && n <= 21) {
        out += digits;
        out.append(static_cast<size_t>(n - k), '0');
    } else if (0 < n && n <= 21) {
        out += digits.substr(0, static_cast<size_t>(n));
        out.push_back('.');
        out += digits.substr(static_cast<size_t>(n));
    } else if (-6 < n && n <= 0) {
        out += "0.";
        out.append(static_cast<size_t>(-n), '0');
        out += digits;
    } else {
        out.push_back(digits[0]);
        if (k > 1) {
            out.push_back('.');
            out += digits.substr(1);
        }
        out.push_back('e');
        const int e = n - 1;
        out.push_back(e < 0 ? '-' : '+');
        out += std::to_string(std::abs(e));
    }
    return out;
}

}

namespace construe {

void trimFractionZeros(std::string& s) {
    const size_t dot = s.find('.');
    if (dot == std::string::npos) return;
    size_t end = s.size();
    while (end > dot + 1 && s[end - 1] == '0') --end;
    if (end == dot + 1) end = dot;
    s.resize(end);
}

std::string fixedTrimmed(double v, int digits) {
    char buf[512];
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, digits);
    std::string s(buf, r.ec == std::errc() ? r.ptr : buf);
    trimFractionZeros(s);
    if (s == "-0") s = "0";
    return s;
}

std::string roundTrip(double v) {
    if (v == 0) return "0";
    char buf[40];
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::general, 17);
    return std::string(buf, r.ptr);
}

std::string significantDigits(double v, int digits) {
    assert(digits >= 1 && digits <= 17);
    if (v == 0) return "0";
    char buf[40];
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::general, digits);
    return std::string(buf, r.ptr);
}

std::string decimalComma(std::string s) {
    for (char& c : s)
        if (c == '.') c = ',';
    return s;
}

namespace {
std::atomic<char> processSeparator{','};
thread_local char scopedSeparator = 0;
thread_local std::vector<char> outerSeparators;
bool validSeparator(char c) { return c == ',' || c == '.'; }
}

char displayDecimalSeparator() { return scopedSeparator ? scopedSeparator : processSeparator.load(std::memory_order_relaxed); }

void setDisplayDecimalSeparator(char c) {
    if (validSeparator(c)) processSeparator.store(c, std::memory_order_relaxed);
}

ScopedDecimalSeparator::ScopedDecimalSeparator(char c) {
    outerSeparators.push_back(scopedSeparator);
    if (validSeparator(c)) scopedSeparator = c;
}

ScopedDecimalSeparator::~ScopedDecimalSeparator() {
    if (outerSeparators.empty()) return;
    scopedSeparator = outerSeparators.back();
    outerSeparators.pop_back();
}

std::string withDecimalSeparator(std::string s) {
    const char sep = displayDecimalSeparator();
    for (char& c : s)
        if (c == '.') c = sep;
    return s;
}

std::string localizeNumber(const std::string& s) {
    const char sep = displayDecimalSeparator();
    std::string out;
    for (char c : s) {
        if (c == '-') out += "\xE2\x88\x92";
        else if (c == '.') out += sep;
        else out += c;
    }
    return out;
}

}
