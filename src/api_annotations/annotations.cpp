// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_annotations/annotations.h"

#include "drawing_annotate/dimensioning.h"
#include "sketch/data.h"

namespace construe::api_annotations {

Annotations::Annotations(Session& s) : s_(&s) {}

Annotations of(Session& s) {
    return Annotations(s);
}

const Annotations of(const Session& s) {
    return Annotations(const_cast<Session&>(s));
}

Result<pmi::Deviations> Annotations::fitDeviations(const std::string& field, double nominal) {
    return pmi::fieldDeviations(field, nominal);
}

Result<std::optional<Json>> Annotations::parseTolerance(const std::string& text, bool angular) {
    return pmi::parseToleranceText(text, angular);
}

std::string Annotations::toleranceLabel(const Json& fit, const std::optional<pmi::Deviations>& d, bool angular) {
    return pmi::toleranceLabel(fit, d, angular);
}

bool Annotations::angularDimension(const std::string& constraintType) {
    return pmi::angularDimension(constraintType);
}

std::optional<double> Annotations::angleSideLength(const sketch::SketchData& sd, const std::string& constraint) {
    return drawing::angleSideLength(sd, constraint);
}

Result<pmi::Deviations> Annotations::angleClassDeviations(int degree, const std::string& layout, double length) {
    return pmi::angleClassDeviations(degree, layout, length);
}

Result<pmi::Deviations> Annotations::sketchAngleDeviations(const Json& fit, const sketch::SketchData& sd, const std::string& constraint) {
    return drawing::sketchAngleDeviations(fit, sd, constraint);
}

std::string Annotations::angleText(double deg, bool deviation) {
    return pmi::angleText(deg, deviation);
}

std::string Annotations::generalToleranceNote(const std::string& linearCls, const std::string& geometricCls) {
    return pmi::generalToleranceNote(linearCls, geometricCls);
}

const std::vector<std::string>& Annotations::standardFields(bool hole) {
    return hole ? pmi::STANDARD_HOLE_FIELDS : pmi::STANDARD_SHAFT_FIELDS;
}

bool Annotations::annotationInTree(const Json& a) {
    return !(a.value("type", std::string()) == "fit" && a.contains("dimension"));
}

}
