// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "expr/expr.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <functional>
#include <unordered_map>

namespace construe::expr {

namespace {

std::string lastSegment(const std::string& name) {
    const size_t dot = name.rfind('.');
    return dot == std::string::npos ? name : name.substr(dot + 1);
}

EnvValue entryValue(const VariableEntry& e) {
    if (e.isString()) return Result<Quantity>(Error("EXPR_TYPE").with("text", e.text));
    if (e.isFunction()) return Result<Quantity>(Error("EXPR_TYPE").with("actual", std::string("function")));
    if (e.value.ok()) return Result<Quantity>(e.value.value());
    Error err("EXPR_DEPENDS_ON_ERROR");
    const std::string* root =
        e.value.error().code == "EXPR_DEPENDS_ON_ERROR" ? e.value.error().stringParam("name") : nullptr;
    err.with("name", root ? *root : e.name);
    return Result<Quantity>(err);
}

std::string entryDigest(const VariableEntry& e) {
    if (e.isFunction()) return "F:" + e.text;
    if (e.isString()) return "S:" + e.text;
    if (!e.value.ok()) return "E:" + e.value.error().code;
    char buf[40];
    auto r = std::to_chars(buf, buf + sizeof buf, e.value->value);
    return std::string(buf, r.ptr) + dimDigest(e.value->dim);
}

}

std::string functionSignature(const std::string& name, const std::vector<std::string>& params) {
    std::string out = name + "(";
    for (size_t i = 0; i < params.size(); ++i) out += (i ? ", " : "") + params[i];
    return out + ")";
}

std::optional<FunctionName> parseFunctionName(const std::string& text) {
    auto isIdentStart = [](char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; };
    auto isIdent = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
    size_t i = 0;
    auto ws = [&] {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    };
    auto ident = [&]() -> std::optional<std::string> {
        ws();
        if (i >= text.size() || static_cast<unsigned char>(text[i]) >= 0x80 || !isIdentStart(text[i])) return std::nullopt;
        const size_t b = i;
        while (i < text.size() && static_cast<unsigned char>(text[i]) < 0x80 && isIdent(text[i])) ++i;
        return text.substr(b, i - b);
    };
    FunctionName out;
    auto name = ident();
    if (!name) return std::nullopt;
    out.name = *name;
    ws();
    if (i >= text.size() || text[i] != '(') return std::nullopt;
    ++i;
    while (true) {
        auto p = ident();
        if (!p) return std::nullopt;
        out.params.push_back(*p);
        ws();
        if (i < text.size() && text[i] == ',') {
            ++i;
            continue;
        }
        if (i < text.size() && text[i] == ')') {
            ++i;
            break;
        }
        return std::nullopt;
    }
    ws();
    if (i != text.size()) return std::nullopt;
    return out;
}

const VariableEntry* VariableTable::find(const std::string& name) const {
    if (isReservedName(lastSegment(name))) return nullptr;
    for (const auto& e : entries)
        if (e.name == name) return &e;
    return nullptr;
}

Env VariableTable::env() const {
    auto copy = std::make_shared<std::vector<VariableEntry>>(entries);
    auto index = std::make_shared<std::unordered_map<std::string, size_t>>();
    for (size_t i = 0; i < copy->size(); ++i) index->emplace((*copy)[i].name, i);
    auto names = [copy, index](const std::string& name) -> EnvValue {
        if (isReservedName(lastSegment(name))) return std::nullopt;
        auto it = index->find(name);
        if (it == index->end()) return std::nullopt;
        return entryValue((*copy)[it->second]);
    };
    auto functions = [copy, index](const std::string& name) -> std::shared_ptr<const UserFunction> {
        auto it = index->find(name);
        return it == index->end() ? nullptr : (*copy)[it->second].function;
    };
    return Env(names, functions);
}

namespace {

Quantity convertToDocument(Quantity q, const VariableInput::Convert& c, LengthUnit length, AngleUnit angle) {
    if (q.dim.dimensionless() && c.like == LENGTH && length != c.units.length) return {q.value * lengthFactor(length), LENGTH};
    if (q.dim.dimensionless() && c.like == ANGLE && angle != c.units.angle) return {q.value * angleFactor(angle), ANGLE};
    if (q.dim == LENGTH && c.like.dimensionless() && length != c.units.length) return {q.value / lengthFactor(c.units.length), {}};
    if (q.dim == ANGLE && c.like.dimensionless() && angle != c.units.angle) return {q.value / angleFactor(c.units.angle), {}};
    return q;
}

}

VariableTable evaluateVariables(const std::vector<VariableInput>& vars, const DocumentUnits& units) {
    const size_t n = vars.size();
    VariableTable table;
    table.entries.resize(n);
    std::vector<bool> hasError(n, false), ownError(n, false), done(n, false);
    std::vector<std::optional<Ast>> asts(n);

    auto setError = [&](size_t i, Error e, bool own) {
        table.entries[i].value = std::move(e);
        hasError[i] = true;
        ownError[i] = own;
        done[i] = true;
    };

    std::unordered_map<std::string, size_t> byName;
    for (size_t i = 0; i < n; ++i) {
        table.entries[i].id = vars[i].id;
        table.entries[i].name = vars[i].name;
        table.entries[i].type = vars[i].type;
        if (!isReservedName(lastSegment(vars[i].name))) byName.emplace(vars[i].name, i);
    }
    auto resolve = [&](size_t i, const std::string& r) -> std::string {
        const std::string& S = vars[i].scope;
        if (S.empty()) return r;
        if (!isQualifiedName(r)) return S + r;
        return byName.count(S + r) ? S + r : r;
    };

    for (size_t i = 0; i < n; ++i) {
        auto& e = table.entries[i];
        if (vars[i].fixed) {
            e.type = vars[i].fixed->type;
            e.value = vars[i].fixed->value;
            e.text = vars[i].fixed->text;
            e.textList = vars[i].fixed->textList;
            e.function = vars[i].fixed->function;
            done[i] = true;
            if (!e.isString() && !e.isFunction() && !e.value.ok()) {
                hasError[i] = true;
                ownError[i] = e.value.error().code != "EXPR_DEPENDS_ON_ERROR";
            }
            continue;
        }
        if (vars[i].type == VarType::String) {
            if (isReservedName(lastSegment(vars[i].name))) continue;
            e.text = vars[i].expression;
            e.value = Error("EXPR_TYPE").with("expected", std::string("number")).with("actual", std::string("string"));
            done[i] = true;
        }
        if (vars[i].type == VarType::List && vars[i].textValues) {
            e.textList = true;
            if (isReservedName(lastSegment(vars[i].name))) continue;
            const auto& vs = vars[i].values;
            if (std::find(vs.begin(), vs.end(), vars[i].expression) == vs.end()) continue;
            e.text = vars[i].expression;
            e.value = Error("EXPR_TYPE").with("expected", std::string("number")).with("actual", std::string("string"));
            done[i] = true;
        }
    }
    for (size_t i = 0; i < n; ++i) {
        if (done[i] || vars[i].type != VarType::List) continue;
        const auto& vs = vars[i].values;
        if (std::find(vs.begin(), vs.end(), vars[i].expression) == vs.end()) {
            Error e("EXPR_NOT_IN_LIST");
            e.with("name", vars[i].name);
            setError(i, e, true);
        }
    }
    for (size_t i = 0; i < n; ++i) {
        if (done[i]) continue;
        if (vars[i].type == VarType::String) continue;
        if (vars[i].type == VarType::List && vars[i].textValues) continue;
        auto a = parse(vars[i].expression);
        if (!a) setError(i, a.error(), true);
        else asts[i] = *a;
    }
    for (size_t i = 0; i < n; ++i) {
        if (done[i]) continue;
        std::optional<std::string> reserved;
        if (isReservedName(lastSegment(vars[i].name))) reserved = vars[i].name;
        for (const auto& p : vars[i].params)
            if (!reserved && isReservedName(p)) reserved = p;
        if (reserved) {
            Error e("EXPR_RESERVED_NAME");
            e.with("name", *reserved);
            setError(i, e, true);
        }
    }
    auto refsOf = [&](size_t i) {
        std::vector<std::string> out;
        for (const auto& name : referencesInOrder(*asts[i]))
            if (std::find(vars[i].params.begin(), vars[i].params.end(), name) == vars[i].params.end()) out.push_back(name);
        return out;
    };
    std::vector<std::vector<size_t>> deps(n);
    for (size_t i = 0; i < n; ++i) {
        if (!asts[i]) continue;
        for (const auto& name : refsOf(i)) {
            auto it = byName.find(resolve(i, name));
            if (it != byName.end()) deps[i].push_back(it->second);
        }
    }
    for (size_t i = 0; i < n; ++i) {
        if (done[i] || !asts[i]) continue;
        for (const auto& name : refsOf(i)) {
            if (!byName.count(resolve(i, name))) {
                Error e("EXPR_UNKNOWN_NAME");
                e.with("name", name);
                std::optional<int> pos;
                for (const auto& o : referenceOccurrences(*asts[i]))
                    if (!pos && o.name == name) pos = o.pos;
                if (pos) e.with("position", static_cast<double>(*pos));
                setError(i, e, true);
                break;
            }
        }
    }
    std::vector<std::vector<size_t>> sccs;
    {
        std::vector<int> index(n, -1), low(n, 0);
        std::vector<bool> onStack(n, false);
        std::vector<size_t> stack;
        std::vector<std::pair<size_t, size_t>> call;
        int counter = 0;
        for (size_t s0 = 0; s0 < n; ++s0) {
            if (index[s0] >= 0) continue;
            index[s0] = low[s0] = counter++;
            stack.push_back(s0);
            onStack[s0] = true;
            call.push_back({s0, 0});
            while (!call.empty()) {
                auto& [v, k] = call.back();
                if (k < deps[v].size()) {
                    const size_t w = deps[v][k++];
                    if (index[w] < 0) {
                        index[w] = low[w] = counter++;
                        stack.push_back(w);
                        onStack[w] = true;
                        call.push_back({w, 0});
                    } else if (onStack[w]) {
                        low[v] = std::min(low[v], index[w]);
                    }
                    continue;
                }
                const size_t done_v = v;
                call.pop_back();
                if (!call.empty()) low[call.back().first] = std::min(low[call.back().first], low[done_v]);
                if (low[done_v] == index[done_v]) {
                    std::vector<size_t> comp;
                    size_t w;
                    do {
                        w = stack.back();
                        stack.pop_back();
                        onStack[w] = false;
                        comp.push_back(w);
                    } while (w != done_v);
                    sccs.push_back(std::move(comp));
                }
            }
        }
        for (auto& comp : sccs) {
            const bool selfLoop =
                comp.size() == 1 && std::find(deps[comp[0]].begin(), deps[comp[0]].end(), comp[0]) != deps[comp[0]].end();
            if (comp.size() < 2 && !selfLoop) continue;
            std::vector<size_t> sorted = comp;
            std::sort(sorted.begin(), sorted.end());
            std::vector<std::string> names;
            for (size_t v : sorted) names.push_back(vars[v].name);
            for (size_t v : sorted)
                if (!done[v]) {
                    Error e("EXPR_CYCLE");
                    e.with("names", names);
                    setError(v, e, true);
                }
        }
    }
    auto rootOf = [&](size_t u) -> std::string {
        const Error& e = table.entries[u].value.error();
        if (e.code == "EXPR_DEPENDS_ON_ERROR")
            if (const std::string* r = e.stringParam("name")) return *r;
        return vars[u].name;
    };

    constexpr size_t NONE = static_cast<size_t>(-1);
    std::vector<char> anyErr(n, 0);
    std::vector<size_t> firstOwn(n, NONE);
    auto ownCounts = [&](size_t u) { return ownError[u] || (vars[u].fixed && hasError[u]); };
    std::vector<size_t> compOf(n, 0);
    for (size_t c = 0; c < sccs.size(); ++c)
        for (size_t v : sccs[c]) compOf[v] = c;
    for (size_t c = 0; c < sccs.size(); ++c) {
        const auto& comp = sccs[c];
        bool depErr = false;
        size_t depFirst = NONE;
        for (size_t v : comp)
            for (size_t d : deps[v]) {
                if (compOf[d] == c) continue;
                depErr = depErr || anyErr[d];
                depFirst = std::min(depFirst, firstOwn[d]);
            }
        if (comp.size() == 1 && !done[comp[0]]) {
            const size_t v = comp[0];
            if (depErr) {
                const std::string root =
                    depFirst == NONE ? std::string() : (ownError[depFirst] ? vars[depFirst].name : rootOf(depFirst));
                Error e("EXPR_DEPENDS_ON_ERROR");
                e.with("name", root);
                setError(v, e, false);
            } else if (!vars[v].params.empty()) {
                auto f = std::make_shared<UserFunction>();
                f->name = vars[v].name;
                f->params = vars[v].params;
                f->body = *asts[v];
                auto& e = table.entries[v];
                e.function = f;
                e.value = Error("EXPR_TYPE").with("expected", std::string("number")).with("actual", std::string("function"));
                e.text = functionSignature(vars[v].name, vars[v].params) + "=" + vars[v].expression;
                for (size_t d : deps[v]) e.text += "|" + vars[d].name + "=" + entryDigest(table.entries[d]);
                done[v] = true;
            } else {
                const Env env(
                    [&, v](const std::string& name) -> EnvValue {
                        auto it = byName.find(resolve(v, name));
                        if (it == byName.end()) return std::nullopt;
                        return entryValue(table.entries[it->second]);
                    },
                    [&, v](const std::string& name) -> std::shared_ptr<const UserFunction> {
                        auto it = byName.find(resolve(v, name));
                        return it == byName.end() ? nullptr : table.entries[it->second].function;
                    });
                const AngleUnit angle = vars[v].angle.value_or(units.angle);
                auto q = evaluate(*asts[v], env, angle);
                if (q && vars[v].convert) *q = convertToDocument(*q, *vars[v].convert, vars[v].length.value_or(units.length), angle);
                if (q && vars[v].type == VarType::Int) {
                    const double x = q->value;
                    if (!q->dim.dimensionless() || std::abs(x - std::round(x)) > INT_VALUE_TOL) {
                        Error e("EXPR_TYPE");
                        e.with("expected", std::string("int"))
                            .with("actual", q->dim.dimensionless() ? std::string("float") : dimToString(q->dim))
                            .with("position", static_cast<double>(rootPosition(*asts[v])));
                        q = e;
                    } else {
                        q->value = std::round(x);
                    }
                }
                if (!q) setError(v, q.error(), true);
                else {
                    table.entries[v].value = *q;
                    done[v] = true;
                }
            }
        }
        bool err = depErr;
        size_t first = depFirst;
        for (size_t v : comp) {
            err = err || hasError[v];
            if (ownCounts(v)) first = std::min(first, v);
        }
        for (size_t v : comp) anyErr[v] = err, firstOwn[v] = first;
    }
    return table;
}

namespace {
std::vector<char32_t> foldedCodePoints(const std::string& s) {
    std::vector<char32_t> out;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        int n = c < 0x80 ? 0 : (c >> 5) == 0x6 ? 1 : (c >> 4) == 0xE ? 2 : (c >> 3) == 0x1E ? 3 : 0;
        char32_t cp = n == 0 ? c : n == 1 ? (c & 0x1F) : n == 2 ? (c & 0x0F) : (c & 0x07);
        if (n > 0 && i + size_t(n) >= s.size()) n = 0, cp = c;
        for (int k = 1; k <= n; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        if (cp >= 'A' && cp <= 'Z') cp = cp - 'A' + 'a';
        out.push_back(cp);
        i += size_t(n) + 1;
    }
    return out;
}

size_t editDistance(const std::vector<char32_t>& a, const std::vector<char32_t>& b) {
    std::vector<size_t> row(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) row[j] = j;
    for (size_t i = 1; i <= a.size(); ++i) {
        size_t diag = row[0];
        row[0] = i;
        for (size_t j = 1; j <= b.size(); ++j) {
            const size_t up = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, diag + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diag = up;
        }
    }
    return row[b.size()];
}
}

std::vector<std::string> similarNames(const std::string& name, const VariableTable& table, size_t max) {
    const auto a = foldedCodePoints(name);
    std::vector<std::pair<size_t, std::string>> found;
    for (const auto& e : table.entries) {
        if (e.name == name || isReservedName(e.name)) continue;
        const auto b = foldedCodePoints(e.name);
        const size_t d = editDistance(a, b);
        const bool prefix = !a.empty() && !b.empty() &&
                            std::equal(a.begin(), a.begin() + std::min(a.size(), b.size()), b.begin());
        if (d <= size_t(SIMILAR_NAME_DISTANCE) || prefix) found.emplace_back(d, e.name);
    }
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());
    std::vector<std::string> out;
    for (const auto& f : found)
        if (out.size() < max) out.push_back(f.second);
    return out;
}

}
