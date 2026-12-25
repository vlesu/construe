// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/core.h"
#include "app_view/app_view_export.h"
#include "app_view/view_types.h"
#include "base_error/error.h"
#include "kernel/queries.h"

#include <optional>
#include <string>

namespace construe::app {

struct PlacePick {
    std::string ref;
    std::optional<kernel::SurfaceInfo::Kind> kind;
    double diameter = 0;
};

CONSTRUE_APP_VIEW_API Result<PlacePick> placeFaceOf(api::Session& s, PickTarget::Kind kind, const std::string& ref, const std::string& preferFace = {});

CONSTRUE_APP_VIEW_API std::vector<PickTarget::Kind> placePickKinds();

}
