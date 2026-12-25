// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel_occt/kernel_occt.h"

#include "kernel_occt/occt_kernel.h"

namespace construe::kernel_occt {

std::unique_ptr<kernel::Kernel> createKernel() { return kernel::createOcctKernel(); }

std::unique_ptr<kernel::Kernel> createKernelWithExchange(const StepExchange& exchange) {
    return kernel::createOcctKernel(exchange);
}

void setThreads(int n) { kernel::setOcctThreads(n); }

int threads() { return kernel::occtThreads(); }

int defaultThreads() { return kernel::defaultOcctThreads(); }

}
