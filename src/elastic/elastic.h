// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "elastic/elastic_export.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::elastic {

inline constexpr double ELASTIC_G_SPRING_STEEL = 7.85e4;
inline constexpr double ELASTIC_RHO_STEEL = 7.85e-6;
inline constexpr double ELASTIC_TAU_TOL = 0.10;
inline constexpr double ELASTIC_STATE_TOL = 1e-9;
inline constexpr int ELASTIC_TABLE_MIN_POINTS = 2;
inline constexpr double ELASTIC_COIL_STEP = 0.5;

enum class Kind {
    Compression,
    Extension,
    Torsion,
    Disc,
    Cantilever,
    TwoSupport,
    Spiral,
    Table,
    Fea
};
CONSTRUE_ELASTIC_API const char* kindName(Kind k);
CONSTRUE_ELASTIC_API std::optional<Kind> kindOf(const std::string& name);
CONSTRUE_ELASTIC_API bool angular(Kind k);

enum class Ends { Fixed, OneFixed, Pivoted, Guided };

enum class Wire {
    Gost9389Class1,
    Gost9389Class2,
    Gost1071,
    Gost14963
};

struct Material {
    std::string name;
    double E = 0;
    double nu = 0.3;
    double G = 0;
    double Rm = 0;
    double density = ELASTIC_RHO_STEEL;
};
CONSTRUE_ELASTIC_API double shearModulus(const Material& m);

struct TablePoint {
    double deformation = 0;
    double force = 0;
};

struct Params {
    Kind kind = Kind::Compression;
    double d = 0;
    double D = 0;
    double n = 0;
    double n1 = 0;
    double n3 = 1.5;
    double c1 = 0;
    double d1 = 0;
    double L0 = 0;
    double F0 = 0;
    double hook = 0;
    int springClass = 1;
    int grade = 1;
    Wire wire = Wire::Gost9389Class1;
    Ends ends = Ends::Fixed;
    double vmax = 0;
    bool leftHand = false;
    double leg1 = 0, leg2 = 0;
    double gap = 0;
    double De = 0, Di = 0, t = 0, h0 = 0;
    int series = 1, parallel = 1;
    double flat = 0, edgeRadius = 0;
    double width = 0, thickness = 0, length = 0, efficiency = 1;
    double allowStress = 0;
    std::vector<TablePoint> table;
    double stiffness = 0, stressPerForce = 0;
    bool stretch = false;
    double limit = 0;
};

struct Check {
    std::string code;
    bool ok = true;
    double value = 0, limit = 0;
};

struct State {
    double deformation = 0;
    double value = 0;
    double force = 0;
    double stiffness = 0;
    double stress = 0;
    bool free = false;
    bool beyond = false;
};

struct Spring {
    Kind kind = Kind::Compression;
    double c = 0;
    double c1 = 0;
    double G = 0;
    double index = 0;
    double k = 0;
    double free = 0;
    double limitDeformation = 0;
    double limitValue = 0;
    double F3 = 0;
    double tau3 = 0;
    double allowed = 0;
    double pitch = 0;
    double developed = 0;
    double mass = 0;
    std::vector<Check> checks;
};

CONSTRUE_ELASTIC_API Result<Spring> calculate(const Params& p, const Material& m);
CONSTRUE_ELASTIC_API Result<State> stateAt(const Params& p, const Material& m, double deformation);
CONSTRUE_ELASTIC_API double deformationOf(const Params& p, const Spring& s, double value);
CONSTRUE_ELASTIC_API double valueOf(const Params& p, const Spring& s, double deformation);
struct Working {
    State p1, p2, p3;
};
CONSTRUE_ELASTIC_API Result<Working> working(const Params& p, const Material& m, Spring& spring, double value1, double value2);

CONSTRUE_ELASTIC_API double pitchAt(const Params& p, double length);
CONSTRUE_ELASTIC_API double freeLength(const Params& p, const Material& m);

CONSTRUE_ELASTIC_API std::optional<double> wireRm(Wire w, double d);
CONSTRUE_ELASTIC_API std::optional<double> allowedTau(int springClass, int grade, Wire w, double Rm);
CONSTRUE_ELASTIC_API int classOfCycles(double cycles);
CONSTRUE_ELASTIC_API const std::vector<double>& wireDiameters();
CONSTRUE_ELASTIC_API const std::vector<double>& stripThicknesses();
CONSTRUE_ELASTIC_API const std::vector<double>& stripWidths();
CONSTRUE_ELASTIC_API std::pair<double, double> stripWidthRange(double thickness);
CONSTRUE_ELASTIC_API double ropeFlattening(double index);
struct DiscCoefficients {
    double Y = 0, C1 = 0, C2 = 0;
};
CONSTRUE_ELASTIC_API DiscCoefficients discCoefficients(double A);
CONSTRUE_ELASTIC_API double slendernessLimit(Ends e);

struct Row {
    std::string package, row;
    int springClass = 1, grade = 1;
    Wire wire = Wire::Gost9389Class1;
    double d = 0, D1 = 0, F3 = 0, c1 = 0, s3 = 0;
    double D2 = 0, t = 0, H0 = 0;
};
struct Requirement {
    Kind kind = Kind::Compression;
    double F1 = 0, F2 = 0;
    double stroke = 0;
    double L1 = 0, L2 = 0;
    double maxOuter = 0;
    double minInner = 0;
    double maxFree = 0;
    double cycles = 1e5;
    double vmax = 0;
    Ends ends = Ends::Fixed;
    double length = 0;
    Material material;
};
struct Variant {
    std::string package, row;
    Params params;
    Spring spring;
    Working points;
    bool ok = true;
};
struct Selection {
    std::vector<Variant> variants;
    std::string reason;
};
CONSTRUE_ELASTIC_API Selection select(const Requirement& r, const std::vector<Row>& rows);

}
