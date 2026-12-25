// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_util/files.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <system_error>

namespace construe {

namespace fs = std::filesystem;

std::string u8str(const fs::path& p) {
    const auto s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}

fs::path u8path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

std::string fileNameU8(const std::string& p) {
    const auto s = u8path(p).filename().u8string();
    return std::string(s.begin(), s.end());
}

std::string fileStem(const std::string& p) {
    const auto s = u8path(p).stem().u8string();
    return std::string(s.begin(), s.end());
}

std::vector<std::string> splitPathList(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t p = 0;
    while (p <= s.size()) {
        const size_t q = s.find(sep, p);
        std::string part = s.substr(p, q == std::string::npos ? std::string::npos : q - p);
        if (!part.empty()) out.push_back(std::move(part));
        if (q == std::string::npos) break;
        p = q + 1;
    }
    return out;
}

std::optional<std::string> readFileBytes(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) return std::nullopt;
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::nullopt;
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string absoluteU8(const std::string& p) {
    std::error_code ec;
    return u8str(fs::absolute(u8path(p), ec).lexically_normal());
}

std::string relativeU8(const std::string& path, const std::string& base) {
    std::error_code ec;
    return u8str(fs::relative(u8path(path), u8path(base), ec));
}

std::vector<std::pair<std::string, fs::path>> sortedSubdirs(const fs::path& dir) {
    std::vector<std::pair<std::string, fs::path>> out;
    std::error_code ec;
    for (fs::directory_iterator i(dir, ec), end; !ec && i != end; i.increment(ec)) {
        std::error_code e2;
        if (i->is_symlink(e2) || !i->is_directory(e2)) continue;
        out.push_back({u8str(i->path().filename()), i->path()});
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    return out;
}

}
