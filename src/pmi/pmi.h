// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "pmi/pmi_export.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::pmi {

using Json = construe::Json;

inline constexpr double FIT_NOMINAL_ROUND = 1e-6;
inline constexpr double FIT_MAX_NOMINAL = 3150;
inline constexpr double FIT_DELTA_MAX_NOMINAL = 500;
inline constexpr int GRADE_IT0 = 0;
inline constexpr int GRADE_IT01 = -1;
inline constexpr double FIT_SMALL_NOMINAL = 1;
inline constexpr int DEV_DECIMALS = 5;
inline constexpr int SIZE_DECIMALS = 3;
inline constexpr int ROUGHNESS_DECIMALS = 3;
inline constexpr int ANGLE_SECONDS_DECIMALS = 1;
inline constexpr double ANGLE_MAX_LENGTH = 2500;

struct Deviations {
    double upper = 0, lower = 0;
};

struct FieldParts {
    std::string letters;
    int grade = 0;
    bool hole = false;
};

CONSTRUE_PMI_API Result<FieldParts> parseField(const std::string& field);
CONSTRUE_PMI_API Result<double> standardTolerance(int grade, double nominal);
CONSTRUE_PMI_API Result<Deviations> fieldDeviations(const std::string& field, double nominal);
extern CONSTRUE_PMI_API const std::vector<std::string> STANDARD_HOLE_FIELDS;
extern CONSTRUE_PMI_API const std::vector<std::string> STANDARD_SHAFT_FIELDS;
CONSTRUE_PMI_API const Json& fitTables();

struct AngleTolerance {
    double micro = 0;
    double rounded = 0;
    double atH = 0;
};
CONSTRUE_PMI_API Result<AngleTolerance> angleTolerance(int degree, double length);
CONSTRUE_PMI_API Result<Deviations> angleClassDeviations(int degree, const std::string& layout, double length);
CONSTRUE_PMI_API bool angleClassFit(const Json& fit);
CONSTRUE_PMI_API Result<Deviations> featureAngleDeviations(const Json& tolerance, const std::optional<double>& sideLength);
CONSTRUE_PMI_API Result<double> generalLinearDeviation(const std::string& cls, double nominal, bool edge);
CONSTRUE_PMI_API Result<double> generalAngularDeviation(const std::string& cls, double shorterSide);
CONSTRUE_PMI_API Result<double> generalGeometricTolerance(const std::string& cls, const std::string& characteristic, double length,
                                         const std::string& linearCls = {});
CONSTRUE_PMI_API std::string generalToleranceNote(const std::string& linearCls, const std::string& geometricCls);

CONSTRUE_PMI_API bool characteristicKnown(const std::string& c);
CONSTRUE_PMI_API bool needsDatums(const std::string& c);
CONSTRUE_PMI_API bool allowsDatums(const std::string& c);
CONSTRUE_PMI_API bool allowsDiameter(const std::string& c);
CONSTRUE_PMI_API bool allowsMaterial(const std::string& c);
CONSTRUE_PMI_API const std::vector<std::string>& characteristics();
CONSTRUE_PMI_API std::string characteristicName(const std::string& c);
CONSTRUE_PMI_API bool allowsZone(const std::string& c, const std::string& zone);
CONSTRUE_PMI_API int characteristicCells(const std::string& c);
CONSTRUE_PMI_API bool toleranceDimension(const std::string& constraintType);
CONSTRUE_PMI_API bool sizeDimension(const std::string& constraintType);
CONSTRUE_PMI_API bool angularDimension(const std::string& constraintType);
CONSTRUE_PMI_API const std::vector<std::string>& designationLetters();
CONSTRUE_PMI_API const std::vector<std::string>& latinDesignationLetters();
CONSTRUE_PMI_API std::string nextDatumLetter(const std::vector<std::string>& used, const std::vector<std::string>& series = designationLetters());
CONSTRUE_PMI_API bool validDatumLetter(const std::string& s);
CONSTRUE_PMI_API std::string laySymbol(const std::string& lay);

CONSTRUE_PMI_API std::string formatNumber(double v, int decimals);
CONSTRUE_PMI_API std::string formatDeviation(double v);
CONSTRUE_PMI_API std::string deviationsText(const Deviations& d);
CONSTRUE_PMI_API bool axisTolerance(const Json& a);
CONSTRUE_PMI_API std::string alignDeviationDecimals(const std::string& upper, const std::string& lower);
CONSTRUE_PMI_API std::string angleText(double deg, bool deviation = false);
CONSTRUE_PMI_API std::string angleDeviationsText(const Deviations& d);
CONSTRUE_PMI_API std::string toleranceSuffix(const Json& fit, const std::optional<Deviations>& d, bool angular = false);
CONSTRUE_PMI_API std::string toleranceLabel(const Json& fit, const std::optional<Deviations>& d, bool angular = false);
CONSTRUE_PMI_API std::string roughnessText(const Json& a);
struct RoughnessRow {
    std::string lead, value;
};
CONSTRUE_PMI_API std::vector<RoughnessRow> roughnessRows(const Json& a);
CONSTRUE_PMI_API std::string roughnessFieldsViolation(const Json& a);
CONSTRUE_PMI_API std::string frameValueText(const Json& a);
CONSTRUE_PMI_API std::vector<std::string> frameValueRows(const Json& a);
struct DatumRef {
    std::string letter, material;
};
CONSTRUE_PMI_API std::vector<std::vector<DatumRef>> datumCells(const Json& a);
CONSTRUE_PMI_API std::string datumCellText(const std::vector<DatumRef>& cell);
CONSTRUE_PMI_API std::string datumFieldsViolation(const Json& a);
CONSTRUE_PMI_API Result<std::optional<Json>> parseToleranceText(const std::string& text, bool angular = false);

struct Glyph {
    struct Circle {
        Point2 center = Point2::Zero();
        double r = 0;
    };
    std::vector<std::vector<Point2>> polylines;
    std::vector<Circle> circles;
    std::vector<std::vector<Point2>> filled;
};
CONSTRUE_PMI_API Glyph characteristicGlyph(const std::string& c);
CONSTRUE_PMI_API Glyph roughnessGlyph(const std::string& sign, double textWidth, bool shelf, int rows = 1);
inline constexpr double ROUGHNESS_LEG_DEG = 60;
inline constexpr double ROUGHNESS_SHORT_H = 1, ROUGHNESS_LONG_H = 3;
inline constexpr double ROUGHNESS_SHORT_LEG_X = -0.577, ROUGHNESS_LONG_LEG_X = 1.732;
inline constexpr double ROUGHNESS_SHELF_PAD = 0.4;
inline constexpr double ROUGHNESS_LEADER_GAP = 0.5;
inline constexpr double ROUGHNESS_ROW_STEP = 1.5;
CONSTRUE_PMI_API double roughnessLongLeg(int rows);
extern CONSTRUE_PMI_API const Point2 ROUGHNESS_PARAMETER_AT, ROUGHNESS_METHOD_AT, ROUGHNESS_LAY_AT;

}
