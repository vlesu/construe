// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/document.h"

#include <string>
#include <vector>

namespace construe::doc::json_io {

std::vector<DocumentChange> changesFromJson(const Json& je);
Json constraintToJson(const sketch::Constraint& c);
Json constructionToJson(const SheetConstruction& c);
SheetDimension dimensionFromJson(const Json& j);
Json dimensionToJson(const SheetDimension& a);
Json documentToJson(const Document& d);
Json elementToJson(const Element& e);
Json entityToJson(const sketch::Entity& e);
Json featureToJson(const Feature& f);
Json groupToJson(const sketch::Group& g);
InstancePattern instancePatternFromJson(const Json& j);
MotionStudy motionStudyFromJson(const Json& j);
Json motionStudyToJson(const MotionStudy& s);
Json instancePatternToJson(const InstancePattern& p);
Mate mateFromJson(const Json& j);
Json mateToJson(const Mate& m);
ModelTextForm modelTextFormOf(const SheetDimension& a);
Section sectionFromJson(const Json& j);
Json sectionToJson(const Section& s);
Sheet sheetFromJson(const Json& j);
Json sheetMarkToJson(const SheetMark& m);
Json sheetTableToJson(const SheetTable& t);
Json sheetTextToJson(const SheetText& t);
Json sheetToJson(const Sheet& s);
DrawingView viewFromJson(const Json& j);
Json viewToJson(const DrawingView& v);

Status checkElementInstanceRefs(const Json& je, size_t ei);
Status checkInstanceRefs(const Json& j);
Document documentFrom(const Json& j);
Element elementFrom(const Json& je);

Error docError(const char* code, const std::string& path);
Status semanticValidate(const Document& d);
Status semanticValidateElement(const Document& d, size_t changed);
Status tolerancesValid(const Json& tols, const std::string& base, bool angleClass);

bool kindMatches(FeatureType t, const std::string& expected, bool surfaceAllowed);
void targetRefFeatureRefs(const Json& r, const std::string& path, std::vector<FeatureRefInDef>& out);

}
