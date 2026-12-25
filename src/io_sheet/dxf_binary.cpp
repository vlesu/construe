// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_sheet/dxf_binary.h"

#include "base_util/charconv.h"

#include <charconv>
#include <cstdint>
#include <cstring>

namespace construe::exchange::dxf {

ValueType valueType(int code) {
    auto in = [code](int a, int b) { return code >= a && code <= b; };
    if (in(10, 59) || in(110, 149) || in(210, 239) || in(460, 469) || in(1010, 1059)) return ValueType::Double;
    if (in(60, 79) || in(170, 179) || in(270, 289) || in(370, 389) || in(400, 409) || in(1060, 1070)) return ValueType::Int16;
    if (in(90, 99) || in(420, 429) || in(440, 459) || code == 1071) return ValueType::Int32;
    if (in(160, 169)) return ValueType::Int64;
    if (in(290, 299)) return ValueType::Bool;
    if (in(310, 319) || code == 1004) return ValueType::Binary;
    return ValueType::String;
}

namespace {

void le(std::string& out, uint64_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) out += char((v >> (8 * i)) & 0xFF);
}

bool integer(std::string_view s, long long& v) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

}

std::optional<std::string> toBinary(const std::string& ascii) {
    static const unsigned char sentinel[] = {0x41, 0x75, 0x74, 0x6F, 0x43, 0x41, 0x44, 0x20, 0x42, 0x69, 0x6E,
                                             0x61, 0x72, 0x79, 0x20, 0x44, 0x58, 0x46, 0x0D, 0x0A, 0x1A, 0x00};
    std::string out(reinterpret_cast<const char*>(sentinel), sizeof sentinel);
    size_t pos = 0;
    auto line = [&](std::string_view& l) {
        const size_t e = ascii.find("\r\n", pos);
        if (e == std::string::npos) return false;
        l = std::string_view(ascii).substr(pos, e - pos);
        pos = e + 2;
        return true;
    };
    while (pos < ascii.size()) {
        std::string_view c, v;
        if (!line(c) || !line(v)) return std::nullopt;
        while (!c.empty() && c.front() == ' ') c.remove_prefix(1);
        long long code = 0;
        if (!integer(c, code) || code < 0 || code > 1071) return std::nullopt;
        le(out, uint64_t(code), 2);
        long long n = 0;
        switch (valueType(int(code))) {
        case ValueType::String:
            out.append(v.data(), v.size());
            out += '\0';
            break;
        case ValueType::Double: {
            double d = 0;
            const auto r = parseDouble(v.data(), v.data() + v.size(), d);
            if (r.ec != std::errc() || r.ptr != v.data() + v.size()) return std::nullopt;
            uint64_t bits = 0;
            std::memcpy(&bits, &d, sizeof bits);
            le(out, bits, 8);
            break;
        }
        case ValueType::Int16:
            if (!integer(v, n) || n < -32768 || n > 32767) return std::nullopt;
            le(out, uint64_t(n), 2);
            break;
        case ValueType::Int32:
            if (!integer(v, n) || n < INT32_MIN || n > INT32_MAX) return std::nullopt;
            le(out, uint64_t(n), 4);
            break;
        case ValueType::Int64:
            if (!integer(v, n)) return std::nullopt;
            le(out, uint64_t(n), 8);
            break;
        case ValueType::Bool:
            if (!integer(v, n) || n < 0 || n > 255) return std::nullopt;
            out += char(n);
            break;
        case ValueType::Binary: {
            if (v.size() % 2 || v.size() / 2 > 127) return std::nullopt;
            out += char(v.size() / 2);
            for (size_t i = 0; i < v.size(); i += 2) {
                const int h = hexDigit(v[i]), l = hexDigit(v[i + 1]);
                if (h < 0 || l < 0) return std::nullopt;
                out += char(h * 16 + l);
            }
            break;
        }
        }
    }
    return out;
}

}
