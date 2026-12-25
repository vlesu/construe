// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "appearance/png.h"

#include <array>
#include <cstdlib>
#include <optional>
#include <string>

namespace construe::appearance {

namespace {

struct Bits {
    const uint8_t* p;
    size_t n, pos = 0;
    uint32_t buf = 0;
    int cnt = 0;
    bool fail = false;
    int bit() {
        if (cnt == 0) {
            if (pos >= n) {
                fail = true;
                return 0;
            }
            buf = p[pos++], cnt = 8;
        }
        const int b = int(buf & 1);
        buf >>= 1, --cnt;
        return b;
    }
    uint32_t bits(int k) {
        uint32_t v = 0;
        for (int i = 0; i < k; ++i) v |= uint32_t(bit()) << i;
        return v;
    }
    void align() { cnt = 0; }
};

struct Huffman {
    std::array<int, 16> count{};
    std::vector<int> symbol;
    bool build(const std::vector<int>& lengths) {
        count.fill(0);
        for (int l : lengths) ++count[size_t(l)];
        count[0] = 0;
        std::array<int, 16> offs{};
        for (int i = 1; i < 16; ++i) offs[size_t(i)] = offs[size_t(i - 1)] + count[size_t(i - 1)];
        symbol.assign(lengths.size(), 0);
        for (size_t s = 0; s < lengths.size(); ++s)
            if (lengths[s]) symbol[size_t(offs[size_t(lengths[s])]++)] = int(s);
        return true;
    }
    int decode(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= b.bit();
            const int c = count[size_t(len)];
            if (code - c < first) return symbol[size_t(index + (code - first))];
            index += c, first += c, first <<= 1, code <<= 1;
            if (b.fail) return -1;
        }
        return -1;
    }
};

const int LEN_BASE[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const int LEN_EXTRA[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const int DIST_BASE[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const int DIST_EXTRA[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool inflateBlock(Bits& b, std::vector<uint8_t>& out, const Huffman& lit, const Huffman& dist) {
    for (;;) {
        const int s = lit.decode(b);
        if (s < 0 || b.fail) return false;
        if (s < 256) {
            out.push_back(uint8_t(s));
        } else if (s == 256) {
            return true;
        } else {
            const int li = s - 257;
            if (li >= 29) return false;
            const int len = LEN_BASE[li] + int(b.bits(LEN_EXTRA[li]));
            const int ds = dist.decode(b);
            if (ds < 0 || ds >= 30) return false;
            const size_t d = size_t(DIST_BASE[ds] + int(b.bits(DIST_EXTRA[ds])));
            if (d > out.size() || b.fail) return false;
            for (int k = 0; k < len; ++k) out.push_back(out[out.size() - d]);
        }
    }
}

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | uint32_t(p[3]); }

Error formatError(const std::string& detail) { return Error("APPEARANCE_IMAGE_FORMAT").with("detail", detail); }

const char SIGNATURE[8] = {'\x89', 'P', 'N', 'G', '\r', '\n', '\x1a', '\n'};

}

std::optional<std::vector<uint8_t>> zlibInflate(std::string_view data) {
    if (data.size() < 6) return std::nullopt;
    const auto* p = reinterpret_cast<const uint8_t*>(data.data());
    if ((p[0] & 0x0f) != 8 || ((p[0] << 8) | p[1]) % 31 != 0 || (p[1] & 0x20)) return std::nullopt;
    Bits b{p + 2, data.size() - 2};
    std::vector<uint8_t> out;
    int last = 0;
    do {
        last = b.bit();
        const uint32_t type = b.bits(2);
        if (b.fail) return std::nullopt;
        if (type == 0) {
            b.align();
            if (b.pos + 4 > b.n) return std::nullopt;
            const size_t len = size_t(b.p[b.pos]) | size_t(b.p[b.pos + 1]) << 8;
            const size_t nlen = size_t(b.p[b.pos + 2]) | size_t(b.p[b.pos + 3]) << 8;
            if ((len ^ 0xffff) != nlen) return std::nullopt;
            b.pos += 4;
            if (b.pos + len > b.n) return std::nullopt;
            out.insert(out.end(), b.p + b.pos, b.p + b.pos + len);
            b.pos += len;
        } else if (type == 1) {
            std::vector<int> l(288);
            for (int i = 0; i < 288; ++i) l[size_t(i)] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            std::vector<int> d(30, 5);
            Huffman lit, dist;
            lit.build(l), dist.build(d);
            if (!inflateBlock(b, out, lit, dist)) return std::nullopt;
        } else if (type == 2) {
            const int hlit = int(b.bits(5)) + 257, hdist = int(b.bits(5)) + 1, hclen = int(b.bits(4)) + 4;
            static const int ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            std::vector<int> cl(19, 0);
            for (int i = 0; i < hclen; ++i) cl[size_t(ORDER[i])] = int(b.bits(3));
            Huffman clh;
            clh.build(cl);
            std::vector<int> lens;
            while (int(lens.size()) < hlit + hdist) {
                const int s = clh.decode(b);
                if (s < 0 || b.fail) return std::nullopt;
                if (s < 16) {
                    lens.push_back(s);
                } else if (s == 16) {
                    if (lens.empty()) return std::nullopt;
                    const int prev = lens.back(), r = 3 + int(b.bits(2));
                    for (int k = 0; k < r; ++k) lens.push_back(prev);
                } else {
                    const int r = s == 17 ? 3 + int(b.bits(3)) : 11 + int(b.bits(7));
                    for (int k = 0; k < r; ++k) lens.push_back(0);
                }
            }
            if (int(lens.size()) != hlit + hdist) return std::nullopt;
            Huffman lit, dist;
            lit.build(std::vector<int>(lens.begin(), lens.begin() + hlit));
            dist.build(std::vector<int>(lens.begin() + hlit, lens.end()));
            if (!inflateBlock(b, out, lit, dist)) return std::nullopt;
        } else {
            return std::nullopt;
        }
    } while (!last);
    return out;
}

std::optional<std::pair<int, int>> pngSize(std::string_view data) {
    if (data.size() < 24 || data.compare(0, 8, std::string_view(SIGNATURE, 8)) != 0 || data.compare(12, 4, "IHDR") != 0)
        return std::nullopt;
    const auto* p = reinterpret_cast<const uint8_t*>(data.data());
    return std::pair<int, int>(int(be32(p + 16)), int(be32(p + 20)));
}

Result<Image> decodePng(std::string_view data) {
    if (data.size() < 8 || data.compare(0, 8, std::string_view(SIGNATURE, 8)) != 0) return formatError("not a PNG");
    const auto* p = reinterpret_cast<const uint8_t*>(data.data());
    size_t pos = 8;
    int width = 0, height = 0, depth = 0, colorType = 0, interlace = 0;
    std::string idat;
    std::vector<std::array<uint8_t, 4>> palette;
    bool header = false, end = false;
    while (pos + 8 <= data.size() && !end) {
        const uint32_t len = be32(p + pos);
        const std::string_view type(data.data() + pos + 4, 4);
        if (pos + 12 + size_t(len) > data.size()) return formatError("truncated");
        const uint8_t* c = p + pos + 8;
        if (type == "IHDR") {
            if (len != 13) return formatError("IHDR");
            width = int(be32(c)), height = int(be32(c + 4)), depth = c[8], colorType = c[9], interlace = c[12];
            header = true;
        } else if (type == "PLTE") {
            for (uint32_t i = 0; i + 2 < len; i += 3) palette.push_back({c[i], c[i + 1], c[i + 2], 255});
        } else if (type == "tRNS") {
            if (colorType == 3)
                for (uint32_t i = 0; i < len && i < palette.size(); ++i) palette[i][3] = c[i];
        } else if (type == "IDAT") {
            idat.append(reinterpret_cast<const char*>(c), len);
        } else if (type == "IEND") {
            end = true;
        }
        pos += 12 + size_t(len);
    }
    if (!header || width <= 0 || height <= 0 || width > 65535 || height > 65535) return formatError("IHDR");
    if (depth != 8) return formatError("bit depth " + std::to_string(depth));
    if (interlace != 0) return formatError("interlaced");
    int channels = 0;
    switch (colorType) {
    case 0: channels = 1; break;
    case 2: channels = 3; break;
    case 3: channels = 1; break;
    case 4: channels = 2; break;
    case 6: channels = 4; break;
    default: return formatError("color type " + std::to_string(colorType));
    }
    if (colorType == 3 && palette.empty()) return formatError("palette");
    const auto raw = zlibInflate(idat);
    const size_t stride = size_t(width) * size_t(channels);
    if (!raw || raw->size() < (stride + 1) * size_t(height)) return formatError("corrupt data");
    std::vector<uint8_t> rows(stride * size_t(height));
    for (int y = 0; y < height; ++y) {
        const uint8_t filter = (*raw)[size_t(y) * (stride + 1)];
        const uint8_t* src = raw->data() + size_t(y) * (stride + 1) + 1;
        uint8_t* dst = rows.data() + size_t(y) * stride;
        const uint8_t* up = y > 0 ? dst - stride : nullptr;
        for (size_t x = 0; x < stride; ++x) {
            const int a = x >= size_t(channels) ? dst[x - size_t(channels)] : 0;
            const int b = up ? up[x] : 0;
            const int cc = (up && x >= size_t(channels)) ? up[x - size_t(channels)] : 0;
            int v = src[x];
            switch (filter) {
            case 0: break;
            case 1: v += a; break;
            case 2: v += b; break;
            case 3: v += (a + b) / 2; break;
            case 4: {
                const int pp = a + b - cc, pa = std::abs(pp - a), pb = std::abs(pp - b), pc = std::abs(pp - cc);
                v += (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : cc);
                break;
            }
            default: return formatError("filter " + std::to_string(filter));
            }
            dst[x] = uint8_t(v & 0xff);
        }
    }
    Image img;
    img.width = width, img.height = height;
    img.rgba.resize(size_t(width) * size_t(height) * 4);
    for (size_t i = 0; i < size_t(width) * size_t(height); ++i) {
        const uint8_t* s = rows.data() + i * size_t(channels);
        uint8_t* d = img.rgba.data() + 4 * i;
        switch (colorType) {
        case 0: d[0] = d[1] = d[2] = s[0], d[3] = 255; break;
        case 2: d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = 255; break;
        case 3: {
            if (s[0] >= palette.size()) return formatError("palette index");
            const auto& c = palette[s[0]];
            d[0] = c[0], d[1] = c[1], d[2] = c[2], d[3] = c[3];
            break;
        }
        case 4: d[0] = d[1] = d[2] = s[0], d[3] = s[1]; break;
        case 6: d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = s[3]; break;
        }
    }
    return img;
}

}
