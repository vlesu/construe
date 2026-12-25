// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "printprep/prepare.h"
#include "printprep/printprep_export.h"

#include "base_error/error.h"

#include <string>
#include <vector>

namespace construe::printprep {

inline constexpr double PRINT_MAX_CLEARANCE = 1.0;
inline constexpr double PRINT_AIR_MARGIN = 0.1;
inline constexpr double PRINT_MIN_CHANGE = 1e-6;
inline constexpr double PRINT_SAME_TOL = 1e-3;
inline constexpr int PRINT_THREAD_MAX_TURNS = 200;
inline constexpr double PRINT_THREAD_AIR_REL = 0.05;
inline constexpr double PRINT_HOLE_SAG = 0.1;
inline constexpr double PRINT_HOLE_HORIZONTAL = 0.5;
inline constexpr double PRINT_FLAT_CHORD = 1e-3;

struct ProfilePoint {
    double u = 0, rho = 0;
};

CONSTRUE_PRINTPREP_API double fitTargetDiameter(double nominal, double upper, double lower, bool hole,
                                                double clearance);
CONSTRUE_PRINTPREP_API Result<double> threadFieldDeviation(const std::string& field, double pitch, bool internal);
CONSTRUE_PRINTPREP_API Result<double> threadFieldShift(const std::string& field, double d, double pitch, bool internal);
CONSTRUE_PRINTPREP_API ThreadDiameters basicThreadDiameters(double d, double pitch);
CONSTRUE_PRINTPREP_API ThreadDiameters basicThreadDiameters(ThreadProfile profile, double d, double pitch);
CONSTRUE_PRINTPREP_API double threadHalfAngle(ThreadProfile profile);
CONSTRUE_PRINTPREP_API std::vector<ProfilePoint> grooveProfile(double pitch, double minor, double major,
                                                               bool internal);
CONSTRUE_PRINTPREP_API std::vector<ProfilePoint> grooveProfile(ThreadProfile profile, double pitch, double minor,
                                                               double pitchD, double major, bool internal);
CONSTRUE_PRINTPREP_API double gearTurn(double offset, double d, double alpha);

}
