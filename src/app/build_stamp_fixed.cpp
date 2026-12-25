// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.
#include "app/build_stamp.h"

namespace construe::app {

const BuildStamp& buildStamp() {
    static const BuildStamp stamp{FIXED_BUILD_NUMBER, FIXED_COMMIT, CONSTRUE_STAMP_UPDATE_OS, CONSTRUE_STAMP_PACKAGE_FORMAT};
    return stamp;
}

}
