// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_sheet/vector_file.h"
#include "base_geom/constants.h"
#include "vector_geom.h"

#include "appearance/png.h"
#include "base_util/charconv.h"
#include "base_util/strings.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string_view>

namespace construe::exchange {

namespace {

constexpr int SVG_MAX_DEPTH = 256;
constexpr size_t SVG_MAX_BYTES = size_t(256) << 20;
constexpr int SVG_USE_DEPTH = 32;
constexpr double SVG_PX_MM = 25.4 / 96;

struct Node {
    std::string name;
    std::map<std::string, std::string> attrs;
    std::vector<std::unique_ptr<Node>> children;
    std::string text;
    size_t line = 1;
    std::string attr(const std::string& k) const {
        const auto it = attrs.find(k);
        return it == attrs.end() ? std::string() : it->second;
    }
    bool has(const std::string& k) const { return attrs.count(k) > 0; }
};

class Xml {
public:
    explicit Xml(const std::string& s) : s_(s) {}
    Result<std::unique_ptr<Node>> parse();

private:
    const std::string& s_;
    size_t i_ = 0;
    size_t line_ = 1;

    Error fail(const std::string& what) const { return Error("IO_SVG_PARSE").with("line", double(line_)).with("detail", what); }
    void advance(size_t n) {
        for (size_t k = 0; k < n && i_ < s_.size(); ++k, ++i_)
            if (s_[i_] == '\n') ++line_;
    }
    bool starts(std::string_view p) const { return s_.compare(i_, p.size(), p) == 0; }
    bool skipTo(std::string_view end) {
        const size_t e = s_.find(end, i_);
        if (e == std::string::npos) return false;
        advance(e + end.size() - i_);
        return true;
    }
    void spaces() {
        while (i_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[i_]))) advance(1);
    }
    std::string name() {
        const size_t b = i_;
        while (i_ < s_.size() && !std::isspace(static_cast<unsigned char>(s_[i_])) && s_[i_] != '=' && s_[i_] != '>' &&
               s_[i_] != '/' && s_[i_] != '<')
            advance(1);
        return s_.substr(b, i_ - b);
    }
    static std::string unescape(const std::string& v) {
        std::string out;
        for (size_t k = 0; k < v.size(); ++k) {
            if (v[k] != '&') {
                out.push_back(v[k]);
                continue;
            }
            const size_t e = v.find(';', k);
            if (e == std::string::npos || e - k > 12) {
                out.push_back('&');
                continue;
            }
            const std::string ent = v.substr(k + 1, e - k - 1);
            static const std::map<std::string, char> NAMED = {{"lt", '<'}, {"gt", '>'}, {"amp", '&'}, {"quot", '"'}, {"apos", '\''}};
            if (const auto n = NAMED.find(ent); n != NAMED.end()) {
                out.push_back(n->second);
            } else if (ent.size() > 1 && ent[0] == '#') {
                const bool hex = ent[1] == 'x' || ent[1] == 'X';
                char* end = nullptr;
                const std::string digits = ent.substr(hex ? 2 : 1);
                const unsigned long cp = std::strtoul(digits.c_str(), &end, hex ? 16 : 10);
                if (digits.empty() || *end != 0 || cp == 0 || cp > 0x10FFFF) {
                    out += "&" + ent + ";";
                } else {
                    appendUtf8(out, cp);
                }
            } else {
                out += "&" + ent + ";";
            }
            k = e;
        }
        return out;
    }
    bool misc() {
        if (starts("<!--")) return skipTo("-->");
        if (starts("<?")) return skipTo("?>");
        if (starts("<!DOCTYPE") || starts("<!doctype")) {
            int depth = 0;
            while (i_ < s_.size()) {
                const char c = s_[i_];
                advance(1);
                if (c == '[') ++depth;
                if (c == ']') --depth;
                if (c == '>' && depth <= 0) return true;
            }
            return false;
        }
        return false;
    }
};

Result<std::unique_ptr<Node>> Xml::parse() {
    std::vector<Node*> stack;
    std::unique_ptr<Node> root;
    while (i_ < s_.size()) {
        if (s_[i_] != '<') {
            const size_t e = s_.find('<', i_);
            const size_t end = e == std::string::npos ? s_.size() : e;
            if (!stack.empty()) stack.back()->text += unescape(s_.substr(i_, end - i_));
            advance(end - i_);
            continue;
        }
        if (starts("<!--") || starts("<?") || starts("<!DOCTYPE") || starts("<!doctype")) {
            if (!misc()) return fail("an unclosed comment, instruction or document type");
            continue;
        }
        if (starts("<![CDATA[")) {
            const size_t b = i_ + 9;
            const size_t e = s_.find("]]>", b);
            if (e == std::string::npos) return fail("an unclosed CDATA");
            if (!stack.empty()) stack.back()->text += s_.substr(b, e - b);
            advance(e + 3 - i_);
            continue;
        }
        if (starts("</")) {
            advance(2);
            const std::string n = name();
            spaces();
            if (i_ >= s_.size() || s_[i_] != '>') return fail("a bad end tag");
            advance(1);
            if (stack.empty() || stack.back()->name != n) return fail("an end tag </" + n + "> without its start");
            stack.pop_back();
            continue;
        }
        advance(1);
        auto node = std::make_unique<Node>();
        node->line = line_;
        node->name = name();
        if (node->name.empty()) return fail("an element without a name");
        bool empty = false;
        for (;;) {
            spaces();
            if (i_ >= s_.size()) return fail("an unclosed start tag <" + node->name + ">");
            if (s_[i_] == '>') {
                advance(1);
                break;
            }
            if (starts("/>")) {
                advance(2);
                empty = true;
                break;
            }
            const std::string key = name();
            if (key.empty()) return fail("a bad attribute");
            spaces();
            if (i_ >= s_.size() || s_[i_] != '=') return fail("an attribute without a value: " + key);
            advance(1);
            spaces();
            if (i_ >= s_.size() || (s_[i_] != '"' && s_[i_] != '\'')) return fail("an attribute value without quotes");
            const char q = s_[i_];
            const size_t b = i_ + 1, e = s_.find(q, b);
            if (e == std::string::npos) return fail("an unclosed attribute value");
            node->attrs[key] = unescape(s_.substr(b, e - b));
            advance(e + 1 - i_);
        }
        Node* raw = node.get();
        if (stack.empty()) {
            if (root) return fail("more than one root element");
            root = std::move(node);
        } else {
            stack.back()->children.push_back(std::move(node));
        }
        if (!empty) {
            stack.push_back(raw);
            if (int(stack.size()) > SVG_MAX_DEPTH) return Error("IO_SVG_LIMIT").with("name", std::string("depth"));
        }
    }
    if (!stack.empty()) return fail("an unclosed element <" + stack.back()->name + ">");
    if (!root) return fail("no element");
    return root;
}

std::string local(const std::string& n) {
    const size_t c = n.find(':');
    return c == std::string::npos ? n : n.substr(c + 1);
}

class Numbers {
public:
    explicit Numbers(std::string_view s) : s_(s) {}
    void sep() {
        while (i_ < s_.size() && (std::isspace(static_cast<unsigned char>(s_[i_])) || s_[i_] == ',')) ++i_;
    }
    bool done() {
        sep();
        return i_ >= s_.size();
    }
    std::optional<double> next() {
        sep();
        size_t j = i_;
        if (j < s_.size() && (s_[j] == '+' || s_[j] == '-')) ++j;
        bool digits = false, dot = false;
        while (j < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[j])) || (s_[j] == '.' && !dot))) {
            if (s_[j] == '.') dot = true;
            else digits = true;
            ++j;
        }
        if (!digits) return std::nullopt;
        if (j < s_.size() && (s_[j] == 'e' || s_[j] == 'E')) {
            size_t k = j + 1;
            if (k < s_.size() && (s_[k] == '+' || s_[k] == '-')) ++k;
            if (k < s_.size() && std::isdigit(static_cast<unsigned char>(s_[k]))) {
                while (k < s_.size() && std::isdigit(static_cast<unsigned char>(s_[k]))) ++k;
                j = k;
            }
        }
        double v = 0;
        const char* b = s_.data() + i_;
        if (parseDouble(b, s_.data() + j, v).ec != std::errc()) return std::nullopt;
        i_ = j;
        return v;
    }
    std::optional<bool> flag() {
        sep();
        if (i_ < s_.size() && (s_[i_] == '0' || s_[i_] == '1')) return s_[i_++] == '1';
        return std::nullopt;
    }
    std::optional<char> command() {
        sep();
        if (i_ < s_.size() && std::isalpha(static_cast<unsigned char>(s_[i_])) && s_[i_] != 'e' && s_[i_] != 'E') return s_[i_++];
        return std::nullopt;
    }

private:
    std::string s_;
    size_t i_ = 0;
};

std::optional<double> lengthMm(const std::string& v, double ref = 0) {
    std::string t = trim(v);
    if (t.empty()) return std::nullopt;
    Numbers n(t);
    const auto x = n.next();
    if (!x) return std::nullopt;
    size_t k = t.size();
    while (k > 0 && std::isalpha(static_cast<unsigned char>(t[k - 1]))) --k;
    std::string unit = t.substr(k);
    if (!t.empty() && t.back() == '%') return *x * ref / 100;
    for (char& c : unit) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (unit == "mm") return *x;
    if (unit == "cm") return *x * 10;
    if (unit == "in") return *x * 25.4;
    if (unit == "pt") return *x * 25.4 / 72;
    if (unit == "pc") return *x * 25.4 / 6;
    if (unit.empty() || unit == "px") return *x * SVG_PX_MM;
    return std::nullopt;
}

double userLength(const std::string& v, double ref = 0) {
    const std::string t = trim(v);
    if (!t.empty() && t.back() == '%') {
        Numbers n(t);
        return n.next().value_or(0) * ref / 100;
    }
    const auto mm = lengthMm(t);
    return mm ? *mm / SVG_PX_MM : 0;
}

std::string property(const Node& n, const std::string& name) {
    const std::string style = n.attr("style");
    for (size_t b = 0; b < style.size();) {
        size_t e = style.find(';', b);
        if (e == std::string::npos) e = style.size();
        const std::string decl = style.substr(b, e - b);
        const size_t c = decl.find(':');
        if (c != std::string::npos && trim(decl.substr(0, c)) == name) return trim(decl.substr(c + 1));
        b = e + 1;
    }
    return trim(n.attr(name));
}

std::optional<vec::Affine> parseTransform(const std::string& s) {
    vec::Affine m;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (std::isspace(static_cast<unsigned char>(s[i])) || s[i] == ',')) ++i;
        if (i >= s.size()) break;
        const size_t open = s.find('(', i), close = s.find(')', i);
        if (open == std::string::npos || close == std::string::npos || close < open) return std::nullopt;
        const std::string fn = trim(s.substr(i, open - i));
        Numbers nums(std::string_view(s).substr(open + 1, close - open - 1));
        std::vector<double> a;
        while (auto x = nums.next()) a.push_back(*x);
        vec::Affine t;
        if (fn == "matrix" && a.size() == 6) {
            t.A << a[0], a[2], a[1], a[3];
            t.t = Point2(a[4], a[5]);
        } else if (fn == "translate" && !a.empty()) {
            t = vec::translate(a[0], a.size() > 1 ? a[1] : 0);
        } else if (fn == "scale" && !a.empty()) {
            t = vec::scale(a[0], a.size() > 1 ? a[1] : a[0]);
        } else if (fn == "rotate" && !a.empty()) {
            const double r = a[0] * PI / 180;
            t = a.size() >= 3 ? vec::translate(-a[1], -a[2]).then(vec::rotate(r)).then(vec::translate(a[1], a[2])) : vec::rotate(r);
        } else if (fn == "skewX" && a.size() == 1) {
            t.A << 1, std::tan(a[0] * PI / 180), 0, 1;
        } else if (fn == "skewY" && a.size() == 1) {
            t.A << 1, 0, std::tan(a[0] * PI / 180), 1;
        } else {
            return std::nullopt;
        }
        m = t.then(m);
        i = close + 1;
    }
    return m;
}

class Svg {
public:
    Svg(const Node& root) : root_(root) { index(root); }
    Result<VectorDrawing> run();

private:
    const Node& root_;
    std::map<std::string, const Node*> ids_;
    VectorDrawing out_;
    int useDepth_ = 0;

    void index(const Node& n) {
        const std::string id = n.attr("id");
        if (!id.empty() && !ids_.count(id)) ids_[id] = &n;
        for (const auto& c : n.children) index(*c);
    }
    void skip(const std::string& what) { ++out_.skipped[what]; }
    void add(VectorCurve c, const vec::Affine& m, const std::string& layer) {
        if (!vec::transform(c, m)) {
            skip("degenerate");
            return;
        }
        c.layer = layer;
        out_.curves.push_back(std::move(c));
    }
    void line(const Point2& a, const Point2& b, const vec::Affine& m, const std::string& layer) {
        if ((b - a).norm() < 1e-12) return;
        VectorCurve c;
        c.points = {a, b};
        add(c, m, layer);
    }
    static vec::Affine viewport(const Node& n, double w, double h) {
        Numbers vb(n.attr("viewBox"));
        std::vector<double> v;
        while (auto x = vb.next()) v.push_back(*x);
        if (v.size() != 4 || !(v[2] > 0) || !(v[3] > 0)) return vec::Affine{};
        if (!(w > 0)) w = v[2];
        if (!(h > 0)) h = v[3];
        double sx = w / v[2], sy = h / v[3];
        double tx = 0, ty = 0;
        if (trim(n.attr("preserveAspectRatio")).rfind("none", 0) != 0) {
            const double s = std::min(sx, sy);
            tx = (w - v[2] * s) / 2, ty = (h - v[3] * s) / 2;
            sx = sy = s;
        }
        return vec::translate(-v[0], -v[1]).then(vec::scale(sx, sy)).then(vec::translate(tx, ty));
    }
    void element(const Node& n, const vec::Affine& m, const std::string& layer, bool top);
    void children(const Node& n, const vec::Affine& m, const std::string& layer, bool top) {
        for (const auto& c : n.children) element(*c, m, layer, top);
    }
    void path(const std::string& d, const vec::Affine& m, const std::string& layer);
    void arc(Point2 p0, double rx, double ry, double phiDeg, bool large, bool sweep, Point2 p1, const vec::Affine& m,
             const std::string& layer);
    void text(const Node& n, const vec::Affine& m, const std::string& layer);
};

void Svg::arc(Point2 p0, double rx, double ry, double phiDeg, bool large, bool sweep, Point2 p1, const vec::Affine& m,
              const std::string& layer) {
    if ((p1 - p0).norm() < 1e-12) return;
    rx = std::abs(rx), ry = std::abs(ry);
    if (rx < 1e-12 || ry < 1e-12) return line(p0, p1, m, layer);
    const double phi = phiDeg * PI / 180, cp = std::cos(phi), sp = std::sin(phi);
    const Point2 d = (p0 - p1) / 2;
    const Point2 q(cp * d.x() + sp * d.y(), -sp * d.x() + cp * d.y());
    const double lambda = q.x() * q.x() / (rx * rx) + q.y() * q.y() / (ry * ry);
    if (lambda > 1) rx *= std::sqrt(lambda), ry *= std::sqrt(lambda);
    const double num = rx * rx * ry * ry - rx * rx * q.y() * q.y() - ry * ry * q.x() * q.x();
    const double den = rx * rx * q.y() * q.y() + ry * ry * q.x() * q.x();
    double k = den > 0 ? std::sqrt(std::max(0.0, num / den)) : 0;
    if (large == sweep) k = -k;
    const Point2 cq(k * rx * q.y() / ry, -k * ry * q.x() / rx);
    const Point2 c(cp * cq.x() - sp * cq.y() + (p0.x() + p1.x()) / 2, sp * cq.x() + cp * cq.y() + (p0.y() + p1.y()) / 2);
    auto angleOf = [](const Point2& u) { return std::atan2(u.y(), u.x()); };
    const double t1 = angleOf(Point2((q.x() - cq.x()) / rx, (q.y() - cq.y()) / ry));
    double dt = angleOf(Point2((-q.x() - cq.x()) / rx, (-q.y() - cq.y()) / ry)) - t1;
    if (sweep && dt < 0) dt += 2 * PI;
    if (!sweep && dt > 0) dt -= 2 * PI;
    VectorCurve e;
    e.kind = VectorKind::EllipseArc;
    e.center = c;
    e.rx = rx, e.ry = ry, e.angle = vec::norm2pi(phi);
    e.a0 = vec::norm2pi(dt > 0 ? t1 : t1 + dt);
    e.a1 = vec::norm2pi(dt > 0 ? t1 + dt : t1);
    add(e, m, layer);
}

void Svg::path(const std::string& d, const vec::Affine& m, const std::string& layer) {
    Numbers s(d);
    Point2 cur = Point2::Zero(), start = Point2::Zero(), lastCtrl = Point2::Zero();
    char prev = 0, cmd = 0;
    while (!s.done()) {
        if (auto c = s.command()) {
            cmd = *c;
        } else if (!cmd) {
            return skip("path:syntax");
        } else if (cmd == 'M') {
            cmd = 'L';
        } else if (cmd == 'm') {
            cmd = 'l';
        }
        const bool rel = std::islower(static_cast<unsigned char>(cmd));
        const char up = char(std::toupper(static_cast<unsigned char>(cmd)));
        auto pt = [&]() -> std::optional<Point2> {
            const auto x = s.next();
            const auto y = x ? s.next() : std::nullopt;
            if (!y) return std::nullopt;
            return rel ? Point2(cur + Point2(*x, *y)) : Point2(*x, *y);
        };
        auto bezier = [&](std::vector<Point2> poles) {
            VectorCurve b;
            b.kind = VectorKind::Bezier;
            b.points = std::move(poles);
            add(b, m, layer);
        };
        std::optional<Point2> p, c1, c2;
        switch (up) {
            case 'M':
                if (!(p = pt())) return skip("path:syntax");
                cur = start = *p;
                break;
            case 'L':
                if (!(p = pt())) return skip("path:syntax");
                line(cur, *p, m, layer);
                cur = *p;
                break;
            case 'H':
            case 'V': {
                const auto v = s.next();
                if (!v) return skip("path:syntax");
                Point2 q = cur;
                if (up == 'H') q.x() = rel ? cur.x() + *v : *v;
                else q.y() = rel ? cur.y() + *v : *v;
                line(cur, q, m, layer);
                cur = q;
                break;
            }
            case 'C':
                if (!(c1 = pt()) || !(c2 = pt()) || !(p = pt())) return skip("path:syntax");
                bezier({cur, *c1, *c2, *p});
                lastCtrl = *c2, cur = *p;
                break;
            case 'S': {
                const Point2 r = (prev == 'C' || prev == 'S') ? Point2(2 * cur - lastCtrl) : cur;
                if (!(c2 = pt()) || !(p = pt())) return skip("path:syntax");
                bezier({cur, r, *c2, *p});
                lastCtrl = *c2, cur = *p;
                break;
            }
            case 'Q':
                if (!(c1 = pt()) || !(p = pt())) return skip("path:syntax");
                bezier({cur, *c1, *p});
                lastCtrl = *c1, cur = *p;
                break;
            case 'T': {
                const Point2 r = (prev == 'Q' || prev == 'T') ? Point2(2 * cur - lastCtrl) : cur;
                if (!(p = pt())) return skip("path:syntax");
                bezier({cur, r, *p});
                lastCtrl = r, cur = *p;
                break;
            }
            case 'A': {
                const auto rx = s.next(), ry = rx ? s.next() : std::nullopt, phi = ry ? s.next() : std::nullopt;
                const auto large = phi ? s.flag() : std::nullopt, sweep = large ? s.flag() : std::nullopt;
                if (!sweep || !(p = pt())) return skip("path:syntax");
                arc(cur, *rx, *ry, *phi, *large, *sweep, *p, m, layer);
                cur = *p;
                break;
            }
            case 'Z':
                line(cur, start, m, layer);
                cur = start;
                break;
            default: return skip("path:syntax");
        }
        prev = up;
    }
}

void Svg::text(const Node& n, const vec::Affine& m, const std::string& layer) {
    std::string t = n.text;
    for (const auto& c : n.children)
        if (local(c->name) == "tspan") t += c->text;
    std::string clean;
    for (unsigned char ch : trim(t)) clean.push_back(std::isspace(ch) ? ' ' : char(ch));
    const std::string fs = property(n, "font-size");
    const double size = fs.empty() ? 16 : userLength(fs);
    if (clean.empty() || !(size > 0)) return skip("text:empty");
    Numbers xs(n.attr("x")), ys(n.attr("y"));
    VectorCurve c;
    c.kind = VectorKind::Text;
    c.points = {Point2(xs.next().value_or(0), ys.next().value_or(0))};
    c.text = clean;
    c.height = size;
    c.angle = 0;
    add(c, m, layer);
}

void Svg::element(const Node& n, const vec::Affine& parent, const std::string& layer, bool top) {
    const std::string name = local(n.name);
    if (property(n, "display") == "none") {
        if (top && name == "g") {
            std::string l = n.attr("inkscape:label");
            if (l.empty()) l = n.attr("id");
            if (l.empty()) l = "g" + std::to_string(out_.layers.size() + 1);
            out_.layers.push_back({l, false});
        }
        return;
    }
    static const std::set<std::string> QUIET = {"title", "desc", "metadata", "style", "script", "defs", "symbol",
                                                "linearGradient", "radialGradient", "stop", "marker", "namedview"};
    if (QUIET.count(name)) return;
    static const std::set<std::string> SKIPPED = {"image", "clipPath", "mask", "pattern", "filter", "foreignObject", "textPath"};
    if (SKIPPED.count(name)) return skip(name);
    vec::Affine m = parent;
    if (n.has("transform")) {
        const auto t = parseTransform(n.attr("transform"));
        if (!t) return skip("transform");
        m = t->then(parent);
    }
    const bool hidden = property(n, "visibility") == "hidden" || property(n, "visibility") == "collapse";
    auto num = [&](const char* k, double ref = 0) { return userLength(n.attr(k), ref); };
    if (name == "g" || name == "a" || name == "switch") {
        std::string l = layer;
        if (top) {
            l = n.attr("inkscape:label");
            if (l.empty()) l = n.attr("id");
            if (l.empty()) l = "g" + std::to_string(out_.layers.size() + 1);
            out_.layers.push_back({l, !hidden});
        }
        return children(n, m, l, false);
    }
    if (name == "svg") {
        const vec::Affine vp = viewport(n, num("width"), num("height")).then(vec::translate(num("x"), num("y")));
        return children(n, vp.then(m), layer, false);
    }
    if (name == "use") {
        std::string href = n.attr("href");
        if (href.empty()) href = n.attr("xlink:href");
        const auto it = href.size() > 1 && href[0] == '#' ? ids_.find(href.substr(1)) : ids_.end();
        if (it == ids_.end()) return skip("use:ref");
        if (useDepth_ >= SVG_USE_DEPTH) return skip("use:cycle");
        ++useDepth_;
        const vec::Affine at = vec::translate(num("x"), num("y")).then(m);
        const Node& ref = *it->second;
        if (local(ref.name) == "symbol") {
            children(ref, viewport(ref, num("width"), num("height")).then(at), layer, false);
        } else {
            element(ref, at, layer, false);
        }
        --useDepth_;
        return;
    }
    if (hidden) return;
    if (name == "path") return path(n.attr("d"), m, layer);
    if (name == "line") return line(Point2(num("x1"), num("y1")), Point2(num("x2"), num("y2")), m, layer);
    if (name == "polyline" || name == "polygon") {
        Numbers s(n.attr("points"));
        std::vector<Point2> pts;
        while (auto x = s.next()) {
            const auto y = s.next();
            if (!y) break;
            pts.emplace_back(*x, *y);
        }
        for (size_t i = 0; i + 1 < pts.size(); ++i) line(pts[i], pts[i + 1], m, layer);
        if (name == "polygon" && pts.size() > 2) line(pts.back(), pts.front(), m, layer);
        return;
    }
    if (name == "rect") {
        const double x = num("x"), y = num("y"), w = num("width"), h = num("height");
        if (!(w > 0) || !(h > 0)) return skip("rect:zero");
        double rx = n.has("rx") ? num("rx") : -1, ry = n.has("ry") ? num("ry") : -1;
        if (rx < 0) rx = std::max(ry, 0.0);
        if (ry < 0) ry = rx;
        rx = std::min(rx, w / 2), ry = std::min(ry, h / 2);
        if (rx <= 0 || ry <= 0) {
            line(Point2(x, y), Point2(x + w, y), m, layer);
            line(Point2(x + w, y), Point2(x + w, y + h), m, layer);
            line(Point2(x + w, y + h), Point2(x, y + h), m, layer);
            line(Point2(x, y + h), Point2(x, y), m, layer);
            return;
        }
        line(Point2(x + rx, y), Point2(x + w - rx, y), m, layer);
        line(Point2(x + w, y + ry), Point2(x + w, y + h - ry), m, layer);
        line(Point2(x + w - rx, y + h), Point2(x + rx, y + h), m, layer);
        line(Point2(x, y + h - ry), Point2(x, y + ry), m, layer);
        const Point2 corners[4] = {{x + w - rx, y + ry}, {x + w - rx, y + h - ry}, {x + rx, y + h - ry}, {x + rx, y + ry}};
        for (int k = 0; k < 4; ++k) {
            VectorCurve e;
            e.kind = VectorKind::EllipseArc;
            e.center = corners[k];
            e.rx = rx, e.ry = ry;
            e.a0 = vec::norm2pi((k + 3) * PI / 2);
            e.a1 = vec::norm2pi((k + 4) * PI / 2);
            add(e, m, layer);
        }
        return;
    }
    if (name == "circle" || name == "ellipse") {
        VectorCurve e;
        e.center = Point2(num("cx"), num("cy"));
        if (name == "circle") {
            e.kind = VectorKind::Circle;
            e.r = num("r");
            if (!(e.r > 0)) return skip("circle:zero");
        } else {
            e.kind = VectorKind::Ellipse;
            e.rx = num("rx"), e.ry = num("ry");
            if (!(e.rx > 0) || !(e.ry > 0)) return skip("ellipse:zero");
        }
        return add(e, m, layer);
    }
    if (name == "text") return text(n, m, layer);
    if (!n.children.empty()) return children(n, m, layer, false);
    skip(name);
}

Result<VectorDrawing> Svg::run() {
    if (local(root_.name) != "svg") return Error("IO_SVG_PARSE").with("line", double(root_.line)).with("detail", std::string("the root is not <svg>"));
    Numbers vb(root_.attr("viewBox"));
    std::vector<double> v;
    while (auto x = vb.next()) v.push_back(*x);
    const bool box = v.size() == 4 && v[2] > 0 && v[3] > 0;
    double wmm = lengthMm(root_.attr("width")).value_or(box ? v[2] * SVG_PX_MM : 0);
    double hmm = lengthMm(root_.attr("height")).value_or(box ? v[3] * SVG_PX_MM : 0);
    vec::Affine m = vec::scale(SVG_PX_MM, SVG_PX_MM);
    if (box && wmm > 0 && hmm > 0) {
        double sx = wmm / v[2], sy = hmm / v[3];
        if (trim(root_.attr("preserveAspectRatio")).rfind("none", 0) != 0) sx = sy = std::min(sx, sy);
        m = vec::scale(sx, sy);
    }
    m = m.then(vec::scale(1, -1));
    children(root_, m, std::string(), true);
    out_.unitMm = 1;
    out_.unitsFromFile = true;
    return std::move(out_);
}

Result<std::string> gunzip(const std::string& z) {
    auto bad = [] { return Error("IO_SVG_PARSE").with("line", 1.0).with("detail", std::string("a bad gzip stream")); };
    if (z.size() < 18 || static_cast<unsigned char>(z[2]) != 8) return bad();
    const unsigned flags = static_cast<unsigned char>(z[3]);
    size_t i = 10;
    if (flags & 4) {
        if (i + 2 > z.size()) return bad();
        i += 2 + (size_t(static_cast<unsigned char>(z[i])) | size_t(static_cast<unsigned char>(z[i + 1])) << 8);
    }
    for (unsigned f : {8u, 16u})
        if (flags & f) {
            const size_t e = z.find('\0', i);
            if (e == std::string::npos) return bad();
            i = e + 1;
        }
    if (flags & 2) i += 2;
    if (i >= z.size()) return bad();
    const std::string wrapped = std::string("\x78\x01", 2) + z.substr(i);
    auto out = appearance::zlibInflate(wrapped);
    if (!out) return bad();
    if (out->size() > SVG_MAX_BYTES) return Error("IO_SVG_LIMIT").with("name", std::string("size"));
    return std::string(out->begin(), out->end());
}

}

Result<VectorDrawing> readSvg(const std::string& bytes) {
    std::string text = bytes;
    if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0x1f && static_cast<unsigned char>(bytes[1]) == 0x8b) {
        auto u = gunzip(bytes);
        if (!u) return u.error();
        text = std::move(*u);
    }
    if (text.size() > SVG_MAX_BYTES) return Error("IO_SVG_LIMIT").with("name", std::string("size"));
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    Xml xml(text);
    auto root = xml.parse();
    if (!root) return root.error();
    return Svg(**root).run();
}

}
