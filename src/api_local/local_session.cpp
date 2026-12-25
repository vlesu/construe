// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_local/local_session.h"
#include "api/core.h"

#include "kernel_occt/kernel_occt.h"
#include "kernel_occt_exchange/kernel_occt_exchange.h"

#include <algorithm>
#include <utility>

namespace construe::api_local {

static_assert(COMPUTE_THREADS_MAX == kernel_occt::THREADS_MAX, "one limit of the compute threads");

api::SessionPtr createSession(api::Callbacks callbacks) {
    return api::createSession(
        kernel_occt::createKernelWithExchange({&kernel_occt_exchange::writeStep, &kernel_occt_exchange::readStep,
                                               &kernel_occt_exchange::writeIges, &kernel_occt_exchange::readIges}),
        std::move(callbacks));
}

int defaultComputeThreads() { return std::clamp(kernel_occt::defaultThreads(), 1, COMPUTE_THREADS_MAX); }

void setComputeThreads(int n) {
    const int t = n <= 0 ? defaultComputeThreads() : std::clamp(n, 1, COMPUTE_THREADS_MAX);
    kernel_occt::setThreads(t);
    api::setRegenThreads(t);
}

int computeThreads() { return kernel_occt::threads(); }

}
