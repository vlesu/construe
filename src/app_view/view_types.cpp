// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/view_types.h"

namespace construe::app {

const char* analysisName(ViewAnalysis a) {
    switch (a) {
    case ViewAnalysis::Draft: return "draft";
    case ViewAnalysis::Curvature: return "curvature";
    case ViewAnalysis::Zebra: return "zebra";
    case ViewAnalysis::None: break;
    }
    return "none";
}

}
