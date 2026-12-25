// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.
#include "app/build_stamp.h"

#include "construe_build_info.h"

namespace construe::app {

const BuildStamp& buildStamp() {
    static const BuildStamp stamp{CONSTRUE_BUILD_NUMBER, CONSTRUE_COMMIT, CONSTRUE_UPDATE_OS, CONSTRUE_PACKAGE_FORMAT};
    return stamp;
}

}
