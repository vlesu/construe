// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::fcstd::detail {

struct ExprToken {
    enum class Kind { Number, Reference, Pi, Function, Operator, Word, Open, Close, Comma, Question, Colon } kind = Kind::Number;
    std::string text;
    std::string pre;
};

std::optional<std::string> toFreecadExpression(const std::string& ours,
                                               const std::function<std::optional<std::string>(const std::string&)>& variable,
                                               bool trigonometry);

std::optional<std::string> fromFreecadTokens(const std::vector<ExprToken>& tokens);

}
