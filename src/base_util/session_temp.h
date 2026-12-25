// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_util/base_util_export.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace construe {

class CONSTRUE_BASE_UTIL_API SessionTempDir {
public:
    static std::optional<SessionTempDir> create(const std::filesystem::path& parent, const std::string& prefix);
    SessionTempDir(SessionTempDir&& other) noexcept;
    SessionTempDir& operator=(SessionTempDir&& other) noexcept;
    SessionTempDir(const SessionTempDir&) = delete;
    SessionTempDir& operator=(const SessionTempDir&) = delete;
    ~SessionTempDir();

    std::filesystem::path path() const;
    void keep();

private:
    struct State;
    explicit SessionTempDir(std::unique_ptr<State> s) noexcept;
    void release();
    std::unique_ptr<State> s_;
};

CONSTRUE_BASE_UTIL_API const char* sessionTempLockName();

namespace detail {
using SessionTempHook = void (*)(const std::filesystem::path&);
CONSTRUE_BASE_UTIL_API void setSessionTempLockOpenedHook(SessionTempHook hook);
CONSTRUE_BASE_UTIL_API void setSessionTempRemovingHook(SessionTempHook hook);
}

CONSTRUE_BASE_UTIL_API int removeStaleSessionTempDirs(const std::filesystem::path& parent, const std::string& prefix,
                               const std::atomic<bool>* cancel = nullptr);

CONSTRUE_BASE_UTIL_API bool beginProcessTemp(const std::string& prefix, const std::string& sweepPrefix, bool sweepInBackground);
CONSTRUE_BASE_UTIL_API void endProcessTemp();
CONSTRUE_BASE_UTIL_API std::filesystem::path processTempDir();
CONSTRUE_BASE_UTIL_API std::filesystem::path systemTempDir();
CONSTRUE_BASE_UTIL_API void keepProcessTemp();

class CONSTRUE_BASE_UTIL_API SystemTempScope {
public:
    SystemTempScope();
    ~SystemTempScope();
    SystemTempScope(const SystemTempScope&) = delete;
    SystemTempScope& operator=(const SystemTempScope&) = delete;
};

}
