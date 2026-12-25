// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "expr/expr_export.h"
#include "expr/expression.h"
#include "expr/quantity.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::expr {

inline constexpr double INT_VALUE_TOL = 1e-9;
inline constexpr int SUBST_PRECISION = 6;
inline constexpr int SUBST_FRAC_DENOMINATOR = 64;
inline constexpr double SUBST_INCH_TOL = 1e-6;
inline constexpr int SIMILAR_NAME_DISTANCE = 2;

enum class VarType { Float, Int, String, List };
CONSTRUE_EXPR_API const char* varTypeName(VarType t);
CONSTRUE_EXPR_API std::optional<VarType> parseVarType(const std::string& s);

struct CONSTRUE_EXPR_API VariableEntry {
    std::string id;
    std::string name;
    VarType type = VarType::Float;
    Result<Quantity> value = Error("EXPR_SYNTAX");
    std::string text;
    bool textList = false;
    std::shared_ptr<const UserFunction> function;
    bool isString() const;
    bool isFunction() const;
};

struct VariableInput {
    std::string id;
    std::string name;
    std::string expression;
    VarType type = VarType::Float;
    std::vector<std::string> values;
    std::string scope;
    std::optional<VariableEntry> fixed;
    std::optional<AngleUnit> angle;
    bool textValues = false;
    std::vector<std::string> params;
    std::optional<LengthUnit> length;
    struct Convert {
        DocumentUnits units;
        Dim like;
    };
    std::optional<Convert> convert;
};

class CONSTRUE_EXPR_API VariableTable {
public:
    std::vector<VariableEntry> entries;

    const VariableEntry* find(const std::string& name) const;
    Env env() const;
};

CONSTRUE_EXPR_API VariableTable evaluateVariables(const std::vector<VariableInput>& variables,
                                                  const DocumentUnits& units);

CONSTRUE_EXPR_API std::string functionSignature(const std::string& name, const std::vector<std::string>& params);
struct FunctionName {
    std::string name;
    std::vector<std::string> params;
};
CONSTRUE_EXPR_API std::optional<FunctionName> parseFunctionName(const std::string& text);

CONSTRUE_EXPR_API std::vector<std::string> similarNames(const std::string& name, const VariableTable& table,
                                                        size_t max = 3);

CONSTRUE_EXPR_API std::string format(const Quantity& q, const DocumentUnits& units, int precision);
CONSTRUE_EXPR_API std::string formatPlain(const Quantity& q, const DocumentUnits& units, int precision);

struct TemplatePiece {
    enum class Kind { Text, Escape, Placeholder } kind = Kind::Text;
    std::string text;
    std::string raw;
};
CONSTRUE_EXPR_API void forEachTemplatePiece(const std::string& templ,
                                            const std::function<bool(const TemplatePiece&)>& fn);
struct PlaceholderName {
    std::string name;
    std::optional<std::string> format;
};
CONSTRUE_EXPR_API PlaceholderName splitPlaceholder(const std::string& placeholder);
CONSTRUE_EXPR_API std::optional<std::string> formatSubstitution(const Quantity& q, const std::string& format);
CONSTRUE_EXPR_API std::string substitute(const std::string& templ, const VariableTable& table,
                                         const DocumentUnits& units);
CONSTRUE_EXPR_API std::vector<std::string> templateNames(const std::string& templ);
CONSTRUE_EXPR_API std::string renameTemplateReference(const std::string& templ, const std::string& from,
                                                      const std::string& to);

}
