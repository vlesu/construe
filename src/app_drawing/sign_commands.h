// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_drawing/app_drawing_export.h"
#include "base_json/json.h"
#include "doc/types.h"

#include <optional>
#include <string>

namespace construe::app {

enum class SignPick { None, Face, View };
CONSTRUE_APP_DRAWING_API SignPick signPick(const std::string& kind);

CONSTRUE_APP_DRAWING_API std::optional<Json> signMarkDef(const std::string& kind, const std::string& view, const std::string& face = {});

CONSTRUE_APP_DRAWING_API Json signTextPatch(const std::string& text);

CONSTRUE_APP_DRAWING_API Json signForbiddenPatch(bool on);

CONSTRUE_APP_DRAWING_API bool signHasText(const std::string& kind);
CONSTRUE_APP_DRAWING_API bool signHasForbidden(const std::string& kind);

CONSTRUE_APP_DRAWING_API bool posLabelOffered(const doc::Document& d, const doc::DrawingView& v);
CONSTRUE_APP_DRAWING_API Json posLabelPatch(bool on);

}
