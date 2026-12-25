// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_export.h"

#include <functional>
#include <string>

namespace construe::kernel {

using HardwareFaultListener = std::function<void(const std::string& entry, const std::string& detail)>;

CONSTRUE_KERNEL_API void setHardwareFaultListener(HardwareFaultListener f);
CONSTRUE_KERNEL_API unsigned hardwareFaultCount();
CONSTRUE_KERNEL_API void injectHardwareFaultForTest(const std::string& entry);

CONSTRUE_KERNEL_API void noteHardwareFault(const char* entry, const std::string& detail);
CONSTRUE_KERNEL_API bool takeInjectedFault(const char* entry);

}
