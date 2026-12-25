// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_sheet/file_write.h"

#include "base_util/files.h"
#include "base_util/long_path.h"

#include <filesystem>
#include <fstream>
#include <string_view>

namespace construe::exchange {

Status writeFileAtomic(const std::string& path, const std::string& bytes) {
    namespace fs = std::filesystem;
    static constexpr std::string_view kTmpSuffix = ".construe-tmp";
    if (auto tooLong = pathTooLong(path, kTmpSuffix.size())) return Status(*tooLong);
    const fs::path target = u8path(path);
    fs::path tmp = target;
    tmp += kTmpSuffix;
    auto fail = [&](const std::string& detail) {
        std::error_code ec;
        fs::remove(tmp, ec);
        return Status(Error("IO_WRITE").with("detail", detail).with("file", path));
    };
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return fail("cannot open for writing");
        f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        f.flush();
        if (!f) return fail("write failed");
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) return fail(ec.message());
    return okStatus();
}

}
