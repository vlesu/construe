// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.
#pragma once

namespace construe::app {

struct BuildStamp {
    long long number = 0;
    const char* commit = "";
    const char* updateOs = "";
    const char* packageFormat = "";
};

const BuildStamp& buildStamp();

inline constexpr long long FIXED_BUILD_NUMBER = 202601010000LL;
inline constexpr const char* FIXED_COMMIT = "0000000";

}
