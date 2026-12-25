// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/doc_export.h"
#include "doc/types.h"

#include <cstddef>
#include <string>

namespace construe::sketch {
struct Constraint;
struct Entity;
struct Group;
struct SketchData;
}

namespace construe::doc {

struct ParseOptions {
    bool allowTestVersion0 = false;
};

CONSTRUE_DOC_API Document createNew(const std::string& lengthUnit = "mm", const std::string& angleUnit = "deg");
CONSTRUE_DOC_API Result<Document> parse(const std::string& text, const ParseOptions& options = {});
CONSTRUE_DOC_API Result<Document> readDocumentJson(Json j, const ParseOptions& options = {});
CONSTRUE_DOC_API std::string serialize(const Document& doc);
CONSTRUE_DOC_API std::string serializeFeature(const Feature& feature);
CONSTRUE_DOC_API Status validate(const Document& doc);

CONSTRUE_DOC_API Json documentToJsonValue(const Document& doc);
CONSTRUE_DOC_API Json elementToJsonValue(const Element& element);
CONSTRUE_DOC_API Status checkTolerances(const Json& tolerances, const std::string& base);
CONSTRUE_DOC_API Element elementFromJsonValue(const Json& j);
CONSTRUE_DOC_API Json featureToJsonValue(const Feature& feature);
CONSTRUE_DOC_API Json sectionToJsonValue(const Section& section);
CONSTRUE_DOC_API Json mateToJsonValue(const Mate& mate);
CONSTRUE_DOC_API Mate mateFromJsonValue(const Json& j);
CONSTRUE_DOC_API Json instancePatternToJsonValue(const InstancePattern& p);
CONSTRUE_DOC_API InstancePattern instancePatternFromJsonValue(const Json& j);
CONSTRUE_DOC_API Json motionStudyToJsonValue(const MotionStudy& s);
CONSTRUE_DOC_API MotionStudy motionStudyFromJsonValue(const Json& j);
CONSTRUE_DOC_API Section sectionFromJsonValue(const Json& j);
CONSTRUE_DOC_API Json sheetToJsonValue(const Sheet& sheet);
CONSTRUE_DOC_API Sheet sheetFromJsonValue(const Json& j);
CONSTRUE_DOC_API Json viewToJsonValue(const DrawingView& view);
CONSTRUE_DOC_API DrawingView viewFromJsonValue(const Json& j);
CONSTRUE_DOC_API Json dimensionToJsonValue(const SheetDimension& a);
CONSTRUE_DOC_API Json sheetTextToJsonValue(const SheetText& t);
CONSTRUE_DOC_API Json sheetTableToJsonValue(const SheetTable& t);
CONSTRUE_DOC_API Json sheetMarkToJsonValue(const SheetMark& m);
CONSTRUE_DOC_API Json sheetConstructionToJsonValue(const SheetConstruction& c);
CONSTRUE_DOC_API SheetDimension dimensionFromJsonValue(const Json& j);
CONSTRUE_DOC_API Result<Document> documentFromJson(const Json& j);
CONSTRUE_DOC_API Result<Document> replaceElementJson(const Document& base, size_t index, const Json& element, const std::string& collection = {},
                                    size_t record = 0);
CONSTRUE_DOC_API sketch::Entity entityFromJson(const Json& je);
CONSTRUE_DOC_API sketch::Constraint constraintFromJson(const Json& jc);
CONSTRUE_DOC_API Json entityToJsonValue(const sketch::Entity& e);
CONSTRUE_DOC_API Json constraintToJsonValue(const sketch::Constraint& c);
CONSTRUE_DOC_API SheetText sheetTextFromJsonValue(const Json& j);
CONSTRUE_DOC_API SheetMark sheetMarkFromJsonValue(const Json& j);
CONSTRUE_DOC_API SheetConstruction sheetConstructionFromJsonValue(const Json& j);

CONSTRUE_DOC_API Json canonicalMaterial(const Json& m);
CONSTRUE_DOC_API Json canonicalRestRoughness(const Json& r);
CONSTRUE_DOC_API std::string restRoughnessViolation(const Json& r);
CONSTRUE_DOC_API Json canonicalGeneralTolerances(const Json& g);
CONSTRUE_DOC_API std::string generalTolerancesViolation(const Json& g);

CONSTRUE_DOC_API Result<Document> readDocumentFile(const std::string& path);
CONSTRUE_DOC_API bool isCannotOpen(const Error& e);

}
