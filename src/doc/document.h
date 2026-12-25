// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <algorithm>
#include <iterator>

namespace construe::doc {

inline constexpr double DOC_FRAME_TOL = 1e-6;
inline constexpr double VIEW_AXIS_TOL = 1e-6;

void axisRefFeatureRefs(const Json& r, const std::string& path, std::vector<FeatureRefInDef>& out);

enum class ModelTextForm { None, Thread, Pattern, Chamfer };
ModelTextForm modelTextForm(const SheetDimension& a);
void migrateModelTexts(Json& j);
sketch::Group groupFromJson(const Json& jg);
Json groupToJsonValue(const sketch::Group& g);

std::string defaultFeatureBase(FeatureType t, const std::string& operation = {});
Json canonicalAppearance(const Json& a);
std::vector<std::string> referencedImages(const Document& d);
Json canonicalWeld(const Json& w);

}
