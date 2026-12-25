// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fcstd/import_internal.h"

#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>

namespace construe::fcstd::detail {

namespace {

std::optional<std::pair<const Object*, std::string>> sketchFeature(Ctx& c, const std::string& tagHex) {
    unsigned long tag = 0;
    try {
        tag = std::stoul(tagHex, nullptr, 16);
    } catch (...) {
        return std::nullopt;
    }
    const Object* sketch = nullptr;
    for (const auto& o : c.fc.objects)
        if (o.type == "Sketcher::SketchObject" && !o.id.empty() && o.id == std::to_string(tag)) sketch = &o;
    if (!sketch || !c.sketches.count(sketch->name)) return std::nullopt;
    std::string feature;
    for (const auto& o : c.fc.objects) {
        if (o.type != "PartDesign::Pad" && o.type != "PartDesign::Pocket") continue;
        const Property* p = o.prop("Profile");
        if (!p || p->linkSub().object != sketch->name) continue;
        auto f = c.featureOf.find(o.name);
        if (f == c.featureOf.end()) continue;
        if (!feature.empty()) return std::nullopt;
        feature = f->second;
    }
    if (feature.empty()) return std::nullopt;
    return std::make_pair(sketch, feature);
}

std::optional<std::map<long, Ctx::HashedString>> readHasher(const Ctx& c) {
    auto it = c.fc.parts.find("StringHasher.Table.txt");
    if (it == c.fc.parts.end()) return std::nullopt;
    std::istringstream in(it->second);
    std::string line;
    if (!std::getline(in, line) || line.rfind("StringTableStart v1", 0) != 0) return std::nullopt;
    std::map<long, Ctx::HashedString> out;
    long id = 0, prevFlags = -1;
    std::vector<long> prevRefs;
    auto hex = [](const std::string& t, long& v) {
        try {
            size_t n = 0;
            v = std::stol(t, &n, 16);
            return n == t.size();
        } catch (...) {
            return false;
        }
    };
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const size_t sp = line.find(' ');
        const std::string head = line.substr(0, sp);
        std::string text = sp == std::string::npos ? std::string() : line.substr(sp + 1);
        std::vector<std::string> parts;
        size_t b = 0;
        for (size_t i = 1; i <= head.size(); ++i)
            if (i == head.size() || (head[i] == '.' && i > b)) {
                parts.push_back(head.substr(b, i - b));
                b = i + 1;
            }
        if (parts.size() < 2) return std::nullopt;
        long d = 0, flags = 0;
        if (!hex(parts[0], d) || !hex(parts[1], flags)) return std::nullopt;
        id = d < 0 ? id - d : d;
        std::vector<long> refs;
        const bool delta = flags == prevFlags && prevRefs.size() == parts.size() - 2;
        for (size_t k = 2; k < parts.size(); ++k) {
            long v = 0;
            if (!hex(parts[k], v)) return std::nullopt;
            refs.push_back(delta ? prevRefs[k - 2] + v : id - v);
        }
        Ctx::HashedString h;
        size_t r = 0;
        if (flags & 0x8) {
            if (r >= refs.size()) return std::nullopt;
            h.postfix = refs[r++];
        }
        if (flags & 0x70) {
            if (r >= refs.size()) return std::nullopt;
            h.prefix = refs[r++];
            h.prefixIndex = (flags & 0x40) != 0;
        }
        h.indexed = (flags & 0x4) != 0;
        if (flags == 0) {
            const size_t colon = text.find(':');
            if (colon == std::string::npos) return std::nullopt;
            text = text.substr(colon + 1);
        }
        if (flags & 0x3) return std::nullopt;
        h.text = text;
        out[id] = h;
        prevFlags = flags, prevRefs = refs;
    }
    return out;
}

std::string withIndex(std::string s, long index) {
    while (!s.empty() && std::isdigit(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s + std::to_string(index);
}

std::optional<std::string> expandString(const std::map<long, Ctx::HashedString>& t, long id, long index, int depth = 0) {
    auto it = t.find(id);
    if (it == t.end() || depth > 64) return std::nullopt;
    const Ctx::HashedString& h = it->second;
    std::string s;
    if (h.prefix) {
        auto p = expandString(t, h.prefix, h.prefixIndex ? index : -1, depth + 1);
        if (!p) return std::nullopt;
        s = *p;
        if (!h.prefixIndex && h.indexed && index >= 0) s = withIndex(s, index);
    } else {
        s = h.text;
        if (h.indexed && index >= 0) s = withIndex(s, index);
    }
    if (h.postfix) {
        auto p = expandString(t, h.postfix, -1, depth + 1);
        if (!p) return std::nullopt;
        s += *p;
    }
    return s;
}

std::string elementName(Ctx& c, const std::string& element) {
    if (element.size() < 2 || element[0] != ';') return {};
    const size_t dot = element.rfind('.');
    if (dot == std::string::npos || dot < 1) return {};
    std::string name = element.substr(1, dot - 1);
    if (name.empty() || name[0] != '#') return name.find('#') == std::string::npos ? name : std::string();
    if (!c.hasher) c.hasher = readHasher(c).value_or(std::map<long, Ctx::HashedString>{});
    size_t i = 1;
    while (i < name.size() && std::isxdigit(static_cast<unsigned char>(name[i]))) ++i;
    long id = 0, index = -1;
    try {
        id = std::stol(name.substr(1, i - 1), nullptr, 16);
        if (i < name.size() && name[i] == ':') {
            size_t j = ++i;
            while (j < name.size() && std::isxdigit(static_cast<unsigned char>(name[j]))) ++j;
            if (j > i) index = std::stol(name.substr(i, j - i), nullptr, 16);
            i = j;
        }
    } catch (...) {
        return {};
    }
    auto head = expandString(*c.hasher, id, index);
    if (!head) return {};
    const std::string out = *head + name.substr(i);
    return out.find('#') == std::string::npos ? out : std::string();
}

std::optional<std::string> firstResolved(Ctx& c, const std::vector<std::string>& names, naming::EntityKind kind) {
    auto st = c.state();
    if (!st) return std::nullopt;
    for (const auto& n : names) {
        const auto r = naming::resolve(n, kind, st->names);
        if (r.status == naming::ResolveStatus::Exact && r.entities.size() == 1) return n;
    }
    return std::nullopt;
}

}

std::optional<std::string> edgeFromElementName(Ctx& c, const std::string& element) {
    const std::string name = elementName(c, element);
    if (name.empty()) return std::nullopt;
    const std::string links = R"(((;:M\d*;[A-Z]+)?;:H-?[0-9a-f]+(:\d+)?,E)*$)";
    static const std::regex bottom("^g(\\d+);SKT;:H([0-9a-f]+),E" + links);
    static const std::regex top("^g(\\d+);SKT;:H([0-9a-f]+),E;:G;XTR;:H\\2:7,F;:U;XTR;:H\\2:7,E" + links);
    static const std::regex vertical("^g(\\d+)v([12]);SKT;:H([0-9a-f]+),V;:G;XTR;:H\\3:7,E" + links);
    std::smatch m;
    auto curveOf = [&](const SketchMap& sm, int geo) -> std::string {
        auto e = sm.curve.find(geo - 1);
        return e == sm.curve.end() ? std::string() : e->second;
    };
    if (std::regex_match(name, m, top) || std::regex_match(name, m, bottom)) {
        const bool isTop = name.find(";:U;XTR;") != std::string::npos;
        auto sf = sketchFeature(c, m[2].str());
        if (!sf) return std::nullopt;
        const std::string e = curveOf(c.sketches.at(sf->first->name), std::stoi(m[1].str()));
        if (e.empty()) return std::nullopt;
        const std::string side = sf->second + ".side(" + e + ")", cap = sf->second + (isTop ? ".cap(end)" : ".cap(start)");
        return firstResolved(c, {"E{" + cap + "|" + side + "}", "E{" + side + "|" + cap + "}"}, naming::EntityKind::Edge);
    }
    if (std::regex_match(name, m, vertical)) {
        auto sf = sketchFeature(c, m[3].str());
        if (!sf) return std::nullopt;
        const auto& sm = c.sketches.at(sf->first->name);
        auto data = sketchData(*sf->first);
        const int k = std::stoi(m[1].str()), j = std::stoi(m[2].str());
        if (!data || k < 1 || size_t(k) > data->geometry.size()) return std::nullopt;
        const auto& gk = data->geometry[size_t(k - 1)];
        if (gk.kind != SkGeometry::Kind::Line) return std::nullopt;
        const Point2 v = j == 1 ? gk.p1 : gk.p2;
        std::string other;
        for (size_t i = 0; i < data->geometry.size(); ++i) {
            const auto& g = data->geometry[i];
            if (int(i) == k - 1 || g.kind != SkGeometry::Kind::Line || g.construction) continue;
            const double tol = 1e-9 * std::max(1.0, (g.p2 - g.p1).norm());
            if ((g.p1 - v).norm() <= tol || (g.p2 - v).norm() <= tol) {
                if (!other.empty()) return std::nullopt;
                other = curveOf(sm, int(i) + 1);
            }
        }
        const std::string a = curveOf(sm, k);
        if (a.empty() || other.empty()) return std::nullopt;
        const std::string sa = sf->second + ".side(" + a + ")", sb = sf->second + ".side(" + other + ")";
        return firstResolved(c, {"E{" + sa + "|" + sb + "}", "E{" + sb + "|" + sa + "}"}, naming::EntityKind::Edge);
    }
    return std::nullopt;
}

std::optional<std::string> vertexFromElementName(Ctx& c, const std::string& element) {
    const std::string name = elementName(c, element);
    if (name.empty()) return std::nullopt;
    const std::string links = R"(((;:M\d*;[A-Z]+)?;:H-?[0-9a-f]+(:\d+)?,V)*$)";
    static const std::regex bottom("^g(\\d+)v([12]);SKT;:H([0-9a-f]+),V" + links);
    static const std::regex top("^g(\\d+);SKT;:H([0-9a-f]+),E;:G;XTR;:H\\2:7,F;:U;XTR;:H\\2:7,E;:U(2?);XTR;:H\\2:\\d+,V" + links);
    static const std::regex topOfSide("^g(\\d+)v([12]);SKT;:H([0-9a-f]+),V;:G;XTR;:H\\3:7,E;:U;XTR;:H\\3:7,V" + links);
    std::smatch m;
    int k = 0, j = 0;
    std::string tag;
    bool isTop = false;
    if (std::regex_match(name, m, bottom)) k = std::stoi(m[1].str()), j = std::stoi(m[2].str()), tag = m[3].str();
    else if (std::regex_match(name, m, top)) k = std::stoi(m[1].str()), j = m[3].str().empty() ? 1 : 2, tag = m[2].str(), isTop = true;
    else if (std::regex_match(name, m, topOfSide)) k = std::stoi(m[1].str()), j = std::stoi(m[2].str()), tag = m[3].str(), isTop = true;
    else return std::nullopt;
    auto sf = sketchFeature(c, tag);
    if (!sf) return std::nullopt;
    const auto& sm = c.sketches.at(sf->first->name);
    auto data = sketchData(*sf->first);
    if (!data || k < 1 || size_t(k) > data->geometry.size()) return std::nullopt;
    const auto& gk = data->geometry[size_t(k - 1)];
    if (gk.kind != SkGeometry::Kind::Line) return std::nullopt;
    const Point2 v = j == 1 ? gk.p1 : gk.p2;
    std::string other;
    for (size_t i = 0; i < data->geometry.size(); ++i) {
        const auto& g = data->geometry[i];
        if (int(i) == k - 1 || g.kind != SkGeometry::Kind::Line || g.construction) continue;
        const double tol = 1e-9 * std::max(1.0, (g.p2 - g.p1).norm());
        if ((g.p1 - v).norm() <= tol || (g.p2 - v).norm() <= tol) {
            if (!other.empty()) return std::nullopt;
            auto e = sm.curve.find(int(i));
            if (e == sm.curve.end()) return std::nullopt;
            other = e->second;
        }
    }
    auto a = sm.curve.find(k - 1);
    if (a == sm.curve.end() || other.empty()) return std::nullopt;
    const std::string f = sf->second;
    std::vector<std::string> parts = {f + (isTop ? ".cap(end)" : ".cap(start)"), f + ".side(" + a->second + ")", f + ".side(" + other + ")"};
    std::sort(parts.begin(), parts.end());
    std::vector<std::string> names;
    do names.push_back("V{" + parts[0] + "|" + parts[1] + "|" + parts[2] + "}");
    while (std::next_permutation(parts.begin(), parts.end()));
    return firstResolved(c, names, naming::EntityKind::Vertex);
}

std::optional<std::string> faceFromElementName(Ctx& c, const std::string& shadow) {
    const std::string name = elementName(c, shadow);
    if (name.empty()) return std::nullopt;
    static const std::regex side(R"(^g(\d+);SKT;:H([0-9a-f]+),E;:G;XTR;:H\2:7,F(;.*)?$)");
    static const std::regex cap(R"(^g(\d+);SKT;:H([0-9a-f]+),E;FAC;:H\2:4,F(;:G0;XTR;:H\2:8,F)?(;.*)?$)");
    std::smatch m;
    std::string role;
    if (std::regex_match(name, m, side)) role = "side";
    else if (std::regex_match(name, m, cap)) role = m[3].matched ? "cap(end)" : "cap(start)";
    else return std::nullopt;
    auto sf = sketchFeature(c, m[2].str());
    if (!sf) return std::nullopt;
    if (role != "side") return sf->second + "." + role;
    const auto& sm = c.sketches.at(sf->first->name);
    auto e = sm.curve.find(std::stoi(m[1].str()) - 1);
    if (e == sm.curve.end()) return std::nullopt;
    return sf->second + ".side(" + e->second + ")";
}

}
