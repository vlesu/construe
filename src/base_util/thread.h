// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_util/base_util_export.h"

#include <cstddef>
#include <functional>
#include <memory>

namespace construe {

class CONSTRUE_BASE_UTIL_API WorkerThread {
public:
    static std::size_t defaultStackBytes();

    WorkerThread() noexcept;
    explicit WorkerThread(std::function<void()> fn);
    WorkerThread(std::function<void()> fn, std::size_t stackBytes);
    WorkerThread(WorkerThread&&) noexcept;
    WorkerThread& operator=(WorkerThread&&) noexcept;
    WorkerThread(const WorkerThread&) = delete;
    WorkerThread& operator=(const WorkerThread&) = delete;
    ~WorkerThread();

    bool joinable() const noexcept;
    void join();

private:
    struct State;
    std::unique_ptr<State> s_;
};

CONSTRUE_BASE_UTIL_API std::size_t currentThreadStackBytes();

}
