// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "version/version.h"

namespace construe::version {

const char* number() { return CONSTRUE_VERSION; }
const char* prerelease() { return CONSTRUE_VERSION_PRERELEASE; }
std::string full() {
    const std::string label = prerelease();
    return label.empty() ? std::string(number()) : std::string(number()) + "-" + label;
}

}
