// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_local/api_local_export.h"

#include "api/core.h"
#include "api/session_types.h"

namespace construe::api_local {

CONSTRUE_API_LOCAL_API api::SessionPtr createSession(api::Callbacks callbacks = {});

inline constexpr int COMPUTE_THREADS_MAX = 4;
CONSTRUE_API_LOCAL_API int defaultComputeThreads();
CONSTRUE_API_LOCAL_API void setComputeThreads(int n);
CONSTRUE_API_LOCAL_API int computeThreads();

}
