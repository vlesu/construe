// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_export.h"

#include <stdexcept>
#include <string>

namespace construe::kernel {

struct KernelInfo {
    std::string name, version;
    int contract = 1;
};

inline constexpr int KERNEL_CONTRACT_VERSION = 29;

struct CONSTRUE_KERNEL_API KernelFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

}
