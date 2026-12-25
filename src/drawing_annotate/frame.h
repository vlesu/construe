// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "doc/types.h"
#include "drawing_annotate/drawing_annotate_export.h"
#include "drawing_views/build.h"
#include "drawing_views/standards.h"
#include <map>
#include <string>
#include <vector>

namespace construe::drawing {
namespace contract {

CONSTRUE_DRAWING_ANNOTATE_API std::map<std::string, std::string> titleBlockDefaults(const doc::Document& d, const doc::Element& drawing,
                                                                           const doc::Sheet& sheet, const ModelProvider& models);
CONSTRUE_DRAWING_ANNOTATE_API const std::vector<std::string>& titleBlockShownKeys(DrawingKind kind);

}
using namespace contract;
}
