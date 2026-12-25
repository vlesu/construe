// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/base_error_export.h"

#include <atomic>
#include <chrono>
#include <optional>

namespace construe {

struct CONSTRUE_BASE_ERROR_API Cancel {
    std::atomic<bool> requested{false};
    mutable std::atomic<int> done{0}, total{0};
    const Cancel* parent = nullptr;
    std::optional<std::chrono::steady_clock::time_point> deadline;

    bool isRequested() const;
};

CONSTRUE_BASE_ERROR_API bool cancelled(const Cancel* c);

CONSTRUE_BASE_ERROR_API void reportProgress(const Cancel* c, int done, int total);

}
