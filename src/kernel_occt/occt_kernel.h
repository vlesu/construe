// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_fwd.h"
#include "kernel_occt/kernel_occt.h"

#include <memory>
#include <string>

namespace construe::kernel {

std::unique_ptr<Kernel> createOcctKernel(const kernel_occt::StepExchange& exchange = {});

std::unique_ptr<Kernel> guardKernel(std::unique_ptr<Kernel> inner);

inline constexpr int KERNEL_THREADS_MAX = kernel_occt::THREADS_MAX;
void setOcctThreads(int n);
int occtThreads();
bool occtParallel();
int defaultOcctThreads();

[[noreturn]] void throwOcctFailure(const std::string& message);

}
