// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_util/package_fs.h"

#include "base_util/files.h"

#include <system_error>

namespace construe {

namespace fs = std::filesystem;

bool badPackagePath(const std::string& p) {
    if (p.empty() || p[0] == '/' || p.find('\\') != std::string::npos || p.find(':') != std::string::npos) return true;
    size_t a = 0;
    while (a <= p.size()) {
        const size_t b = p.find('/', a);
        if (p.compare(a, b == std::string::npos ? std::string::npos : b - a, "..") == 0) return true;
        if (b == std::string::npos) break;
        a = b + 1;
    }
    return false;
}

bool badPackageName(const std::string& name) {
    return name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos ||
           name.find('\\') != std::string::npos;
}

Status createPackageFolder(const fs::path& dir) {
    std::error_code ec;
    if (fs::exists(dir, ec)) return Error("LIB_FOLDER_EXISTS").with("dir", u8str(dir));
    fs::create_directories(dir, ec);
    if (ec) return Error("IO_WRITE").with("path", u8str(dir));
    return okStatus();
}

}
