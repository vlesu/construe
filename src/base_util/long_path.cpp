// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_util/long_path.h"

#include "base_util/files.h"

#include <atomic>
#include <filesystem>
#include <system_error>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace construe {

namespace {

constexpr std::size_t kShortPathLimit = 260;
std::atomic<int> longPathsOverride{-1};

bool systemLongPaths() {
#ifdef _WIN32
    static const bool enabled = [] {
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return false;
        using Fn = BOOLEAN(NTAPI*)();
        const auto fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlAreLongPathsEnabled")));
        return fn && fn() != 0;
    }();
    return enabled;
#else
    return true;
#endif
}

}

void detail::setLongPathsOverride(int value) { longPathsOverride.store(value); }

std::size_t shortPathLimit() { return kShortPathLimit; }

bool longPathsSupported() {
    const int forced = longPathsOverride.load();
    return forced >= 0 ? forced != 0 : systemLongPaths();
}

std::optional<Error> pathTooLong(const std::string& path, std::size_t extra) {
    if (longPathsSupported()) return std::nullopt;
    std::error_code ec;
    const std::filesystem::path full = std::filesystem::absolute(u8path(path), ec).lexically_normal();
    if (ec || full.native().size() + extra + 1 <= kShortPathLimit) return std::nullopt;
    const auto u8 = full.u8string();
    return Error("IO_PATH_TOO_LONG")
        .with("file", path)
        .with("fullPath", std::string(u8.begin(), u8.end()))
        .with("limit", static_cast<double>(kShortPathLimit));
}

}
