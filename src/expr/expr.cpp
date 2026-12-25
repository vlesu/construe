// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "expr/expr.h"
#include "expr/functions.h"

#include "base_util/charconv.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <string_view>

namespace construe::expr {

std::string dimToString(Dim d) {
    if (d.dimensionless()) return "1";
    std::string s;
    for (const auto& [sym, k] : {std::pair{'L', d.L}, std::pair{'A', d.A}, std::pair{'M', d.M}, std::pair{'T', d.T}}) {
        if (k == 0) continue;
        if (!s.empty()) s += "*";
        s += sym;
        s += "^" + std::to_string(k);
    }
    return s;
}

std::string dimDigest(Dim d) {
    std::string s = "L" + std::to_string(d.L) + "A" + std::to_string(d.A);
    if (d.M != 0) s += "M" + std::to_string(d.M);
    if (d.T != 0) s += "T" + std::to_string(d.T);
    return s;
}

double angleFactor(AngleUnit u) { return u == AngleUnit::deg ? std::numbers::pi / 180.0 : 1.0; }

const char* lengthUnitName(LengthUnit u) {
    switch (u) {
        case LengthUnit::mm: return "mm";
        case LengthUnit::cm: return "cm";
        case LengthUnit::m: return "m";
        case LengthUnit::in: return "in";
        case LengthUnit::ft: return "ft";
    }
    return "mm";
}

const char* angleUnitName(AngleUnit u) { return u == AngleUnit::deg ? "deg" : "rad"; }

namespace {

struct UnitInfo {
    const char* name;
    const char* ru;
    Dim dim;
    double factor;
    bool isNew;
};

const std::vector<UnitInfo>& unitTable() {
    static const std::vector<UnitInfo> units = {
        {"mm", "мм", LENGTH, 1.0, false},
        {"cm", "см", LENGTH, 10.0, false},
        {"m", "м", LENGTH, 1000.0, false},
        {"in", "дюйм", LENGTH, 25.4, false},
        {"ft", "фут", LENGTH, 304.8, false},
        {"km", "км", LENGTH, 1e6, true},
        {"um", "мкм", LENGTH, 0.001, true},
        {"deg", "град", ANGLE, std::numbers::pi / 180.0, false},
        {"rad", "рад", ANGLE, 1.0, false},
        {"g", "г", MASS, 0.001, true},
        {"kg", "кг", MASS, 1.0, true},
        {"t", "т", MASS, 1000.0, true},
        {"lb", "фунт", MASS, 0.45359237, true},
        {"mm2", "мм2", AREA, 1.0, true},
        {"cm2", "см2", AREA, 100.0, true},
        {"m2", "м2", AREA, 1e6, true},
        {"in2", "дюйм2", AREA, 25.4 * 25.4, true},
        {"ft2", "фут2", AREA, 304.8 * 304.8, true},
        {"mm3", "мм3", VOLUME, 1.0, true},
        {"cm3", "см3", VOLUME, 1000.0, true},
        {"m3", "м3", VOLUME, 1e9, true},
        {"in3", "дюйм3", VOLUME, 25.4 * 25.4 * 25.4, true},
        {"l", "л", VOLUME, 1e6, true},
        {"ml", "мл", VOLUME, 1000.0, true},
        {"s", "с", TIME, 1.0, true},
        {"ms", "мс", TIME, 0.001, true},
        {"h", "ч", TIME, 3600.0, true},
        {"N", "Н", FORCE, 1000.0, true},
        {"kN", "кН", FORCE, 1e6, true},
        {"lbf", nullptr, FORCE, 4.4482216152605 * 1000.0, true},
        {"Pa", "Па", PRESSURE, 0.001, true},
        {"kPa", "кПа", PRESSURE, 1.0, true},
        {"MPa", "МПа", PRESSURE, 1000.0, true},
        {"GPa", "ГПа", PRESSURE, 1e6, true},
        {"bar", "бар", PRESSURE, 100.0, true},
        {"psi", nullptr, PRESSURE, 6894.757293168 * 0.001, true},
    };
    return units;
}

const UnitInfo* findUnit(const std::string& s) {
    for (const auto& u : unitTable())
        if (s == u.name) return &u;
    return nullptr;
}

const UnitInfo* suffixUnit(Dim d) {
    static const std::pair<Dim, const char*> suffixes[] = {
        {LENGTH, "mm"}, {ANGLE, "deg"}, {MASS, "kg"}, {AREA, "mm2"}, {VOLUME, "mm3"},
        {TIME, "s"},    {FORCE, "N"},   {PRESSURE, "MPa"},
    };
    for (const auto& [dim, name] : suffixes)
        if (d == dim) return findUnit(name);
    return nullptr;
}

}

std::string unitSuffix(Dim d) {
    const UnitInfo* u = suffixUnit(d);
    return u ? std::string(" ") + u->name : std::string();
}

double unitSuffixFactor(Dim d) {
    const UnitInfo* u = suffixUnit(d);
    return u ? u->factor : 1.0;
}

std::optional<LengthUnit> parseLengthUnit(const std::string& s) {
    for (auto u : {LengthUnit::mm, LengthUnit::cm, LengthUnit::m, LengthUnit::in, LengthUnit::ft})
        if (s == lengthUnitName(u)) return u;
    return std::nullopt;
}

std::optional<AngleUnit> parseAngleUnit(const std::string& s) {
    if (s == "deg") return AngleUnit::deg;
    if (s == "rad") return AngleUnit::rad;
    return std::nullopt;
}

namespace {

enum class Fn {
    Sin, Cos, Tan, Asin, Acos, Atan, Atan2, Sqrt, Abs, Min, Max, Floor, Ceil, Round,
    Sinh, Cosh, Tanh, Asinh, Acosh, Atanh, Exp, Ln, Log10, Log2, Log, Pow, Cbrt, Hypot, Sign, Mod, Trunc, Clamp,
    If,
};

struct FnInfo {
    const char* name;
    Fn fn;
    int minArgs;
    int maxArgs;
    bool since9p;
};

const std::vector<FnInfo>& functionTable() {
    static const std::vector<FnInfo> fns = {
        {"sin", Fn::Sin, 1, 1, false},     {"cos", Fn::Cos, 1, 1, false},     {"tan", Fn::Tan, 1, 1, false},
        {"asin", Fn::Asin, 1, 1, false},   {"acos", Fn::Acos, 1, 1, false},   {"atan", Fn::Atan, 1, 1, false},
        {"atan2", Fn::Atan2, 2, 2, false}, {"sqrt", Fn::Sqrt, 1, 1, false},   {"abs", Fn::Abs, 1, 1, false},
        {"min", Fn::Min, 1, -1, false},    {"max", Fn::Max, 1, -1, false},    {"floor", Fn::Floor, 1, 1, false},
        {"ceil", Fn::Ceil, 1, 1, false},   {"round", Fn::Round, 1, 1, false},
        {"sinh", Fn::Sinh, 1, 1, true},    {"cosh", Fn::Cosh, 1, 1, true},    {"tanh", Fn::Tanh, 1, 1, true},
        {"asinh", Fn::Asinh, 1, 1, true},  {"acosh", Fn::Acosh, 1, 1, true},  {"atanh", Fn::Atanh, 1, 1, true},
        {"exp", Fn::Exp, 1, 1, true},      {"ln", Fn::Ln, 1, 1, true},        {"log10", Fn::Log10, 1, 1, true},
        {"log2", Fn::Log2, 1, 1, true},    {"log", Fn::Log, 2, 2, true},      {"pow", Fn::Pow, 2, 2, true},
        {"cbrt", Fn::Cbrt, 1, 1, true},    {"hypot", Fn::Hypot, 2, -1, true}, {"sign", Fn::Sign, 1, 1, true},
        {"mod", Fn::Mod, 2, 2, true},      {"trunc", Fn::Trunc, 1, 1, true},  {"clamp", Fn::Clamp, 3, 3, true},
        {"if", Fn::If, 3, 3, true},
    };
    return fns;
}

const FnInfo* findFunction(const std::string& s, bool legacy = false) {
    for (const auto& f : functionTable())
        if (s == f.name) return legacy && f.since9p ? nullptr : &f;
    return nullptr;
}

}

double lengthFactor(LengthUnit u) { return findUnit(lengthUnitName(u))->factor; }

std::vector<std::string> builtinFunctionNames() {
    std::vector<std::string> out;
    for (const auto& f : functionTable()) out.push_back(f.name);
    return out;
}

namespace {

bool isLogicalWord(const std::string& s) { return s == "and" || s == "or" || s == "not"; }

}

bool isReservedName(const std::string& name) {
    const UnitInfo* u = findUnit(name);
    return (u != nullptr && !u->isNew) || findFunction(name) != nullptr || name == "pi" || isLogicalWord(name);
}

bool isReservedName9p(const std::string& name) {
    if (isLogicalWord(name)) return true;
    const FnInfo* f = findFunction(name);
    return f != nullptr && f->since9p;
}

bool isQualifiedName(const std::string& name) { return name.find('.') != std::string::npos; }

const char* varTypeName(VarType t) {
    switch (t) {
        case VarType::Float: return "float";
        case VarType::Int: return "int";
        case VarType::String: return "string";
        case VarType::List: return "list";
    }
    return "float";
}

std::optional<VarType> parseVarType(const std::string& s) {
    for (auto t : {VarType::Float, VarType::Int, VarType::String, VarType::List})
        if (s == varTypeName(t)) return t;
    return std::nullopt;
}

enum class NodeKind { Number, Variable, Pi, Unary, Binary, Call, Compare, Logic, UserCall, String };

struct Node {
    NodeKind kind;
    int pos = 0;
    double value = 0.0;
    Dim dim;
    std::string name;
    char op = 0;
    const FnInfo* fn = nullptr;
    std::vector<std::shared_ptr<const Node>> children;
};

namespace {

using NodePtr = std::shared_ptr<const Node>;

enum class Tok { Number, Ident, Op, Rel, LParen, RParen, Comma, End, Str };

struct Token {
    Tok type;
    int pos;
    std::string text;
    double number = 0.0;
    char op = 0;
};

Error syntaxError(int pos, const std::string& expected) {
    Error e("EXPR_SYNTAX");
    e.with("position", static_cast<double>(pos));
    if (!expected.empty()) e.with("expected", expected);
    return e;
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isLetter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

struct RussianUnitMatch {
    const UnitInfo* unit = nullptr;
    size_t bytes = 0;
    int codePoints = 0;
};

RussianUnitMatch matchRussianUnit(const std::string& s, size_t i) {
    RussianUnitMatch best;
    for (const auto& u : unitTable()) {
        if (!u.ru) continue;
        const std::string_view ru(u.ru);
        if (ru.size() <= best.bytes || s.compare(i, ru.size(), ru) != 0) continue;
        const size_t j = i + ru.size();
        if (j < s.size()) {
            const unsigned char n = static_cast<unsigned char>(s[j]);
            if (n >= 0x80 || isLetter(static_cast<char>(n)) || isDigit(static_cast<char>(n)) || n == '_') continue;
        }
        int cps = 0;
        for (const unsigned char b : ru)
            if ((b & 0xC0) != 0x80) ++cps;
        best = {&u, ru.size(), cps};
    }
    return best;
}

Result<std::vector<Token>> lex(const std::string& s, bool legacy) {
    std::vector<Token> out;
    size_t i = 0;
    int cp = 0;
    bool leadingEqAllowed = true;

    auto advance = [&](size_t n) {
        i += n;
        cp += static_cast<int>(n);
    };

    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 0x80) {
            if (out.empty() || out.back().type != Tok::Number) return syntaxError(cp, "");
            const RussianUnitMatch m = matchRussianUnit(s, i);
            if (!m.unit) return syntaxError(cp, "");
            out.push_back(Token{Tok::Ident, cp, m.unit->name});
            i += m.bytes;
            cp += m.codePoints;
            leadingEqAllowed = false;
            continue;
        }
        if (c == ' ' || c == '\t') {
            advance(1);
            continue;
        }
        if (c == '=' && leadingEqAllowed) {
            leadingEqAllowed = false;
            advance(1);
            continue;
        }
        leadingEqAllowed = false;

        const int start = cp;
        if (isDigit(static_cast<char>(c)) || (c == '.' && i + 1 < s.size() && isDigit(s[i + 1]))) {
            size_t j = i;
            while (j < s.size() && isDigit(s[j])) ++j;
            if (j < s.size() && s[j] == '.') {
                if (j + 1 < s.size() && isDigit(s[j + 1])) {
                    ++j;
                    while (j < s.size() && isDigit(s[j])) ++j;
                } else if (j == i) {
                    return syntaxError(start, "digit");
                }
            }
            if (j < s.size() && (s[j] == 'e' || s[j] == 'E')) {
                size_t k = j + 1;
                if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
                if (k < s.size() && isDigit(s[k])) {
                    while (k < s.size() && isDigit(s[k])) ++k;
                    j = k;
                }
            }
            Token t{Tok::Number, start, s.substr(i, j - i)};
            parseDouble(t.text.data(), t.text.data() + t.text.size(), t.number);
            out.push_back(t);
            advance(j - i);
            continue;
        }
        if (isLetter(static_cast<char>(c)) || c == '_') {
            size_t j = i;
            auto identStart = [&](size_t k) { return k < s.size() && (isLetter(s[k]) || s[k] == '_'); };
            while (j < s.size() && (isLetter(s[j]) || isDigit(s[j]) || s[j] == '_')) ++j;
            while (j < s.size() && s[j] == '.' && identStart(j + 1)) {
                ++j;
                while (j < s.size() && (isLetter(s[j]) || isDigit(s[j]) || s[j] == '_')) ++j;
            }
            out.push_back(Token{Tok::Ident, start, s.substr(i, j - i)});
            advance(j - i);
            continue;
        }
        if (c == '"' && !legacy) {
            std::string text;
            size_t j = i + 1;
            int cps = 1;
            bool closed = false;
            while (j < s.size()) {
                const unsigned char d = static_cast<unsigned char>(s[j]);
                if (d == '"') {
                    closed = true;
                    ++j;
                    ++cps;
                    break;
                }
                if (d == '\\') {
                    if (j + 1 < s.size() && (s[j + 1] == '"' || s[j + 1] == '\\')) {
                        text += s[j + 1];
                        j += 2;
                        cps += 2;
                        continue;
                    }
                    return syntaxError(start + cps, "escape");
                }
                text += static_cast<char>(d);
                if ((d & 0xC0) != 0x80) ++cps;
                ++j;
            }
            if (!closed) return syntaxError(start, "\"");
            out.push_back(Token{Tok::Str, start, text});
            i = j;
            cp += cps;
            continue;
        }
        switch (c) {
            case '+': case '-': case '*': case '/': case '^': {
                Token t{Tok::Op, start, std::string(1, static_cast<char>(c))};
                t.op = static_cast<char>(c);
                out.push_back(t);
                advance(1);
                continue;
            }
            case '<': case '>': case '!': case '=': {
                if (legacy) return syntaxError(start, "");
                const bool eq = i + 1 < s.size() && s[i + 1] == '=';
                if ((c == '!' || c == '=') && !eq) return syntaxError(start, c == '=' ? "==" : "!=");
                Token t{Tok::Rel, start, s.substr(i, eq ? 2 : 1)};
                t.op = c == '<' ? (eq ? 'l' : '<') : c == '>' ? (eq ? 'g' : '>') : c == '=' ? '=' : '!';
                out.push_back(t);
                advance(eq ? 2 : 1);
                continue;
            }
            case '(': out.push_back(Token{Tok::LParen, start, "("}); advance(1); continue;
            case ')': out.push_back(Token{Tok::RParen, start, ")"}); advance(1); continue;
            case ',': out.push_back(Token{Tok::Comma, start, ","}); advance(1); continue;
            default: return syntaxError(start, "");
        }
    }
    out.push_back(Token{Tok::End, cp, ""});
    return out;
}

class Parser {
public:
    Parser(std::vector<Token> t, bool legacy) : toks_(std::move(t)), legacy_(legacy) {}

    Result<NodePtr> parseAll() {
        if (peek().type == Tok::End) return syntaxError(peek().pos, "expression");
        auto e = expression();
        if (!e) return e;
        if (peek().type != Tok::End) return syntaxError(peek().pos, "end");
        return e;
    }

private:
    std::vector<Token> toks_;
    size_t p_ = 0;
    bool legacy_ = false;

    const Token& peek() const { return toks_[p_]; }
    const Token& take() { return toks_[p_++]; }
    bool isOp(char c) const { return peek().type == Tok::Op && peek().op == c; }
    bool isWord(const char* w) const { return !legacy_ && peek().type == Tok::Ident && peek().text == w; }

    static NodePtr makeNode(NodeKind kind, char op, int pos, std::vector<NodePtr> children) {
        auto n = std::make_shared<Node>();
        n->kind = kind;
        n->op = op;
        n->pos = pos;
        n->children = std::move(children);
        return n;
    }

    Result<NodePtr> expression() { return legacy_ ? sum() : disjunction(); }

    Result<NodePtr> disjunction() {
        auto l = conjunction();
        if (!l) return l;
        NodePtr left = *l;
        while (isWord("or")) {
            const Token& t = take();
            auto r = conjunction();
            if (!r) return r;
            left = makeNode(NodeKind::Logic, '|', t.pos, {left, *r});
        }
        return left;
    }

    Result<NodePtr> conjunction() {
        auto l = negation();
        if (!l) return l;
        NodePtr left = *l;
        while (isWord("and")) {
            const Token& t = take();
            auto r = negation();
            if (!r) return r;
            left = makeNode(NodeKind::Logic, '&', t.pos, {left, *r});
        }
        return left;
    }

    Result<NodePtr> negation() {
        if (isWord("not")) {
            const Token& t = take();
            auto c = negation();
            if (!c) return c;
            return makeNode(NodeKind::Logic, '~', t.pos, {*c});
        }
        return comparison();
    }

    Result<NodePtr> comparison() {
        auto l = sum();
        if (!l) return l;
        if (peek().type != Tok::Rel) return l;
        const Token& t = take();
        auto r = sum();
        if (!r) return r;
        if (peek().type == Tok::Rel) return syntaxError(peek().pos, "end");
        return makeNode(NodeKind::Compare, t.op, t.pos, {*l, *r});
    }

    static NodePtr makeBinary(char op, int pos, NodePtr l, NodePtr r) {
        auto n = std::make_shared<Node>();
        n->kind = NodeKind::Binary;
        n->op = op;
        n->pos = pos;
        n->children = {std::move(l), std::move(r)};
        return n;
    }

    Result<NodePtr> sum() {
        auto l = product();
        if (!l) return l;
        NodePtr left = *l;
        while (isOp('+') || isOp('-')) {
            const Token& t = take();
            auto r = product();
            if (!r) return r;
            left = makeBinary(t.op, t.pos, left, *r);
        }
        return left;
    }

    Result<NodePtr> product() {
        auto l = unary();
        if (!l) return l;
        NodePtr left = *l;
        while (isOp('*') || isOp('/')) {
            const Token& t = take();
            auto r = unary();
            if (!r) return r;
            left = makeBinary(t.op, t.pos, left, *r);
        }
        return left;
    }

    Result<NodePtr> unary() {
        if (isOp('+') || isOp('-')) {
            const Token& t = take();
            auto c = unary();
            if (!c) return c;
            auto n = std::make_shared<Node>();
            n->kind = NodeKind::Unary;
            n->op = t.op;
            n->pos = t.pos;
            n->children = {*c};
            return NodePtr(n);
        }
        return power();
    }

    Result<NodePtr> power() {
        auto b = primary();
        if (!b) return b;
        if (isOp('^')) {
            const Token& t = take();
            auto e = unary();
            if (!e) return e;
            return makeBinary('^', t.pos, *b, *e);
        }
        return b;
    }

    Result<NodePtr> primary() {
        const Token& t = peek();
        switch (t.type) {
            case Tok::Number: {
                take();
                auto n = std::make_shared<Node>();
                n->kind = NodeKind::Number;
                n->pos = t.pos;
                n->value = t.number;
                if (peek().type == Tok::Ident) {
                    if (const UnitInfo* u = findUnit(peek().text)) {
                        take();
                        n->value = t.number * u->factor;
                        n->dim = u->dim;
                    }
                }
                return NodePtr(n);
            }
            case Tok::Ident: {
                if (const UnitInfo* u = findUnit(t.text); u && !u->isNew) return syntaxError(t.pos, "operand");
                if (!legacy_ && isLogicalWord(t.text)) return syntaxError(t.pos, "operand");
                if (const FnInfo* f = findFunction(t.text, legacy_)) return call(f);
                take();
                if (!legacy_ && t.text != "pi" && peek().type == Tok::LParen) return userCall(t);
                auto n = std::make_shared<Node>();
                n->pos = t.pos;
                if (t.text == "pi") {
                    n->kind = NodeKind::Pi;
                } else {
                    n->kind = NodeKind::Variable;
                    n->name = t.text;
                }
                return NodePtr(n);
            }
            case Tok::Str: {
                take();
                auto n = std::make_shared<Node>();
                n->kind = NodeKind::String;
                n->pos = t.pos;
                n->name = t.text;
                return NodePtr(n);
            }
            case Tok::LParen: {
                take();
                auto e = expression();
                if (!e) return e;
                if (peek().type != Tok::RParen) return syntaxError(peek().pos, ")");
                take();
                return e;
            }
            default: return syntaxError(t.pos, "operand");
        }
    }

    Result<NodePtr> userCall(const Token& nameTok) {
        take();
        auto n = std::make_shared<Node>();
        n->kind = NodeKind::UserCall;
        n->pos = nameTok.pos;
        n->name = nameTok.text;
        if (peek().type == Tok::RParen) return syntaxError(nameTok.pos, "arity");
        while (true) {
            auto a = expression();
            if (!a) return a;
            n->children.push_back(*a);
            if (peek().type == Tok::Comma) {
                take();
                continue;
            }
            if (peek().type == Tok::RParen) {
                take();
                break;
            }
            return syntaxError(peek().pos, ")");
        }
        return NodePtr(n);
    }

    Result<NodePtr> call(const FnInfo* f) {
        const Token& nameTok = take();
        if (peek().type != Tok::LParen) return syntaxError(peek().pos, "(");
        take();
        auto n = std::make_shared<Node>();
        n->kind = NodeKind::Call;
        n->pos = nameTok.pos;
        n->fn = f;
        if (peek().type == Tok::RParen) return syntaxError(nameTok.pos, "arity");
        while (true) {
            auto a = expression();
            if (!a) return a;
            n->children.push_back(*a);
            if (peek().type == Tok::Comma) {
                take();
                continue;
            }
            if (peek().type == Tok::RParen) {
                take();
                break;
            }
            return syntaxError(peek().pos, ")");
        }
        const int argc = static_cast<int>(n->children.size());
        if (argc < f->minArgs || (f->maxArgs >= 0 && argc > f->maxArgs))
            return syntaxError(nameTok.pos, "arity");
        return NodePtr(n);
    }
};

Error dimError(Dim expected, Dim actual, int pos) {
    Error e("EXPR_DIMENSION");
    e.with("expected", dimToString(expected)).with("actual", dimToString(actual));
    e.with("position", static_cast<double>(pos));
    return e;
}

Error dimErrorS(const std::string& expected, Dim actual, int pos) {
    Error e("EXPR_DIMENSION");
    e.with("expected", expected).with("actual", dimToString(actual));
    e.with("position", static_cast<double>(pos));
    return e;
}

Error domainError(const std::string& name, int pos) {
    Error e("EXPR_DOMAIN");
    e.with("name", name).with("position", static_cast<double>(pos));
    return e;
}

Error unknownName(const Node& n) {
    Error e("EXPR_UNKNOWN_NAME");
    e.with("name", n.name).with("position", static_cast<double>(n.pos));
    return e;
}

class Evaluator {
public:
    Evaluator(const Env& env, AngleUnit au, const std::map<std::string, Quantity>* locals = nullptr, int depth = 0)
        : env_(env), angle_(au), locals_(locals), depth_(depth) {}

    Result<Quantity> eval(const Node& n) {
        auto r = evalRaw(n);
        if (r && !std::isfinite(r->value)) return domainError(nodeName(n), n.pos);
        return r;
    }

private:
    const Env& env_;
    AngleUnit angle_;
    const std::map<std::string, Quantity>* locals_;
    int depth_ = 0;

    std::shared_ptr<const UserFunction> function(const std::string& name) const {
        if (locals_ && locals_->count(name)) return nullptr;
        return env_.functions ? env_.functions(name) : nullptr;
    }

    Result<Quantity> userCall(const Node& n) {
        const auto f = function(n.name);
        if (!f) {
            EnvValue v = lookup(n.name);
            if (!v) return unknownName(n);
            if (!v->ok() && v->error().code != "EXPR_TYPE") {
                Error e("EXPR_DEPENDS_ON_ERROR");
                const std::string* root = v->error().stringParam("name");
                e.with("name", root ? *root : n.name).with("position", static_cast<double>(n.pos));
                return e;
            }
            Error e("EXPR_TYPE");
            e.with("expected", std::string("function"))
                .with("actual", v->ok() ? std::string("number") : std::string("string"))
                .with("name", n.name)
                .with("position", static_cast<double>(n.pos));
            return e;
        }
        if (n.children.size() != f->params.size()) return syntaxError(n.pos, "arity");
        if (depth_ >= USER_CALL_DEPTH_MAX) return Error("EXPR_CYCLE").with("names", std::vector<std::string>{f->name});
        std::map<std::string, Quantity> args;
        for (size_t i = 0; i < n.children.size(); ++i) {
            auto a = eval(*n.children[i]);
            if (!a) return a;
            args[f->params[i]] = *a;
        }
        Evaluator body(env_, angle_, &args, depth_ + 1);
        auto r = body.eval(*AstAccess::root(f->body));
        if (!r) {
            Error e = r.error();
            if (e.params.count("position")) e.with("position", static_cast<double>(n.pos));
            return e;
        }
        return r;
    }

    EnvValue lookup(const std::string& name) const {
        if (locals_) {
            auto it = locals_->find(name);
            if (it != locals_->end()) return Result<Quantity>(it->second);
        }
        return env_ ? env_(name) : std::nullopt;
    }

    std::optional<Error> checkSkipped(const Node& n) const {
        if ((n.kind == NodeKind::Variable || n.kind == NodeKind::UserCall) && !lookup(n.name) && !function(n.name))
            return unknownName(n);
        for (const auto& c : n.children)
            if (auto e = checkSkipped(*c)) return e;
        return std::nullopt;
    }

    static std::string nodeName(const Node& n) {
        switch (n.kind) {
            case NodeKind::Call: return n.fn->name;
            case NodeKind::Compare:
                switch (n.op) {
                    case 'l': return "<=";
                    case 'g': return ">=";
                    case '=': return "==";
                    case '!': return "!=";
                    default: return std::string(1, n.op);
                }
            case NodeKind::Logic: return n.op == '&' ? "and" : n.op == '|' ? "or" : "not";
            case NodeKind::Binary:
            case NodeKind::Unary: return std::string(1, n.op);
            case NodeKind::Variable:
            case NodeKind::UserCall: return n.name;
            default: return "";
        }
    }

    Result<Quantity> evalRaw(const Node& n) {
        switch (n.kind) {
            case NodeKind::Number: return Quantity{n.value, n.dim};
            case NodeKind::Pi: return Quantity{std::numbers::pi, DIMLESS};
            case NodeKind::Variable: {
                EnvValue v = lookup(n.name);
                if (!v) return unknownName(n);
                if (!v->ok() && v->error().code == "EXPR_TYPE") {
                    const std::string* actual = v->error().stringParam("actual");
                    Error e("EXPR_TYPE");
                    e.with("expected", std::string("number")).with("actual", actual ? *actual : std::string("string"));
                    e.with("name", n.name).with("position", static_cast<double>(n.pos));
                    return e;
                }
                if (!v->ok()) {
                    Error e("EXPR_DEPENDS_ON_ERROR");
                    const std::string* root = v->error().stringParam("name");
                    e.with("name", root ? *root : n.name).with("position", static_cast<double>(n.pos));
                    return e;
                }
                return v->value();
            }
            case NodeKind::Unary: {
                auto c = eval(*n.children[0]);
                if (!c) return c;
                if (n.op == '-') c->value = -c->value;
                return c;
            }
            case NodeKind::Binary: return binary(n);
            case NodeKind::Call: return call(n);
            case NodeKind::Compare: return compare(n);
            case NodeKind::Logic: return logic(n);
            case NodeKind::UserCall: return userCall(n);
            case NodeKind::String: {
                Error e("EXPR_TYPE");
                e.with("expected", std::string("number")).with("actual", std::string("string"));
                e.with("name", "\"" + n.name + "\"").with("position", static_cast<double>(n.pos));
                return e;
            }
        }
        return Error("EXPR_SYNTAX");
    }

    std::optional<std::string> stringOperand(const Node& n) const {
        if (n.kind == NodeKind::String) return n.name;
        if (n.kind != NodeKind::Variable) return std::nullopt;
        const EnvValue v = lookup(n.name);
        if (!v || v->ok() || v->error().code != "EXPR_TYPE") return std::nullopt;
        const std::string* text = v->error().stringParam("text");
        return text ? std::optional<std::string>(*text) : std::nullopt;
    }

    Result<Quantity> compare(const Node& n) {
        if (n.op == '=' || n.op == '!') {
            if (const auto sa = stringOperand(*n.children[0])) {
                if (const auto sb = stringOperand(*n.children[1])) {
                    const bool equal = *sa == *sb;
                    return Quantity{(n.op == '=') == equal ? 1.0 : 0.0, DIMLESS};
                }
                auto b = eval(*n.children[1]);
                if (!b) return b;
                Error e("EXPR_TYPE");
                e.with("expected", std::string("string")).with("actual", std::string("number"));
                e.with("name", nodeName(n)).with("position", static_cast<double>(n.pos));
                return e;
            }
        }
        auto a = eval(*n.children[0]);
        if (!a) return a;
        auto b = eval(*n.children[1]);
        if (!b) return b;
        if (!(a->dim == b->dim)) return dimError(a->dim, b->dim, n.pos);
        const double x = a->value, y = b->value;
        const bool equal = std::abs(x - y) <= EXPR_EQ_TOL * std::max({1.0, std::abs(x), std::abs(y)});
        bool r = false;
        switch (n.op) {
            case '<': r = x < y; break;
            case 'l': r = x <= y; break;
            case '>': r = x > y; break;
            case 'g': r = x >= y; break;
            case '=': r = equal; break;
            case '!': r = !equal; break;
        }
        return Quantity{r ? 1.0 : 0.0, DIMLESS};
    }

    Result<bool> truth(const Node& operand, int pos) {
        auto v = eval(operand);
        if (!v) return v.error();
        if (!v->dim.dimensionless()) return dimError(DIMLESS, v->dim, pos);
        return v->value != 0.0;
    }

    Result<Quantity> logic(const Node& n) {
        auto a = truth(*n.children[0], n.pos);
        if (!a) return a.error();
        if (n.op == '~') return Quantity{*a ? 0.0 : 1.0, DIMLESS};
        const bool decided = n.op == '&' ? !*a : *a;
        if (decided) {
            if (auto e = checkSkipped(*n.children[1])) return *e;
            return Quantity{*a ? 1.0 : 0.0, DIMLESS};
        }
        auto b = truth(*n.children[1], n.pos);
        if (!b) return b.error();
        return Quantity{*b ? 1.0 : 0.0, DIMLESS};
    }

    Result<Quantity> conditional(const Node& n) {
        auto c = truth(*n.children[0], n.pos);
        if (!c) return c.error();
        const Node& chosen = *n.children[*c ? 1 : 2];
        const Node& other = *n.children[*c ? 2 : 1];
        auto r = eval(chosen);
        if (!r) return r;
        if (auto e = checkSkipped(other)) return *e;
        return r;
    }

    static Result<Quantity> power(const Quantity& x, const Quantity& y, int pos) {
        if (!y.dim.dimensionless()) return dimError(DIMLESS, y.dim, pos);
        if (x.dim.dimensionless()) return Quantity{std::pow(x.value, y.value), DIMLESS};
        const double r = std::round(y.value);
        if (std::abs(y.value - r) > 1e-12) return dimErrorS("integer", x.dim, pos);
        const int k = static_cast<int>(r);
        return Quantity{std::pow(x.value, r), {x.dim.L * k, x.dim.A * k, x.dim.M * k, x.dim.T * k}};
    }

    Result<Quantity> binary(const Node& n) {
        auto a = eval(*n.children[0]);
        if (!a) return a;
        auto b = eval(*n.children[1]);
        if (!b) return b;
        Quantity x = *a, y = *b;
        switch (n.op) {
            case '+':
            case '-':
                if (!(x.dim == y.dim)) return dimError(x.dim, y.dim, n.pos);
                return Quantity{n.op == '+' ? x.value + y.value : x.value - y.value, x.dim};
            case '*': return Quantity{x.value * y.value, {x.dim.L + y.dim.L, x.dim.A + y.dim.A, x.dim.M + y.dim.M, x.dim.T + y.dim.T}};
            case '/':
                if (std::abs(y.value) < 1e-300) {
                    Error e("EXPR_DIV_ZERO");
                    e.with("position", static_cast<double>(n.pos));
                    return e;
                }
                return Quantity{x.value / y.value, {x.dim.L - y.dim.L, x.dim.A - y.dim.A, x.dim.M - y.dim.M, x.dim.T - y.dim.T}};
            case '^': return power(x, y, n.pos);
        }
        return Error("EXPR_SYNTAX");
    }

    Result<Quantity> call(const Node& n) {
        if (n.fn->fn == Fn::If) return conditional(n);
        std::vector<Quantity> args;
        for (const auto& c : n.children) {
            auto r = eval(*c);
            if (!r) return r;
            args.push_back(*r);
        }
        const int pos = n.pos;
        auto angleArg = [&](const Quantity& q) -> Result<Quantity> {
            if (q.dim.dimensionless()) return Quantity{q.value * angleFactor(angle_), ANGLE};
            if (!(q.dim == ANGLE)) return dimError(ANGLE, q.dim, pos);
            return q;
        };
        switch (n.fn->fn) {
            case Fn::Sin:
            case Fn::Cos:
            case Fn::Tan: {
                auto a = angleArg(args[0]);
                if (!a) return a;
                const double v = a->value;
                const double r = n.fn->fn == Fn::Sin ? std::sin(v) : n.fn->fn == Fn::Cos ? std::cos(v) : std::tan(v);
                return Quantity{r, DIMLESS};
            }
            case Fn::Asin:
            case Fn::Acos:
            case Fn::Atan: {
                const Quantity& x = args[0];
                if (!x.dim.dimensionless()) return dimError(DIMLESS, x.dim, pos);
                if (n.fn->fn != Fn::Atan && std::abs(x.value) > 1.0) return domainError(n.fn->name, pos);
                const double r = n.fn->fn == Fn::Asin ? std::asin(x.value)
                               : n.fn->fn == Fn::Acos ? std::acos(x.value)
                                                      : std::atan(x.value);
                return Quantity{r, ANGLE};
            }
            case Fn::Atan2: {
                const Quantity &y = args[0], &x = args[1];
                if (!(y.dim == x.dim)) return dimError(y.dim, x.dim, pos);
                if (y.value == 0.0 && x.value == 0.0) return domainError(n.fn->name, pos);
                return Quantity{std::atan2(y.value, x.value), ANGLE};
            }
            case Fn::Sqrt: {
                const Quantity& x = args[0];
                if (x.dim.L % 2 != 0 || x.dim.A % 2 != 0 || x.dim.M % 2 != 0 || x.dim.T % 2 != 0)
                    return dimErrorS("even", x.dim, pos);
                if (x.value < 0) return domainError(n.fn->name, pos);
                return Quantity{std::sqrt(x.value), {x.dim.L / 2, x.dim.A / 2, x.dim.M / 2, x.dim.T / 2}};
            }
            case Fn::Abs: return Quantity{std::abs(args[0].value), args[0].dim};
            case Fn::Floor: return Quantity{std::floor(args[0].value), args[0].dim};
            case Fn::Ceil: return Quantity{std::ceil(args[0].value), args[0].dim};
            case Fn::Round: return Quantity{std::round(args[0].value), args[0].dim};
            case Fn::Sinh:
            case Fn::Cosh:
            case Fn::Tanh:
            case Fn::Asinh:
            case Fn::Acosh:
            case Fn::Atanh:
            case Fn::Exp:
            case Fn::Ln:
            case Fn::Log10:
            case Fn::Log2: {
                const Quantity& x = args[0];
                if (!x.dim.dimensionless()) return dimError(DIMLESS, x.dim, pos);
                const double v = x.value;
                double r = 0.0;
                switch (n.fn->fn) {
                    case Fn::Sinh: r = std::sinh(v); break;
                    case Fn::Cosh: r = std::cosh(v); break;
                    case Fn::Tanh: r = std::tanh(v); break;
                    case Fn::Asinh: r = std::asinh(v); break;
                    case Fn::Acosh:
                        if (v < 1.0) return domainError(n.fn->name, pos);
                        r = std::acosh(v);
                        break;
                    case Fn::Atanh:
                        if (std::abs(v) >= 1.0) return domainError(n.fn->name, pos);
                        r = std::atanh(v);
                        break;
                    case Fn::Exp: r = std::exp(v); break;
                    default:
                        if (v <= 0.0) return domainError(n.fn->name, pos);
                        r = n.fn->fn == Fn::Ln ? std::log(v) : n.fn->fn == Fn::Log10 ? std::log10(v) : std::log2(v);
                        break;
                }
                return Quantity{r, DIMLESS};
            }
            case Fn::Log: {
                const Quantity &x = args[0], &b = args[1];
                if (!x.dim.dimensionless()) return dimError(DIMLESS, x.dim, pos);
                if (!b.dim.dimensionless()) return dimError(DIMLESS, b.dim, pos);
                if (x.value <= 0.0 || b.value <= 0.0 || b.value == 1.0) return domainError(n.fn->name, pos);
                return Quantity{std::log(x.value) / std::log(b.value), DIMLESS};
            }
            case Fn::Pow: return power(args[0], args[1], pos);
            case Fn::Cbrt: {
                const Quantity& x = args[0];
                if (x.dim.L % 3 != 0 || x.dim.A % 3 != 0 || x.dim.M % 3 != 0 || x.dim.T % 3 != 0)
                    return dimErrorS("divisible by 3", x.dim, pos);
                return Quantity{std::cbrt(x.value), {x.dim.L / 3, x.dim.A / 3, x.dim.M / 3, x.dim.T / 3}};
            }
            case Fn::Hypot: {
                double r = args[0].value;
                for (size_t i = 1; i < args.size(); ++i) {
                    if (!(args[i].dim == args[0].dim)) return dimError(args[0].dim, args[i].dim, pos);
                    r = std::hypot(r, args[i].value);
                }
                return Quantity{r, args[0].dim};
            }
            case Fn::Sign: {
                const double v = args[0].value;
                return Quantity{v > 0 ? 1.0 : v < 0 ? -1.0 : 0.0, DIMLESS};
            }
            case Fn::Mod: {
                const Quantity &a = args[0], &b = args[1];
                if (!(a.dim == b.dim)) return dimError(a.dim, b.dim, pos);
                if (std::abs(b.value) < 1e-300) {
                    Error e("EXPR_DIV_ZERO");
                    e.with("position", static_cast<double>(pos));
                    return e;
                }
                double r = std::fmod(a.value, b.value);
                if (r != 0.0 && ((r < 0) != (b.value < 0))) r += b.value;
                return Quantity{r, a.dim};
            }
            case Fn::Trunc: return Quantity{std::trunc(args[0].value), args[0].dim};
            case Fn::Clamp: {
                const Quantity &x = args[0], &lo = args[1], &hi = args[2];
                if (!(lo.dim == x.dim)) return dimError(x.dim, lo.dim, pos);
                if (!(hi.dim == x.dim)) return dimError(x.dim, hi.dim, pos);
                if (lo.value > hi.value) return domainError(n.fn->name, pos);
                return Quantity{std::min(std::max(x.value, lo.value), hi.value), x.dim};
            }
            case Fn::If: break;
            case Fn::Min:
            case Fn::Max: {
                Quantity best = args[0];
                for (size_t i = 1; i < args.size(); ++i) {
                    if (!(args[i].dim == args[0].dim)) return dimError(args[0].dim, args[i].dim, pos);
                    if (n.fn->fn == Fn::Min ? args[i].value < best.value : args[i].value > best.value)
                        best.value = args[i].value;
                }
                return best;
            }
        }
        return Error("EXPR_SYNTAX");
    }
};

void collectOccurrences(const Node& n, std::vector<ReferenceOccurrence>& out) {
    if (n.kind == NodeKind::Variable || n.kind == NodeKind::UserCall) out.push_back({n.name, n.pos});
    for (const auto& c : n.children) collectOccurrences(*c, out);
}

}

namespace {

Result<Ast> parseWith(const std::string& text, bool legacy) {
    auto toks = lex(text, legacy);
    if (!toks) return toks.error();
    Parser p(std::move(*toks), legacy);
    auto root = p.parseAll();
    if (!root) return root.error();
    return AstAccess::make(*root);
}

}

Result<Ast> parse(const std::string& text) { return parseWith(text, false); }

Result<Ast> parseLegacy(const std::string& text) { return parseWith(text, true); }

Result<Quantity> evaluate(const Ast& ast, const Env& env, AngleUnit angleUnit) {
    Evaluator ev(env, angleUnit);
    return ev.eval(*AstAccess::root(ast));
}

Result<Quantity> evaluateWithLocals(const Ast& ast, const Env& env, const std::map<std::string, Quantity>& locals,
                                    AngleUnit angleUnit) {
    Evaluator ev(env, angleUnit, &locals);
    return ev.eval(*AstAccess::root(ast));
}

std::vector<std::string> shadowedNames(const Ast& ast, const std::map<std::string, Quantity>& locals, const Env& env) {
    std::vector<std::string> out;
    for (const auto& name : referencesInOrder(ast))
        if (locals.count(name) && env && env(name)) out.push_back(name);
    return out;
}

Result<Quantity> evaluateField(const std::string& text, Expected expected, const Env& env,
                               const DocumentUnits& units) {
    auto ast = parse(text);
    if (!ast) return ast.error();
    auto q = evaluate(*ast, env, units.angle);
    if (!q || !expected) return q;
    Quantity v = *q;
    auto converted = [&](double factor, const char* unit, Dim dim) -> Result<Quantity> {
        const double x = v.value * factor;
        if (!std::isfinite(x)) return Error("EXPR_DOMAIN").with("name", std::string(unit)).with("position", 0.0);
        return Quantity{x, dim};
    };
    if (v.dim.dimensionless() && *expected == LENGTH) return converted(lengthFactor(units.length), lengthUnitName(units.length), LENGTH);
    if (v.dim.dimensionless() && *expected == ANGLE) return converted(angleFactor(units.angle), angleUnitName(units.angle), ANGLE);
    if (!(v.dim == *expected)) {
        Error e("EXPR_DIMENSION");
        e.with("expected", dimToString(*expected)).with("actual", dimToString(v.dim));
        return e;
    }
    return v;
}

std::vector<ReferenceOccurrence> referenceOccurrences(const Ast& ast) {
    std::vector<ReferenceOccurrence> out;
    if (AstAccess::root(ast)) collectOccurrences(*AstAccess::root(ast), out);
    return out;
}

std::vector<std::string> referencesInOrder(const Ast& ast) {
    std::vector<std::string> out;
    for (const auto& r : referenceOccurrences(ast))
        if (std::find(out.begin(), out.end(), r.name) == out.end()) out.push_back(r.name);
    return out;
}

std::optional<int> referencePosition(const Ast& ast, const std::string& name) {
    for (const auto& r : referenceOccurrences(ast))
        if (r.name == name) return r.pos;
    return std::nullopt;
}

int rootPosition(const Ast& ast) { return AstAccess::root(ast) ? AstAccess::root(ast)->pos : 0; }

namespace {

std::string renameReferencesWith(const std::string& text,
                                 const std::function<std::optional<std::string>(const std::string& name)>& fn,
                                 bool legacy) {
    auto ast = parseWith(text, legacy);
    if (!ast || !AstAccess::root(*ast)) return text;
    struct Edit {
        int pos;
        std::string from, to;
    };
    std::vector<Edit> edits;
    for (const auto& r : referenceOccurrences(*ast))
        if (auto to = fn(r.name); to && *to != r.name) edits.push_back({r.pos, r.name, *to});
    if (edits.empty()) return text;
    std::vector<size_t> byteAt;
    for (size_t i = 0; i < text.size(); ++i)
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) byteAt.push_back(i);
    byteAt.push_back(text.size());
    std::sort(edits.begin(), edits.end(), [](const Edit& a, const Edit& b) { return a.pos < b.pos; });
    std::string out = text;
    for (auto it = edits.rbegin(); it != edits.rend(); ++it) {
        if (it->pos < 0 || size_t(it->pos) >= byteAt.size()) return text;
        const size_t b = byteAt[size_t(it->pos)];
        if (out.compare(b, it->from.size(), it->from) != 0) return text;
        out.replace(b, it->from.size(), it->to);
    }
    return out;
}

}

std::string renameReferences(const std::string& text, const std::function<std::optional<std::string>(const std::string& name)>& fn) {
    return renameReferencesWith(text, fn, false);
}

std::string renameReferencesLegacy(const std::string& text,
                                   const std::function<std::optional<std::string>(const std::string& name)>& fn) {
    return renameReferencesWith(text, fn, true);
}

std::string renameReference(const std::string& text, const std::string& from, const std::string& to) {
    return renameReferences(text, [&](const std::string& n) -> std::optional<std::string> {
        if (n == from) return to;
        return std::nullopt;
    });
}

std::string renameQualifier(const std::string& text, const std::string& from, const std::string& to) {
    const std::string prefix = from + ".";
    return renameReferences(text, [&](const std::string& n) -> std::optional<std::string> {
        if (n.size() > prefix.size() && n.compare(0, prefix.size(), prefix) == 0) return to + "." + n.substr(prefix.size());
        return std::nullopt;
    });
}

std::set<std::string> references(const Ast& ast) {
    auto v = referencesInOrder(ast);
    return {v.begin(), v.end()};
}

}
