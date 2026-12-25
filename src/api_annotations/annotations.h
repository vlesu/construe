// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_annotations/api_annotations_export.h"

#include "api/session_types.h"
#include "api_annotations/annotations_types.h"
#include "base_error/error.h"
#include "base_json/json.h"
#include "pmi/pmi.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::sketch {
struct SketchData;
}

namespace construe::api {
class Session;
}

namespace construe::api_annotations {

using api::Session;
using api::StateRef;

class CONSTRUE_API_ANNOTATIONS_API Annotations {
public:
    explicit Annotations(Session& s);

    Result<std::string> addAnnotation(const Json& def);
    Status updateAnnotation(const std::string& id, const Json& def);
    Status deleteAnnotation(const std::string& id);
    Result<std::vector<AnnotationInfo>> annotations(const StateRef& ref) const;
    Result<std::vector<NestedAnnotation>> nestedAnnotations() const;

    static Result<pmi::Deviations> fitDeviations(const std::string& field, double nominal);
    static Result<std::optional<Json>> parseTolerance(const std::string& text, bool angular = false);
    static std::string toleranceLabel(const Json& fit, const std::optional<pmi::Deviations>& d, bool angular = false);
    static bool angularDimension(const std::string& constraintType);
    static std::optional<double> angleSideLength(const sketch::SketchData& sd, const std::string& constraint);
    static Result<pmi::Deviations> angleClassDeviations(int degree, const std::string& layout, double length);
    static Result<pmi::Deviations> sketchAngleDeviations(const Json& fit, const sketch::SketchData& sd, const std::string& constraint);
    static std::string angleText(double deg, bool deviation = false);
    static std::string generalToleranceNote(const std::string& linearCls, const std::string& geometricCls);
    static const std::vector<std::string>& standardFields(bool hole);
    static bool annotationInTree(const Json& a);

private:
    Session* s_;
};

CONSTRUE_API_ANNOTATIONS_API Annotations of(Session& s);
CONSTRUE_API_ANNOTATIONS_API const Annotations of(const Session& s);

}
