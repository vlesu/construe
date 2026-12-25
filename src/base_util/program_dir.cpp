// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_util/program_dir.h"

#include "base_util/files.h"

#include <filesystem>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>

#include <cstdint>
#include <vector>
#endif

namespace construe {

namespace fs = std::filesystem;

std::string executableDirectory() {
    std::error_code ec;
#ifdef _WIN32
    std::wstring buf(1024, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return {};
        if (n < buf.size()) {
            buf.resize(n);
            break;
        }
        buf.resize(buf.size() * 2);
    }
    const fs::path exe(buf);
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buf(size + 1, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) != 0) return {};
    const fs::path exe = fs::weakly_canonical(fs::u8path(buf.data()), ec);
    if (ec) return {};
#else
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    if (ec) return {};
#endif
    return u8str(exe.parent_path());
}

std::string assetDirectory(const std::string& exeDir, const std::string& sub, const std::string& fallback) {
    if (exeDir.empty()) return fallback;
    std::error_code ec;
    const fs::path p = fs::u8path(exeDir) / fs::u8path(sub);
    if (fs::is_directory(p, ec)) return u8str(p.lexically_normal());
    const fs::path bundled = fs::u8path(exeDir) / ".." / "Resources" / fs::u8path(sub);
    if (fs::u8path(exeDir).filename() == "MacOS" && fs::is_directory(bundled, ec)) return u8str(bundled.lexically_normal());
    return fallback;
}

}
