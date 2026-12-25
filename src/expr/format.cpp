// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "expr/expr.h"

#include "base_util/number_format.h"

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <numbers>

namespace construe::expr {

namespace {

std::string formatNumber(double v, int precision) {
    char buf[512];
    const double a = std::abs(v);
    if (v == 0.0 || (a >= 1e-6 && a < 1e15)) return fixedTrimmed(v, precision);
    auto r = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::scientific, precision);
    std::string s(buf, r.ptr);
    const size_t e = s.find('e');
    std::string mant = s.substr(0, e);
    trimFractionZeros(mant);
    const int ex = std::atoi(s.c_str() + e + 1);
    return mant + "e" + (ex < 0 ? "-" : "+") + std::to_string(std::abs(ex));
}

bool namedNonGeometric(Dim d) { return d == MASS || d == TIME || d == FORCE || d == PRESSURE; }

std::string unitPower(const char* unit, int k) {
    std::string s = unit;
    if (k != 1) s += "^" + std::to_string(k);
    return s;
}

}

std::string format(const Quantity& q, const DocumentUnits& units, int precision) {
    const Dim d = q.dim;
    if (d.dimensionless()) return formatNumber(q.value, precision);
    if (d == LENGTH)
        return formatNumber(q.value / lengthFactor(units.length), precision) + " " + lengthUnitName(units.length);
    if (d == ANGLE) {
        if (units.angle == AngleUnit::deg) return formatNumber(q.value / (std::numbers::pi / 180.0), precision) + "°";
        return formatNumber(q.value, precision) + " rad";
    }
    if (namedNonGeometric(d)) return formatNumber(q.value / unitSuffixFactor(d), precision) + unitSuffix(d);
    const double f = std::pow(lengthFactor(units.length), d.L) * std::pow(angleFactor(units.angle), d.A);
    std::string suffix;
    auto add = [&](const char* unit, int k) {
        if (k == 0) return;
        if (!suffix.empty()) suffix += "*";
        suffix += unitPower(unit, k);
    };
    add(lengthUnitName(units.length), d.L);
    add(angleUnitName(units.angle), d.A);
    add("kg", d.M);
    add("s", d.T);
    return formatNumber(q.value / f, precision) + " " + suffix;
}

std::string formatPlain(const Quantity& q, const DocumentUnits& units, int precision) {
    if (q.dim == LENGTH) return formatNumber(q.value / lengthFactor(units.length), precision);
    if (q.dim == ANGLE) return formatNumber(q.value / angleFactor(units.angle), precision);
    if (namedNonGeometric(q.dim)) return formatNumber(q.value / unitSuffixFactor(q.dim), precision);
    return formatNumber(q.value, precision);
}

void forEachTemplatePiece(const std::string& t, const std::function<bool(const TemplatePiece&)>& fn) {
    using K = TemplatePiece::Kind;
    std::string text;
    auto flush = [&] {
        if (text.empty()) return;
        fn(TemplatePiece{K::Text, text, text});
        text.clear();
    };
    size_t i = 0;
    while (i < t.size()) {
        const char c = t[i];
        if ((c == '{' || c == '}') && i + 1 < t.size() && t[i + 1] == c) {
            flush();
            fn(TemplatePiece{K::Escape, std::string(1, c), std::string(2, c)});
            i += 2;
            continue;
        }
        if (c == '{') {
            const size_t close = t.find('}', i + 1);
            if (close != std::string::npos) {
                std::string name = t.substr(i + 1, close - i - 1);
                if (!name.empty() && name.find_first_of(" {") == std::string::npos) {
                    flush();
                    if (fn(TemplatePiece{K::Placeholder, std::move(name), t.substr(i, close - i + 1)})) {
                        i = close + 1;
                        continue;
                    }
                }
            }
        }
        text += c;
        ++i;
    }
    flush();
}

PlaceholderName splitPlaceholder(const std::string& p) {
    const size_t colon = p.find(':');
    if (colon == std::string::npos) return {p, std::nullopt};
    return {p.substr(0, colon), p.substr(colon + 1)};
}

namespace {

std::optional<std::string> inchFraction(double x) {
    const double n = std::round(x * SUBST_FRAC_DENOMINATOR);
    if (!(std::abs(x - n / SUBST_FRAC_DENOMINATOR) <= SUBST_INCH_TOL) || std::abs(n) > 1e15) return std::nullopt;
    const long long an = static_cast<long long>(std::abs(n));
    const long long w = an / SUBST_FRAC_DENOMINATOR;
    long long p = an % SUBST_FRAC_DENOMINATOR, q = SUBST_FRAC_DENOMINATOR;
    while (p != 0 && p % 2 == 0 && q % 2 == 0) p /= 2, q /= 2;
    std::string s = n < 0 ? "-" : "";
    if (p == 0) return s + std::to_string(w);
    if (w != 0) s += std::to_string(w) + "-";
    return s + std::to_string(p) + "/" + std::to_string(q);
}

}

std::optional<std::string> formatSubstitution(const Quantity& q, const std::string& fmt) {
    double x = 0;
    if (q.dim == LENGTH) x = q.value / lengthFactor(LengthUnit::in);
    else if (q.dim.dimensionless()) x = q.value;
    else return std::nullopt;
    if (fmt == "num") {
        const double N = std::round((x - 0.060) / 0.013);
        if (N >= 0 && N <= 12 && std::abs(x - (0.060 + 0.013 * N)) <= SUBST_INCH_TOL)
            return "#" + std::to_string(static_cast<int>(N));
    } else if (fmt != "frac") {
        return std::nullopt;
    }
    if (auto f = inchFraction(x)) return f;
    return formatNumber(x, SUBST_PRECISION);
}

std::vector<std::string> templateNames(const std::string& t) {
    std::vector<std::string> out;
    forEachTemplatePiece(t, [&](const TemplatePiece& p) {
        if (p.kind == TemplatePiece::Kind::Placeholder) out.push_back(splitPlaceholder(p.text).name);
        return true;
    });
    return out;
}

std::string renameTemplateReference(const std::string& t, const std::string& from, const std::string& to) {
    std::string out;
    forEachTemplatePiece(t, [&](const TemplatePiece& p) {
        if (p.kind != TemplatePiece::Kind::Placeholder) {
            out += p.raw;
            return true;
        }
        const PlaceholderName n = splitPlaceholder(p.text);
        if (n.name != from) return false;
        out += "{" + to + (n.format ? ":" + *n.format : std::string()) + "}";
        return true;
    });
    return out;
}

std::string substitute(const std::string& t, const VariableTable& table, const DocumentUnits& units) {
    std::string out;
    forEachTemplatePiece(t, [&](const TemplatePiece& p) {
        if (p.kind != TemplatePiece::Kind::Placeholder) {
            out += p.text;
            return true;
        }
        const PlaceholderName n = splitPlaceholder(p.text);
        const VariableEntry* e = n.name.empty() ? nullptr : table.find(n.name);
        if (n.format && *n.format == "seg") {
            if (!e || e->isString() || !e->value.ok()) return false;
            if (e->value->value != 0) out += "-" + formatPlain(*e->value, units, SUBST_PRECISION);
            return true;
        }
        if (n.format && n.format->rfind("pre:", 0) == 0) {
            if (!e || e->isString() || !e->value.ok()) return false;
            if (e->value->value != 0) out += n.format->substr(4) + formatPlain(*e->value, units, SUBST_PRECISION);
            return true;
        }
        if (n.format && n.format->rfind("pick:", 0) == 0) {
            if (!e || e->isString() || !e->value.ok() || !e->value->dim.dimensionless()) return false;
            const double k = e->value->value;
            std::vector<std::string> items{""};
            for (size_t from = 5;;) {
                const size_t bar = n.format->find('|', from);
                items.push_back(n.format->substr(from, bar == std::string::npos ? std::string::npos : bar - from));
                if (bar == std::string::npos) break;
                from = bar + 1;
            }
            if (!(k >= 0 && k < double(items.size()) && k == std::floor(k))) return false;
            out += items[static_cast<size_t>(k)];
            return true;
        }
        if (n.format && *n.format == "word") {
            if (!e || !e->isString()) return false;
            if (!e->text.empty()) out += " " + e->text;
            return true;
        }
        if (n.format) {
            if (!e || e->isString() || !e->value.ok()) return false;
            const auto f = formatSubstitution(*e->value, *n.format);
            if (!f) return false;
            out += *f;
            return true;
        }
        if (e && e->isString()) out += e->text;
        else if (e && e->value.ok()) out += formatPlain(*e->value, units, SUBST_PRECISION);
        else return false;
        return true;
    });
    return out;
}

}
