// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "drive/drive_export.h"
#include "drive/sprocket.h"

#include "base_error/error.h"

#include <string>
#include <vector>

namespace construe::drive {

struct ChainCandidate {
    std::string name;
    Chain chain;
    double d2 = 0, Q = 0, q = 0;
};

struct ChainDesignInput {
    double P = 0, n1 = 0, i = 0;
    int z1 = 0, z2 = 0;
    double k1 = 1, k2 = 1, k3 = 1;
    double a = 0;
    bool even = true;
};

struct ChainDesign {
    int candidate = -1, z1 = 0, z2 = 0, links = 0;
    double t = 0, k4 = 1, ke = 1, v = 0, Ft = 0, pAllowed = 0, p = 0, N = 0, safety = 0, hits = 0, hitsAllowed = 0;
    double nMax = 0, shaftLoad = 0, a = 0;
    std::vector<Error> warnings;
};
CONSTRUE_DRIVE_API Result<ChainDesign> chainDesign(const ChainDesignInput& in, const std::vector<ChainCandidate>& candidates);
CONSTRUE_DRIVE_API double chainPressure(double t, double n1);
CONSTRUE_DRIVE_API double chainMaxSpeed(double t, int z);
CONSTRUE_DRIVE_API double chainAllowedHits(double t);

struct VBeltDesignInput {
    double P = 0, n1 = 0, i = 1;
    std::string section;
    double d1 = 0, a = 0;
    int regime = 0, shifts = 1, motor = 0;
    double slip = 0.01;
};
struct VBeltDesign {
    std::string section;
    double d1 = 0, d2 = 0, v = 0, Lp = 0, a = 0, wrap = 0, Cp = 1, Ca = 1, CL = 1, CK = 1, P0 = 0;
    int belts = 0;
    double F0 = 0, shaftLoad = 0, controlForce = 0, deflection = 0;
    std::vector<Error> warnings;
};
CONSTRUE_DRIVE_API Result<VBeltDesign> vBeltDesign(const VBeltDesignInput& in);
CONSTRUE_DRIVE_API double vBeltPower(const std::string& section, double d1, double i, double n1);
CONSTRUE_DRIVE_API double vBeltLengthFactor(const std::string& section, double Lp);
CONSTRUE_DRIVE_API double vBeltWrapFactor(double wrapDeg);
CONSTRUE_DRIVE_API double vBeltCountFactor(int belts);
CONSTRUE_DRIVE_API double vBeltRegimeFactor(int regime, int shifts, int motor);
inline constexpr int DRIVE_VBELT_MAX_BELTS = 8;

struct FlatDesignInput {
    double P = 0, n1 = 0, i = 1, D1 = 0, a = 0;
    int plies = 4;
    double thickness = 4.0;
    int kind = 1;
    double gamma = 0;
    bool synthetic = false;
    int start = 0, shifts = 1;
};
struct FlatDesign {
    double D2 = 0, v = 0, wrap = 0, Ft = 0, p = 0, c0 = 1, c1 = 1, c2 = 1, c3 = 1, width = 0, rim = 0, F0 = 0, shaftLoad = 0;
    std::vector<Error> warnings;
};
CONSTRUE_DRIVE_API Result<FlatDesign> flatDesign(const FlatDesignInput& in);
CONSTRUE_DRIVE_API double flatSpecificForce(int plies, double thickness, double D);

struct RopeCandidate {
    std::string name;
    double d = 0, F = 0;
};
struct RopeHoistInput {
    double Q = 0, eta = 0, safety = 0, e = 0;
    int k = 1, guides = 0;
};
struct RopeHoist {
    double blockEfficiency = 1, branchForce = 0, requiredForce = 0, blockDiameter = 0;
    int chosen = -1;
};
CONSTRUE_DRIVE_API Result<RopeHoist> ropeHoist(const RopeHoistInput& in, const std::vector<RopeCandidate>& candidates);

struct CraneRatios {
    double h1 = 0, h2 = 0, h3 = 0, h3Preferred = 0;
};
CONSTRUE_DRIVE_API Result<CraneRatios> craneRatios(int group);
CONSTRUE_DRIVE_API Result<double> ropeTypeFactor(int strands, bool coated = false);
struct RopeGroove {
    double rMin = 0, rMax = 0, depthMin = 0, angleMin = 0, angleMax = 0;
};
CONSTRUE_DRIVE_API RopeGroove ropeGroove(double d);

struct TractionInput {
    double F = 0, safety = 0;
};
struct TractionDesign {
    double requiredLoad = 0;
    int chosen = -1;
};
CONSTRUE_DRIVE_API Result<TractionDesign> tractionChain(const TractionInput& in, const std::vector<ChainCandidate>& candidates);

}
