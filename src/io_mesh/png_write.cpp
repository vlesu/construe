// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_mesh/png_write.h"

#include "io_mesh/deflate.h"
#include "io_mesh/mesh_export.h"

namespace construe::exchange {

namespace {

void be32(std::string& s, uint32_t v) {
    for (int i = 3; i >= 0; --i) s.push_back(char((v >> (8 * i)) & 0xff));
}

void chunk(std::string& out, const char* type, const std::string& data) {
    be32(out, uint32_t(data.size()));
    const std::string td = std::string(type, 4) + data;
    out += td;
    be32(out, crc32(td));
}

}

std::string encodePng(int width, int height, const std::vector<uint8_t>& rgba) {
    std::string out("\x89PNG\r\n\x1a\n", 8);
    std::string ihdr;
    be32(ihdr, uint32_t(width));
    be32(ihdr, uint32_t(height));
    ihdr += std::string("\x08\x06\x00\x00\x00", 5);
    chunk(out, "IHDR", ihdr);
    std::string raw;
    raw.reserve(size_t(height) * (size_t(width) * 4 + 1));
    for (int y = 0; y < height; ++y) {
        raw.push_back('\0');
        raw.append(reinterpret_cast<const char*>(rgba.data()) + size_t(y) * size_t(width) * 4, size_t(width) * 4);
    }
    chunk(out, "IDAT", zlibCompress(raw));
    chunk(out, "IEND", "");
    return out;
}

}
