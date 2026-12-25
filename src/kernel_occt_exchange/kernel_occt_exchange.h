// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel_occt_exchange/kernel_occt_exchange_export.h"

#include <string>

namespace construe::kernel_occt_exchange {

CONSTRUE_KERNEL_OCCT_EXCHANGE_API Status writeStep(const kernel::Kernel& k, const std::string& path,
                                                   const kernel::StepModel& model, const Cancel* cancel = nullptr);
CONSTRUE_KERNEL_OCCT_EXCHANGE_API Result<kernel::StepModel> readStep(const kernel::Kernel& k, const std::string& path,
                                                                     const Cancel* cancel = nullptr);
CONSTRUE_KERNEL_OCCT_EXCHANGE_API Status writeIges(const kernel::Kernel& k, const std::string& path,
                                                   const kernel::StepModel& model,
                                                   const kernel::IgesWriteOptions& options);
CONSTRUE_KERNEL_OCCT_EXCHANGE_API Result<kernel::StepModel> readIges(const kernel::Kernel& k, const std::string& path);

}
