// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session.h"

#include <memory>

namespace construe::api {

std::unique_ptr<Session> createLocalSession(Callbacks callbacks = {});

inline constexpr int COMPUTE_THREADS_MAX = 4;
int defaultComputeThreads();
void setComputeThreads(int n);
int computeThreads();

}
