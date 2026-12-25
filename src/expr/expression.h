// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "expr/expr_export.h"
#include "expr/quantity.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::expr {

inline constexpr int USER_CALL_DEPTH_MAX = 64;
inline constexpr double EXPR_EQ_TOL = 1e-9;

struct Node;

class Ast {
public:
    Ast() = default;

private:
    friend struct AstAccess;
    std::shared_ptr<const Node> root_;
};

using EnvValue = std::optional<Result<Quantity>>;
using EnvLookup = std::function<EnvValue(const std::string& name)>;

struct UserFunction {
    std::string name;
    std::vector<std::string> params;
    Ast body;
};
using FunctionLookup = std::function<std::shared_ptr<const UserFunction>(const std::string& name)>;

struct Env : EnvLookup {
    using EnvLookup::EnvLookup;
    Env() = default;
    Env(EnvLookup names, FunctionLookup fns) : EnvLookup(std::move(names)), functions(std::move(fns)) {}
    FunctionLookup functions;
};

CONSTRUE_EXPR_API Result<Ast> parse(const std::string& text);
CONSTRUE_EXPR_API Result<Ast> parseLegacy(const std::string& text);
CONSTRUE_EXPR_API Result<Quantity> evaluate(const Ast& ast, const Env& env, AngleUnit angleUnit);
CONSTRUE_EXPR_API Result<Quantity> evaluateWithLocals(const Ast& ast, const Env& env,
                                                      const std::map<std::string, Quantity>& locals,
                                                      AngleUnit angleUnit);
CONSTRUE_EXPR_API std::vector<std::string> shadowedNames(const Ast& ast, const std::map<std::string, Quantity>& locals,
                                                         const Env& env);
CONSTRUE_EXPR_API Result<Quantity> evaluateField(const std::string& text, Expected expected, const Env& env,
                                                 const DocumentUnits& units);

struct ReferenceOccurrence {
    std::string name;
    int pos = 0;
    bool operator==(const ReferenceOccurrence&) const = default;
};
CONSTRUE_EXPR_API std::vector<ReferenceOccurrence> referenceOccurrences(const Ast& ast);
CONSTRUE_EXPR_API std::vector<std::string> referencesInOrder(const Ast& ast);
CONSTRUE_EXPR_API std::set<std::string> references(const Ast& ast);
CONSTRUE_EXPR_API std::optional<int> referencePosition(const Ast& ast, const std::string& name);
CONSTRUE_EXPR_API int rootPosition(const Ast& ast);
CONSTRUE_EXPR_API std::string renameReference(const std::string& text, const std::string& from, const std::string& to);
CONSTRUE_EXPR_API std::string renameReferences(
    const std::string& text, const std::function<std::optional<std::string>(const std::string& name)>& fn);
CONSTRUE_EXPR_API std::string renameReferencesLegacy(
    const std::string& text, const std::function<std::optional<std::string>(const std::string& name)>& fn);

CONSTRUE_EXPR_API std::string renameQualifier(const std::string& text, const std::string& from, const std::string& to);

CONSTRUE_EXPR_API bool isReservedName(const std::string& name);
CONSTRUE_EXPR_API bool isReservedName9p(const std::string& name);
CONSTRUE_EXPR_API bool isQualifiedName(const std::string& name);
CONSTRUE_EXPR_API std::vector<std::string> builtinFunctionNames();

}
