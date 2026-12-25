// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/kernel_faults_api.h"

#include "kernel/kernel_faults.h"

namespace construe::api {

void setKernelFaultListener(std::function<void(const std::string& entry, const std::string& detail)> f) {
    kernel::setHardwareFaultListener(std::move(f));
}

unsigned kernelFaultCount() { return kernel::hardwareFaultCount(); }

}
