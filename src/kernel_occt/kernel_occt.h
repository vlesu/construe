// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel_occt/kernel_occt_export.h"

#include <memory>
#include <string>

namespace construe::kernel_occt {

inline constexpr int THREADS_MAX = 4;

CONSTRUE_KERNEL_OCCT_API std::unique_ptr<kernel::Kernel> createKernel();

struct StepExchange {
    Status (*writeStep)(const kernel::Kernel& k, const std::string& path, const kernel::StepModel& model,
                        const Cancel* cancel) = nullptr;
    Result<kernel::StepModel> (*readStep)(const kernel::Kernel& k, const std::string& path, const Cancel* cancel) = nullptr;
    Status (*writeIges)(const kernel::Kernel& k, const std::string& path, const kernel::StepModel& model,
                        const kernel::IgesWriteOptions& options) = nullptr;
    Result<kernel::StepModel> (*readIges)(const kernel::Kernel& k, const std::string& path) = nullptr;
};

CONSTRUE_KERNEL_OCCT_API std::unique_ptr<kernel::Kernel> createKernelWithExchange(const StepExchange& exchange);

CONSTRUE_KERNEL_OCCT_API void setThreads(int n);

CONSTRUE_KERNEL_OCCT_API int threads();

CONSTRUE_KERNEL_OCCT_API int defaultThreads();

}
