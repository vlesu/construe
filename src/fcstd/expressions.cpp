// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fcstd/expressions.h"

#include <memory>
#include <set>

namespace construe::fcstd::detail {

namespace {

using K = ExprToken::Kind;

struct Node {
    enum class Kind { Leaf, Group, Binary, Unary, Call, Compare, And, Or, Not, Cond } kind = Kind::Leaf;
    std::string text;
    std::string pre, opPre, closePre;
    std::vector<std::string> sepPre;
    std::vector<Node> kids;
};

bool identStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool identChar(char c) { return identStart(c) || (c >= '0' && c <= '9'); }

const std::set<std::string> OUR_FUNCTIONS = {"sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sqrt", "abs", "min",
                                             "max", "floor", "ceil", "round", "sinh", "cosh", "tanh", "asinh", "acosh",
                                             "atanh", "exp", "ln", "log10", "log2", "log", "pow", "cbrt", "hypot", "sign",
                                             "mod", "trunc", "clamp", "if"};
const std::set<std::string> COMMON = {"sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sqrt", "abs", "min", "max", "floor",
                                      "ceil", "round", "sinh", "cosh", "tanh", "exp", "log10", "pow", "hypot", "trunc", "cbrt"};
const std::set<std::string> UNITS = {"mm", "cm", "m", "in", "ft", "deg", "rad"};
const std::set<std::string> RELATIONS = {"<", "<=", ">", ">=", "==", "!="};

struct Parser {
    const std::vector<ExprToken>& t;
    size_t i = 0;
    bool ok = true;

    const ExprToken* peek() const { return i < t.size() ? &t[i] : nullptr; }
    bool is(K k, const std::string& text = {}) const { return peek() && peek()->kind == k && (text.empty() || peek()->text == text); }
    bool isOp(const std::set<std::string>& ops) const { return peek() && peek()->kind == K::Operator && ops.count(peek()->text); }
    Node fail() {
        ok = false;
        return {};
    }

    template <class Sub>
    Node primary(Sub sub) {
        const ExprToken* p = peek();
        if (!p) return fail();
        if (p->kind == K::Number || p->kind == K::Reference || p->kind == K::Pi) {
            ++i;
            return Node{Node::Kind::Leaf, p->text, p->pre, {}, {}, {}, {}};
        }
        if (p->kind == K::Open) {
            ++i;
            Node g{Node::Kind::Group, "", p->pre, {}, {}, {}, {}};
            g.kids.push_back(sub());
            if (!is(K::Close)) return fail();
            g.closePre = t[i++].pre;
            return g;
        }
        if (p->kind == K::Function) {
            ++i;
            Node c{Node::Kind::Call, p->text, p->pre, {}, {}, {}, {}};
            if (!is(K::Open)) return fail();
            ++i;
            c.kids.push_back(sub());
            while (ok && is(K::Comma)) {
                c.sepPre.push_back(t[i++].pre);
                c.kids.push_back(sub());
            }
            if (!is(K::Close)) return fail();
            c.closePre = t[i++].pre;
            return c;
        }
        return fail();
    }
};

struct OurParser : Parser {
    Node expression() { return disjunction(); }
    Node chain(Node (OurParser::*next)(), const char* word, Node::Kind kind) {
        Node l = (this->*next)();
        while (ok && is(K::Word, word)) {
            const std::string pre = t[i++].pre;
            Node n{kind, word, l.pre, pre, {}, {}, {}};
            l.pre.clear();
            n.kids.push_back(std::move(l));
            n.kids.push_back((this->*next)());
            l = std::move(n);
        }
        return l;
    }
    Node disjunction() { return chain(&OurParser::conjunction, "or", Node::Kind::Or); }
    Node conjunction() { return chain(&OurParser::negation, "and", Node::Kind::And); }
    Node negation() {
        if (is(K::Word, "not")) {
            Node n{Node::Kind::Not, "not", t[i].pre, {}, {}, {}, {}};
            ++i;
            n.kids.push_back(negation());
            return n;
        }
        return comparison();
    }
    Node comparison() {
        Node l = sum();
        if (ok && isOp(RELATIONS)) {
            const ExprToken& op = t[i++];
            Node n{Node::Kind::Compare, op.text, l.pre, op.pre, {}, {}, {}};
            l.pre.clear();
            n.kids.push_back(std::move(l));
            n.kids.push_back(sum());
            if (isOp(RELATIONS)) return fail();
            return n;
        }
        return l;
    }
    Node binary(Node (OurParser::*next)(), const std::set<std::string>& ops) {
        Node l = (this->*next)();
        while (ok && isOp(ops)) {
            const ExprToken& op = t[i++];
            Node n{Node::Kind::Binary, op.text, l.pre, op.pre, {}, {}, {}};
            l.pre.clear();
            n.kids.push_back(std::move(l));
            n.kids.push_back((this->*next)());
            l = std::move(n);
        }
        return l;
    }
    Node sum() { return binary(&OurParser::product, {"+", "-"}); }
    Node product() { return binary(&OurParser::unary, {"*", "/"}); }
    Node unary() {
        if (isOp({"+", "-"})) {
            Node n{Node::Kind::Unary, t[i].text, t[i].pre, {}, {}, {}, {}};
            ++i;
            n.kids.push_back(unary());
            return n;
        }
        return power();
    }
    Node power() {
        Node l = primary([this] { return expression(); });
        if (ok && isOp({"^"})) {
            const ExprToken& op = t[i++];
            Node n{Node::Kind::Binary, "^", l.pre, op.pre, {}, {}, {}};
            l.pre.clear();
            n.kids.push_back(std::move(l));
            n.kids.push_back(unary());
            return n;
        }
        return l;
    }
};

struct FreecadParser : Parser {
    Node expression() {
        Node c = comparison();
        if (ok && is(K::Question)) {
            Node n{Node::Kind::Cond, "?", c.pre, t[i++].pre, {}, {}, {}};
            c.pre.clear();
            n.kids.push_back(std::move(c));
            n.kids.push_back(expression());
            if (!is(K::Colon)) return fail();
            n.sepPre.push_back(t[i++].pre);
            n.kids.push_back(expression());
            return n;
        }
        return c;
    }
    Node comparison() {
        Node l = sum();
        if (ok && isOp(RELATIONS)) {
            const ExprToken& op = t[i++];
            Node n{Node::Kind::Compare, op.text, l.pre, op.pre, {}, {}, {}};
            l.pre.clear();
            n.kids.push_back(std::move(l));
            n.kids.push_back(sum());
            return n;
        }
        return l;
    }
    Node binary(Node (FreecadParser::*next)(), const std::set<std::string>& ops) {
        Node l = (this->*next)();
        while (ok && isOp(ops)) {
            const ExprToken& op = t[i++];
            Node n{Node::Kind::Binary, op.text, l.pre, op.pre, {}, {}, {}};
            l.pre.clear();
            n.kids.push_back(std::move(l));
            n.kids.push_back((this->*next)());
            l = std::move(n);
        }
        return l;
    }
    Node sum() { return binary(&FreecadParser::product, {"+", "-"}); }
    Node product() { return binary(&FreecadParser::power, {"*", "/", "%"}); }
    Node power() { return binary(&FreecadParser::unary, {"^"}); }
    Node unary() {
        if (isOp({"+", "-", "!"})) {
            Node n{t[i].text == "!" ? Node::Kind::Not : Node::Kind::Unary, t[i].text, t[i].pre, {}, {}, {}, {}};
            ++i;
            n.kids.push_back(unary());
            return n;
        }
        return primary([this] { return expression(); });
    }
};

struct Out {
    std::string text;
    int prec = 0;
    bool compare = false;
};

std::string trimmed(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && s[b] == ' ') ++b;
    return s.substr(b);
}
std::string leading(const std::string& s) { return s.substr(0, s.size() - trimmed(s).size()); }
std::string wrap(const Out& o, int need) {
    if (o.prec >= need) return o.text;
    return leading(o.text) + "(" + trimmed(o.text) + ")";
}
std::string arg(const Out& o, int primary) { return o.prec >= primary ? trimmed(o.text) : "(" + trimmed(o.text) + ")"; }

struct ToFreecad {
    bool trig = true;
    bool ok = true;

    const Node& unwrapped(const Node& n) const {
        const Node* m = &n;
        while (m->kind == Node::Kind::Group) m = &m->kids[0];
        return *m;
    }
    bool logical(const Node& n) const {
        const Node& m = unwrapped(n);
        return m.kind == Node::Kind::Compare || m.kind == Node::Kind::And || m.kind == Node::Kind::Or || m.kind == Node::Kind::Not;
    }
    std::string branch(const Node& c, const std::string& yes, const std::string& no) {
        const Node& m = unwrapped(c);
        switch (m.kind) {
            case Node::Kind::Compare: return trimmed(write(m).text) + " ? " + yes + " : " + no;
            case Node::Kind::And: return branch(m.kids[0], "(" + branch(m.kids[1], yes, no) + ")", no);
            case Node::Kind::Or: return branch(m.kids[0], yes, "(" + branch(m.kids[1], yes, no) + ")");
            case Node::Kind::Not: return branch(m.kids[0], no, yes);
            default: break;
        }
        const Out v = value(c);
        if (v.text.find('?') != std::string::npos) ok = false;
        return wrap({trimmed(v.text), v.prec, false}, 2) + " != 0 ? " + yes + " : " + no;
    }
    Out value(const Node& n) {
        if (logical(n)) return {leading(write(n).text) + "(" + branch(n, "1", "0") + ")", 6, false};
        return write(n);
    }
    std::string call(const Node& n) {
        std::string s = n.pre + n.text + "(";
        for (size_t k = 0; k < n.kids.size(); ++k) {
            if (k) s += n.sepPre[k - 1] + ",";
            s += value(n.kids[k]).text;
        }
        return s + n.closePre + ")";
    }
    Out write(const Node& n) {
        switch (n.kind) {
            case Node::Kind::Leaf: return {n.pre + n.text, 6, false};
            case Node::Kind::Group: {
                Out in = write(n.kids[0]);
                return {n.pre + "(" + in.text + n.closePre + ")", 6, in.compare};
            }
            case Node::Kind::Binary: {
                if (n.text == "^") {
                    const Out l = value(n.kids[0]), r = value(n.kids[1]);
                    return {n.pre + wrap(l, 5) + n.opPre + "^" + wrap(r, 5), 4, false};
                }
                const int p = n.text == "+" || n.text == "-" ? 2 : 3;
                const Out l = value(n.kids[0]), r = value(n.kids[1]);
                return {n.pre + wrap(l, p) + n.opPre + n.text + wrap(r, p), p, false};
            }
            case Node::Kind::Unary: return {n.pre + n.text + wrap(value(n.kids[0]), 5), 5, false};
            case Node::Kind::Compare: {
                const Out l = value(n.kids[0]), r = value(n.kids[1]);
                if (l.text.find('?') != std::string::npos || r.text.find('?') != std::string::npos) ok = false;
                return {n.pre + wrap(l, 2) + n.opPre + n.text + wrap(r, 2), 1, true};
            }
            case Node::Kind::And:
            case Node::Kind::Or:
            case Node::Kind::Not: return {n.pre + "(" + branch(n, "1", "0") + ")", 6, false};
            case Node::Kind::Call: return function(n);
            case Node::Kind::Cond: break;
        }
        ok = false;
        return {};
    }
    Out function(const Node& n) {
        const std::string& f = n.text;
        auto a = [&](size_t k) { return arg(value(n.kids[k]), 6); };
        if ((f == "sin" || f == "cos" || f == "tan") && !trig) return ok = false, Out{};
        if (COMMON.count(f)) return {call(n), 6, false};
        if (f == "if") return {n.pre + "(" + branch(n.kids[0], trimmed(value(n.kids[1]).text), trimmed(value(n.kids[2]).text)) + ")", 6, false};
        if (f == "ln") return {n.pre + "log(" + trimmed(value(n.kids[0]).text) + ")", 6, false};
        if (f == "log") return {n.pre + "(log(" + trimmed(value(n.kids[0]).text) + ") / log(" + trimmed(value(n.kids[1]).text) + "))", 6, false};
        if (f == "log2") return {n.pre + "(log(" + trimmed(value(n.kids[0]).text) + ") / log(2))", 6, false};
        if (f == "mod") return {n.pre + "(" + a(0) + " - " + a(1) + " * floor(" + a(0) + " / " + a(1) + "))", 6, false};
        if (f == "clamp")
            return {n.pre + "min(max(" + trimmed(value(n.kids[0]).text) + ", " + trimmed(value(n.kids[1]).text) + "), " +
                        trimmed(value(n.kids[2]).text) + ")", 6, false};
        if (f == "sign") return {n.pre + "(" + a(0) + " > 0 * " + a(0) + " ? 1 : (" + a(0) + " < 0 * " + a(0) + " ? -1 : 0))", 6, false};
        if (f == "asinh") return {n.pre + "log(" + a(0) + " + sqrt(" + a(0) + "^2 + 1))", 6, false};
        if (f == "acosh") return {n.pre + "log(" + a(0) + " + sqrt(" + a(0) + "^2 - 1))", 6, false};
        if (f == "atanh") return {n.pre + "(0.5 * log((1 + " + a(0) + ") / (1 - " + a(0) + ")))", 6, false};
        ok = false;
        return {};
    }
};

struct ToOurs {
    bool ok = true;

    std::string call(const Node& n, const std::string& name) {
        std::string s = n.pre + name + "(";
        for (size_t k = 0; k < n.kids.size(); ++k) {
            if (k) s += n.sepPre[k - 1] + ",";
            s += write(n.kids[k]).text;
        }
        return s + n.closePre + ")";
    }
    Out write(const Node& n) {
        switch (n.kind) {
            case Node::Kind::Leaf: return {n.pre + n.text, 8, false};
            case Node::Kind::Group: {
                Out in = write(n.kids[0]);
                return {n.pre + "(" + in.text + n.closePre + ")", 8, false};
            }
            case Node::Kind::Binary: {
                const Out l = write(n.kids[0]), r = write(n.kids[1]);
                if (n.text == "^") return {n.pre + wrap(l, 8) + n.opPre + "^" + wrap(r, 6), 7, false};
                if (n.text == "%") return {n.pre + mod(l, r, false), 8, false};
                const int p = n.text == "+" || n.text == "-" ? 4 : 5;
                return {n.pre + wrap(l, p) + n.opPre + n.text + wrap(r, p + 1), p, false};
            }
            case Node::Kind::Unary: return {n.pre + n.text + wrap(write(n.kids[0]), 6), 6, false};
            case Node::Kind::Not: return {n.pre + "not " + wrap(write(n.kids[0]), 3), 2, false};
            case Node::Kind::Compare: {
                const Out l = write(n.kids[0]), r = write(n.kids[1]);
                return {n.pre + wrap(l, 4) + n.opPre + n.text + wrap(r, 4), 3, false};
            }
            case Node::Kind::Cond:
                return {n.pre + "if(" + trimmed(write(n.kids[0]).text) + ", " + trimmed(write(n.kids[1]).text) + ", " +
                            trimmed(write(n.kids[2]).text) + ")", 8, false};
            case Node::Kind::Call: return function(n);
            case Node::Kind::And:
            case Node::Kind::Or: break;
        }
        ok = false;
        return {};
    }
    std::string mod(const Out& a, const Out& b, bool) {
        const std::string x = arg(a, 8), y = arg(b, 8);
        return "(" + x + " - " + y + " * trunc(" + x + " / " + y + "))";
    }
    Out function(const Node& n) {
        const std::string& f = n.text;
        if (COMMON.count(f)) return {call(n, f), 8, false};
        if (f == "log") return {call(n, "ln"), 8, false};
        if (f == "mod" && n.kids.size() == 2) return {n.pre + mod(write(n.kids[0]), write(n.kids[1]), false), 8, false};
        if (f == "cath" && n.kids.size() == 2) {
            const std::string x = arg(write(n.kids[0]), 8), y = arg(write(n.kids[1]), 8);
            return {n.pre + "sqrt(" + x + "^2 - " + y + "^2)", 8, false};
        }
        if (f == "sum" || f == "average") {
            std::string s;
            for (size_t k = 0; k < n.kids.size(); ++k) s += (k ? " + " : "") + wrap({trimmed(write(n.kids[k]).text), write(n.kids[k]).prec, false}, 4);
            if (f == "sum") return {n.pre + "(" + s + ")", 8, false};
            return {n.pre + "((" + s + ") / " + std::to_string(n.kids.size()) + ")", 8, false};
        }
        ok = false;
        return {};
    }
};

std::optional<std::vector<ExprToken>> ourTokens(const std::string& s, const std::function<std::optional<std::string>(const std::string&)>& variable) {
    std::vector<ExprToken> out;
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    if (i < s.size() && s[i] == '=') ++i;
    std::string pre;
    while (i < s.size()) {
        const char ch = s[i];
        if (ch == ' ' || ch == '\t') {
            pre = " ";
            ++i;
            continue;
        }
        ExprToken t;
        t.pre = out.empty() ? std::string() : pre;
        pre.clear();
        if ((ch >= '0' && ch <= '9') || (ch == '.' && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '9')) {
            const size_t b = i;
            while (i < s.size() && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.')) ++i;
            if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
                size_t j = i + 1;
                if (j < s.size() && (s[j] == '+' || s[j] == '-')) ++j;
                if (j < s.size() && s[j] >= '0' && s[j] <= '9') {
                    i = j;
                    while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
                }
            }
            t.kind = K::Number;
            t.text = s.substr(b, i - b);
            size_t j = i;
            while (j < s.size() && (s[j] == ' ' || s[j] == '\t')) ++j;
            if (j < s.size() && identStart(s[j])) {
                size_t e = j;
                while (e < s.size() && identChar(s[e])) ++e;
                const std::string w = s.substr(j, e - j);
                if (UNITS.count(w)) t.text += " " + w, i = e;
            }
            out.push_back(t);
            continue;
        }
        if (identStart(ch)) {
            const size_t b = i;
            while (i < s.size() && identChar(s[i])) ++i;
            const std::string w = s.substr(b, i - b);
            if (i + 1 < s.size() && s[i] == '.' && identStart(s[i + 1])) return std::nullopt;
            if (w == "and" || w == "or" || w == "not") t.kind = K::Word, t.text = w;
            else if (w == "pi") t.kind = K::Pi, t.text = w;
            else if (OUR_FUNCTIONS.count(w)) t.kind = K::Function, t.text = w;
            else if (UNITS.count(w)) return std::nullopt;
            else {
                auto v = variable(w);
                if (!v) return std::nullopt;
                t.kind = K::Reference, t.text = *v;
            }
            out.push_back(t);
            continue;
        }
        if (ch == '<' || ch == '>' || ch == '=' || ch == '!') {
            const bool two = i + 1 < s.size() && s[i + 1] == '=';
            if ((ch == '=' || ch == '!') && !two) return std::nullopt;
            t.kind = K::Operator, t.text = s.substr(i, two ? 2 : 1);
            i += two ? 2 : 1;
            out.push_back(t);
            continue;
        }
        switch (ch) {
            case '+': case '-': case '*': case '/': case '^': t.kind = K::Operator, t.text = std::string(1, ch); break;
            case '(': t.kind = K::Open, t.text = "("; break;
            case ')': t.kind = K::Close, t.text = ")"; break;
            case ',': t.kind = K::Comma, t.text = ","; break;
            default: return std::nullopt;
        }
        ++i;
        out.push_back(t);
    }
    if (out.empty()) return std::nullopt;
    return out;
}

}

std::optional<std::string> toFreecadExpression(const std::string& ours,
                                               const std::function<std::optional<std::string>(const std::string&)>& variable,
                                               bool trigonometry) {
    auto tokens = ourTokens(ours, variable);
    if (!tokens) return std::nullopt;
    OurParser p{{*tokens}};
    const Node root = p.expression();
    if (!p.ok || p.i != tokens->size()) return std::nullopt;
    ToFreecad w;
    w.trig = trigonometry;
    const Out o = w.value(root);
    if (!w.ok) return std::nullopt;
    return trimmed(o.text);
}

std::optional<std::string> fromFreecadTokens(const std::vector<ExprToken>& tokens) {
    if (tokens.empty()) return std::nullopt;
    FreecadParser p{{tokens}};
    const Node root = p.expression();
    if (!p.ok || p.i != tokens.size()) return std::nullopt;
    ToOurs w;
    const Out o = w.write(root);
    if (!w.ok) return std::nullopt;
    return o.text;
}

}
