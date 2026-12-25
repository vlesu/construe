// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "drive/curve.h"
#include "drive/drive_export.h"

#include "base_error/error.h"

#include <string>
#include <vector>

namespace construe::drive {

struct VBeltSection {
    std::string name;
    double Wp = 0, W = 0, T = 0, area = 0, mass = 0;
    double Lmin = 0, Lmax = 0, dL = 0, dmin = 0;
};
CONSTRUE_DRIVE_API const std::vector<VBeltSection>& vBeltSections();
CONSTRUE_DRIVE_API const VBeltSection* vBeltSection(const std::string& name);
CONSTRUE_DRIVE_API std::vector<double> vBeltLengths(const std::string& section);
CONSTRUE_DRIVE_API Result<double> nearestBeltLength(const std::string& section, double length);

struct Groove {
    std::string section;
    double Wp = 0, b = 0, h = 0, e = 0, f = 0, r = 0, angle = 0, dp = 0;
};
CONSTRUE_DRIVE_API Result<Groove> vGroove(const std::string& section, double dp);
inline constexpr double DRIVE_VARIATOR_GAP = 4;
struct VariatorDiameters {
    double wide = 0, medium = 0, high = 0;
};
CONSTRUE_DRIVE_API Result<VariatorDiameters> variatorDiameters(const std::string& section);
CONSTRUE_DRIVE_API double pulleyOuterDiameter(const Groove& g);
CONSTRUE_DRIVE_API double pulleyWidth(const Groove& g, int grooves);

CONSTRUE_DRIVE_API std::vector<Loop> grooveCutProfiles(const Groove& g, int grooves, double margin);
CONSTRUE_DRIVE_API std::vector<Loop> variatorCutProfiles(const Groove& g, int grooves, double margin, double shift);
CONSTRUE_DRIVE_API double variatorDiameter(const Groove& g, double shift);
CONSTRUE_DRIVE_API double variatorShift(const Groove& g, double dp);

struct FlatRim {
    double width = 0, crown = 0;
};
CONSTRUE_DRIVE_API FlatRim flatRim(double beltWidth, double d);

}
