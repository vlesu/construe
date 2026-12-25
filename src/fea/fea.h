// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "fea/fea_export.h"
#include "femesh/femesh.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace construe::fea {

struct Material {
    double youngModulus = 0;
    double poisson = 0;
    double density = 0;
    double yieldStrength = 0;
};

struct Part {
    femesh::TetMesh mesh;
    Material material;
};

struct Where {
    int part = 0;
    std::vector<int> faces;
    std::vector<int> nodes;
};

enum class FixtureKind {
    Fixed,
    Slider,
    Pin,
    Directions
};

struct Fixture {
    FixtureKind kind = FixtureKind::Fixed;
    std::vector<Where> where;
    Vec3 normal = Vec3::Zero();
    Point3 axisPoint = Point3::Zero();
    Vec3 axisDir = Vec3::Zero();
    bool axial = false, rotation = false;
    std::vector<Vec3> dirs;
};

struct Prescribed {
    int part = 0, node = 0;
    Vec3 value = Vec3::Zero();
};

enum class LoadKind {
    Force,
    Pressure,
    Torque,
    Gravity,
    Remote
};

struct Load {
    LoadKind kind = LoadKind::Force;
    std::vector<Where> where;
    Vec3 force = Vec3::Zero();
    double pressure = 0;
    double torque = 0;
    Point3 axisPoint = Point3::Zero();
    Vec3 axisDir = Vec3::Zero();
    Vec3 acceleration = Vec3::Zero();
    Point3 point = Point3::Zero();
    Vec3 moment = Vec3::Zero();
};

struct Tie {
    std::vector<Where> a, b;
    double tolerance = 0.01;
};

struct Model {
    std::vector<Part> parts;
    std::vector<Fixture> fixtures;
    std::vector<Load> loads;
    std::vector<Tie> ties;
    std::vector<Prescribed> prescribed;
};

enum class Stage { Assembly, Solve, Results };

struct Options {
    int threads = 1;
    double requiredSafety = 1;
    int directMaxDof = -1;
    int maxIterations = -1;
    std::function<void(Stage, double)> progress;
};

enum class Quantity {
    Displacement, DisplacementX, DisplacementY, DisplacementZ,
    VonMises, Principal1, Principal2, Principal3,
    StressXX, StressYY, StressZZ, StressXY, StressYZ, StressZX,
    Safety
};

struct PartResult {
    std::vector<Vec3> displacement;
    std::vector<std::array<double, 6>> stress;
};

struct Reaction {
    Vec3 force = Vec3::Zero();
    Vec3 moment = Vec3::Zero();
    Point3 at = Point3::Zero();
};

struct Extreme {
    double value = 0;
    Point3 at = Point3::Zero();
    int part = -1;
};

struct Warning {
    std::string code;
    int part = -1;
    double value = 0;
};

struct Solution {
    std::vector<PartResult> parts;
    std::vector<Reaction> reactions;
    Vec3 loadSum = Vec3::Zero();
    Vec3 reactionSum = Vec3::Zero();
    Extreme maxVonMises, maxDisplacement, minSafety;
    double mass = 0;
    int nodes = 0, elements = 0, dof = 0;
    bool direct = true;
    int iterations = 0;
    std::vector<Warning> warnings;
};

CONSTRUE_FEA_API Result<Solution> solve(const Model& model, const Options& options = {}, const Cancel* cancel = nullptr);

CONSTRUE_FEA_API double nodeValue(const Model& model, const Solution& s, int part, int node, Quantity q);

struct Probe {
    double value = 0;
    int part = -1;
};
CONSTRUE_FEA_API Result<Probe> probe(const Model& model, const Solution& s, const Point3& p, Quantity q);

struct SectionTriangle {
    std::array<Point3, 3> p;
    std::array<double, 3> value;
    int part = -1;
};
CONSTRUE_FEA_API std::vector<SectionTriangle> section(const Model& model, const Solution& s, const Point3& point,
                                                      const Vec3& normal, Quantity q);

struct ConvergenceRow {
    double size = 0;
    int nodes = 0;
    double maxVonMises = 0, maxDisplacement = 0;
    std::vector<double> probes;
};
CONSTRUE_FEA_API bool converged(const std::vector<ConvergenceRow>& rows);

CONSTRUE_FEA_API int solverVersion();
CONSTRUE_FEA_API int convergenceSteps();
CONSTRUE_FEA_API double convergenceRatio();
CONSTRUE_FEA_API double convergenceTolerance();
CONSTRUE_FEA_API double contactTolerance();
CONSTRUE_FEA_API double standardGravity();
CONSTRUE_FEA_API double deformScale();

}
