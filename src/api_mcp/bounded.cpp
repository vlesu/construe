// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_mcp/bounded.h"

#include <cmath>

namespace construe::api_mcp {

namespace {

constexpr size_t PART_OVERHEAD = 400;
constexpr size_t PREVIEW_FIELDS = 6;
constexpr size_t PREVIEW_TEXT = 80;

bool base64Char(char ch) {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '+' || ch == '/' || ch == '=' ||
           ch == '\r' || ch == '\n';
}

bool binaryText(const std::string& s) {
    if (s.size() < BINARY_MIN) return false;
    if (s.rfind("data:", 0) == 0 && s.find(";base64,") != std::string::npos) return true;
    for (const char ch : s)
        if (!base64Char(ch)) return false;
    return true;
}

bool numbers(const Json& a) {
    for (const auto& x : a)
        if (!x.is_number()) return false;
    return true;
}

size_t textSize(const std::string& s) {
    size_t n = 2;
    for (const char ch : s) {
        const auto u = static_cast<unsigned char>(ch);
        if (ch == '"' || ch == '\\' || ch == '\b' || ch == '\f' || ch == '\n' || ch == '\r' || ch == '\t') n += 2;
        else if (u < 0x20) n += 6;
        else n += 1;
    }
    return n;
}

void measureInto(const Json& v, size_t cap, size_t& n) {
    if (n > cap) return;
    if (v.is_string()) {
        n += textSize(v.get_ref<const std::string&>());
    } else if (v.is_array()) {
        n += 2 + (v.empty() ? 0 : v.size() - 1);
        for (const auto& x : v) {
            measureInto(x, cap, n);
            if (n > cap) return;
        }
    } else if (v.is_object()) {
        n += 2 + (v.empty() ? 0 : v.size() - 1);
        for (auto it = v.begin(); it != v.end(); ++it) {
            n += textSize(it.key()) + 1;
            measureInto(it.value(), cap, n);
            if (n > cap) return;
        }
    } else {
        n += v.dump().size();
    }
}

bool shortLists(const Json& v) {
    if (v.is_array()) {
        if (v.size() > LIST_LIMIT) return false;
        for (const auto& x : v)
            if (!shortLists(x)) return false;
    } else if (v.is_object()) {
        for (auto it = v.begin(); it != v.end(); ++it)
            if (!shortLists(it.value())) return false;
    }
    return true;
}

std::string token(const std::string& key) {
    std::string out;
    for (const char ch : key) {
        if (ch == '~') out += "~0";
        else if (ch == '/') out += "~1";
        else out += ch;
    }
    return out;
}

Json summary(const Json& v, const std::string& pointer) {
    Json s = {{"$more", pointer}};
    if (v.is_array()) {
        s["items"] = v.size();
    } else if (v.is_object()) {
        s["keys"] = v.size();
        size_t shown = 0;
        for (auto it = v.begin(); it != v.end() && shown < PREVIEW_FIELDS; ++it) {
            const Json& x = it.value();
            if (x.is_number() || x.is_boolean() || (x.is_string() && x.get_ref<const std::string&>().size() <= PREVIEW_TEXT)) {
                s[it.key()] = x;
                ++shown;
            }
        }
    } else if (v.is_string()) {
        s["chars"] = v.get_ref<const std::string&>().size();
    }
    return s;
}

}

double rounded(double v) {
    if (!std::isfinite(v) || v == 0) return v;
    const int exponent = int(std::floor(std::log10(std::abs(v))));
    const int shift = NUMBER_DIGITS - 1 - exponent;
    if (shift > 300 || shift < -300) return v;
    const double scale = std::pow(10.0, std::abs(shift));
    const double r = shift >= 0 ? std::round(v * scale) / scale : std::round(v / scale) * scale;
    return std::isfinite(r) ? r : v;
}

Json prepared(const Json& value, bool binary) {
    if (value.is_string()) {
        const auto& s = value.get_ref<const std::string&>();
        if (!binary && binaryText(s)) return Json{{"$omitted", "binary"}, {"chars", s.size()}};
        return value;
    }
    if (value.is_number_float()) return rounded(value.get<double>());
    if (value.is_array()) {
        if (!binary && value.size() > 3 * LIST_LIMIT && numbers(value)) return Json{{"$omitted", "binary"}, {"count", value.size()}};
        Json out = Json::array();
        for (const auto& x : value) out.push_back(prepared(x, binary));
        return out;
    }
    if (value.is_object()) {
        Json out = Json::object();
        for (auto it = value.begin(); it != value.end(); ++it) out[it.key()] = prepared(it.value(), binary);
        return out;
    }
    return value;
}

size_t measure(const Json& value, size_t cap) {
    size_t n = 0;
    measureInto(value, cap, n);
    return n;
}

bool fits(const Json& value, size_t limit) { return measure(value, limit) <= limit && shortLists(value); }

std::string utf8Prefix(const std::string& text, size_t bytes) {
    if (text.size() <= bytes) return text;
    size_t n = bytes;
    while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;
    return text.substr(0, n);
}

std::optional<Json> part(const Json& root, const std::string& path, size_t offset, size_t limit) {
    const Json* node = &root;
    try {
        const Json::json_pointer pointer(path);
        if (!root.contains(pointer)) return std::nullopt;
        node = &root.at(pointer);
    } catch (...) {
        return std::nullopt;
    }
    const size_t room = limit > PART_OVERHEAD ? limit - PART_OVERHEAD : limit;
    if (offset == 0 && fits(*node, room)) return Json{{"path", path}, {"value", *node}};
    Json out = {{"path", path}};
    if (node->is_string()) {
        const auto& s = node->get_ref<const std::string&>();
        size_t from = std::min(offset, s.size());
        while (from < s.size() && (static_cast<unsigned char>(s[from]) & 0xC0) == 0x80) ++from;
        size_t take = room;
        std::string chunk = utf8Prefix(s.substr(from), take);
        while (textSize(chunk) > room && take > 1) chunk = utf8Prefix(chunk, take = take * 3 / 4);
        out["text"] = chunk;
        out["offset"] = from;
        out["total"] = s.size();
        out["truncated"] = true;
        if (from + chunk.size() < s.size()) out["next"] = from + chunk.size();
        return out;
    }
    if (!node->is_array() && !node->is_object()) return Json{{"path", path}, {"value", *node}};
    const bool array = node->is_array();
    Json items = array ? Json::array() : Json::object();
    size_t used = measure(out, limit) + 80;
    size_t i = std::min(offset, node->size());
    auto it = node->begin();
    std::advance(it, long(i));
    for (; it != node->end() && items.size() < LIST_LIMIT; ++it, ++i) {
        const std::string pointer = path + "/" + (array ? std::to_string(i) : token(it.key()));
        const Json rep = fits(it.value(), room / 2) ? it.value() : summary(it.value(), pointer);
        const size_t size = measure(rep, limit) + (array ? 1 : textSize(it.key()) + 2);
        if (used + size > room && !items.empty()) break;
        used += size;
        if (array) items.push_back(rep);
        else items[it.key()] = rep;
    }
    out[array ? "items" : "value"] = items;
    out["offset"] = std::min(offset, node->size());
    out["total"] = node->size();
    out["truncated"] = true;
    if (i < node->size()) out["next"] = i;
    return out;
}

Json clipped(const Json& value, size_t limit) {
    if (value.is_string()) {
        const auto& s = value.get_ref<const std::string&>();
        if (s.size() <= limit / 4) return value;
        return utf8Prefix(s, limit / 4) + "…";
    }
    if (value.is_array()) {
        Json out = Json::array();
        for (size_t i = 0; i < value.size() && i < LIST_LIMIT; ++i) out.push_back(clipped(value[i], limit));
        return out;
    }
    if (value.is_object()) {
        Json out = Json::object();
        for (auto it = value.begin(); it != value.end(); ++it) out[it.key()] = clipped(it.value(), limit);
        return out;
    }
    return value;
}

}
