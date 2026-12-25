// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/units.h"

#include "base_util/charconv.h"
#include "base_util/number_format.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <cctype>
#include <regex>

namespace construe::api {

void convertUnitless(std::string& text, doc::ExprDim dim, const std::string& fromLength, const std::string& fromAngle,
                     const std::string& toLength, const std::string& toAngle) {
    double from = 1, to = 1;
    if (dim == doc::ExprDim::Length) {
        const auto a = expr::parseLengthUnit(fromLength), b = expr::parseLengthUnit(toLength);
        if (!a || !b) return;
        from = expr::lengthFactor(*a), to = expr::lengthFactor(*b);
    } else if (dim == doc::ExprDim::Angle) {
        const auto a = expr::parseAngleUnit(fromAngle), b = expr::parseAngleUnit(toAngle);
        if (!a || !b) return;
        from = expr::angleFactor(*a), to = expr::angleFactor(*b);
    } else {
        return;
    }
    static const std::regex bare(R"(^\s*[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?\s*$)");
    if (from == to || !std::regex_match(text, bare)) return;
    size_t a = 0, b = text.size();
    while (a < b && std::isspace(static_cast<unsigned char>(text[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(text[b - 1]))) --b;
    if (a < b && text[a] == '+') ++a;
    double v = 0;
    parseDouble(text.data() + a, text.data() + b, v);
    text = canonicalNumber(v * from / to);
}

void convertUnitless(std::string& text, doc::ExprDim dim, const doc::Document& from, const doc::Document& to) {
    convertUnitless(text, dim, from.lengthUnit(), from.angleUnit(), to.lengthUnit(), to.angleUnit());
}

}
