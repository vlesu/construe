// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_geom/spline.h"
#include "gear/gear_export.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::gear {

inline constexpr int GEAR_MIN_TEETH = 5;
inline constexpr int GEAR_MIN_TEETH_INTERNAL = 20;
inline constexpr int GEAR_MAX_TEETH = 1000;
inline constexpr int GEAR_MIN_TEETH_SPLINE = 6;
inline constexpr double GEAR_ANGLE_TOL = 1e-9;
inline constexpr int GEAR_TIP_SHIFT_HALVINGS = 6;
inline constexpr double GEAR_SHAPER_HA = 1.25;
inline constexpr double GEAR_MAX_HELIX = 0.78539816339744830962;

struct BasicRack {
    double alpha;
    double ha;
    double c;
    double rho;
    double hFf;
    const char* designation;
    bool spline = false;
    double alphaN = 0;
    double rhoK = 0;
    double undercut = 0;
    double g = 0;
};
enum class RackType { A, B, C, D, T1, T2, T3, T4 };
CONSTRUE_GEAR_API const BasicRack& basicRack(RackType t = RackType::A);
struct Spline {
    bool diameterCentring = false;
    bool roundRoot = false;
    bool innerCentring = false;
};
CONSTRUE_GEAR_API BasicRack splineRack(bool internal, const Spline& s);
CONSTRUE_GEAR_API double splineShift(double D, double m, int z);

struct Mate {
    int z = 0;
    double x = 0;
    bool internal = false;
};
struct Relief {
    double depth = 0;
    double height = 0;
    bool parabolic = false;
};

struct Shaper {
    double nominal = 0;
    int type = 0;
    double m = 0;
    int z0 = 0;
    double x0 = 0;
    double nuQ = -1;
    double nuL = 0;
};
struct ShaperMesh {
    Shaper tool;
    double d0 = 0, da0 = 0;
    double alphaTw02 = 0;
    double aw02 = 0;
    double dy02 = 0;
};
CONSTRUE_GEAR_API const std::vector<Shaper>& shaperCatalogue();

CONSTRUE_GEAR_API double involute(double a);
CONSTRUE_GEAR_API double arcInvolute(double v);

struct Params {
    Params() = default;
    Params(double m_, int z_, double x_ = 0, bool internal_ = false) : m(m_), z(z_), x(x_), internal(internal_) {}
    double m = 1;
    int z = 20;
    double x = 0;
    bool internal = false;
    BasicRack rack = basicRack();
    std::optional<Mate> mate;
    Relief relief;
    bool mainLeft = false;
    Relief rootRelief;
    double beta = 0;
    bool left = false;
    double width = 0;
};

struct Geometry {
    double d = 0;
    double db = 0;
    double da = 0;
    double df = 0;
    double p = 0;
    double s = 0;
    double e = 0;
    double sa = 0;
    double rForm = 0;
    double zMin = 0;
    bool undercut = false;
    double dy = 0, alphaW = 0, aw = 0, epsilon = 0;
    std::optional<ShaperMesh> shaper;
    double mt = 0, alphaT = 0, epsilonBeta = 0;
    std::vector<Error> warnings;
};
CONSTRUE_GEAR_API Result<Geometry> geometry(const Params& p);

CONSTRUE_GEAR_API Params transverse(const Params& p);

CONSTRUE_GEAR_API double flankAngle(const Params& p, double R, bool minus = false);
CONSTRUE_GEAR_API double sideAlpha(const Params& p, bool minus);
CONSTRUE_GEAR_API double reliefAngle(const Params& p, const Geometry& g, double R, bool minus = false);

struct Seg {
    enum class Kind { Line, Arc, Circle, Spline };
    Kind kind = Kind::Line;
    std::string id;
    Point2 a = Point2::Zero(), b = Point2::Zero();
    Point2 center = Point2::Zero();
    double radius = 0;
    bool ccw = true;
    spline::Curve curve;
};
using Loop = std::vector<Seg>;

struct Layout {
    double phase = 0;
    bool sector = false;
    double start = 0, angle = 0;
};

struct Section {
    Loop outer;
    std::vector<Loop> holes;
    int teeth = 0;
};
CONSTRUE_GEAR_API Result<Section> toolSection(const Params& p, const Layout& layout, double aux, double tipShift = 0);

CONSTRUE_GEAR_API Result<Section> rackSection(const Params& p, int n);

CONSTRUE_GEAR_API Result<Loop> outline(const Params& p, double phase = 0, double tipShift = 0);

CONSTRUE_GEAR_API double loopArea(const Loop& loop);
CONSTRUE_GEAR_API Point2 segPoint(const Seg& s, double u);
CONSTRUE_GEAR_API int sectorTeeth(int z, double angle);

CONSTRUE_GEAR_API std::optional<double> moduleFromDiametralPitch(double P);
CONSTRUE_GEAR_API std::optional<double> diametralPitchFromModule(double m);
CONSTRUE_GEAR_API std::string diametralPitchModuleExpr(const std::string& P);
CONSTRUE_GEAR_API std::optional<std::string> diametralPitchOf(const std::string& moduleExpr);

struct BevelParams {
    double me = 0;
    int z1 = 0, z2 = 0;
    double sigma = 1.5707963267948966;
    double xe = 0;
    double b = 0;
};
struct BevelGeometry {
    double delta = 0, deltaMate = 0, Re = 0;
    double de = 0, dae = 0, dfe = 0;
    double hae = 0, hfe = 0;
    double b = 0, u = 0;
};
CONSTRUE_GEAR_API Result<BevelGeometry> bevelGeometry(const BevelParams& p);

struct WormParams {
    double m = 0, q = 0;
    int z1 = 1, z2 = 0;
    double x = 0;
};
struct WormGeometry {
    double d1 = 0, da1 = 0, df1 = 0, gamma = 0, px = 0, pz = 0;
    double d2 = 0, da2 = 0, df2 = 0, aw = 0, dw1 = 0, u = 0;
};
CONSTRUE_GEAR_API Result<WormGeometry> wormGeometry(const WormParams& p);
CONSTRUE_GEAR_API bool standardDiameterFactor(double q);

}
