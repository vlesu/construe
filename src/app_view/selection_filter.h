// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"
#include "app_view/view_types.h"
#include "app_widgets/pick_cycle.h"
#include "api/geometry_types.h"

#include <QString>

#include <vector>

namespace construe::app {

CONSTRUE_APP_VIEW_API const char* selectionFilterName(SelectionFilter f);
CONSTRUE_APP_VIEW_API const char* selectionFilterLabel(SelectionFilter f);
CONSTRUE_APP_VIEW_API QString selectionFilterIcon(SelectionFilter f);
CONSTRUE_APP_VIEW_API QString selectionFilterKeySetting(SelectionFilter f);
CONSTRUE_APP_VIEW_API bool selectionFilterConflict(SelectionFilter f, const std::vector<PickTarget::Kind>& fieldKinds);

}
