// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_drawing/drawings.h"
#include "api_drawing/drawing_types.h"
#include "app_drawing/app_drawing_export.h"
#include "base_json/json.h"

#include <optional>
#include <string>
#include <vector>

class QPainter;
class QPrinter;

namespace construe::api {
class Session;
}

namespace construe::app_drawing {

CONSTRUE_APP_DRAWING_API void paintSheet(QPainter& p, const drawing::SheetGraphics& g, double pxPerMm, double originX, double originY);
CONSTRUE_APP_DRAWING_API bool printSheets(QPrinter& printer, const std::vector<drawing::SheetGraphics>& sheets);
CONSTRUE_APP_DRAWING_API void applyCutLabelFormat(api::Session& s);
CONSTRUE_APP_DRAWING_API bool drawingPickChecked(bool cutPlan, bool active, bool forDxf);

CONSTRUE_APP_DRAWING_API std::string sheetNumberText(double v);

CONSTRUE_APP_DRAWING_API std::string specSectionLabel(const std::string& section);
CONSTRUE_APP_DRAWING_API bool specOverridable(const std::string& field);
CONSTRUE_APP_DRAWING_API std::vector<Json> specRowsWithOverride(const std::vector<Json>& rows, const std::string& key, const std::string& field,
                                                                const std::optional<Json>& value);
CONSTRUE_APP_DRAWING_API bool specRowOverridden(const std::vector<Json>& rows, const std::string& key);
CONSTRUE_APP_DRAWING_API std::vector<Json> specRowsWithout(const std::vector<Json>& rows, const std::string& key);

}
