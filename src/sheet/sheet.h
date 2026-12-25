// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_geom/spline.h"
#include "kernel/develop.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "kernel/profile.h"
#include "kernel/projection.h"
#include "kernel/queries.h"
#include "kernel/shape.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::sheet {

inline constexpr double SHEET_RELIEF_WIDTH_FACTOR = 1;
inline constexpr double SHEET_RELIEF_DEPTH_FACTOR = 1;
inline constexpr double SHEET_RELIEF_EDGE_RADIUS_FACTOR = 0.5;
inline constexpr double SHEET_DEVELOP_DEFLECTION = 1e-3;
inline constexpr int SHEET_CUT_SLOPE_SAMPLES = 16;
inline constexpr int SHEET_GORE_SAMPLES = 64;
inline constexpr int SHEET_GORE_MAX = 720;
inline constexpr double SHEET_GORE_CHORD = 0.1;
inline constexpr double SHEET_GORE_ANGLE = 0.1;
inline constexpr double SHEET_GORE_GAP = 0.5;
inline constexpr double SHEET_GORE_AXIS_TOL = 1e-3;
inline constexpr int SHEET_GORE_CROSS = 16;
inline constexpr double SHEET_GORE_TRIM = 1e-3;
inline constexpr double SHEET_TANGENT_TOL = 1e-6;
inline constexpr double SHEET_JOIN_TOL = 1e-6;
inline constexpr double SHEET_PARALLEL_TOL = 1e-9;
inline constexpr int SHEET_LOFT_RULINGS = 256;
inline constexpr double SHEET_RULED_TOL = 0.01;
inline constexpr double SHEET_ROLL_WEDGE = 0.6;
inline constexpr double SHEET_ROLL_WEDGE_EXACT = 3.0;
inline constexpr double SHEET_ELBOW_FIT_TOL = 1e-3;
inline constexpr double SHEET_ELBOW_FIT_REL = 1e-4;
inline constexpr double SHEET_TOOL_MARGIN = 0.01;
inline constexpr int SHEET_SHARP_CUT_SLICES = 16;
inline constexpr double SHEET_CONE_TOL = 1e-9;
inline constexpr int SHEET_CONE_CUT_STEPS = 32;
inline constexpr double SHEET_SPLINE_FLAT_TOL = 1e-4;
inline constexpr double SHEET_REC_ANGLE = 1e-6;
inline constexpr double SHEET_PERF_SLOT_FACTOR = 5;
inline constexpr double SHEET_PERF_BRIDGE_FACTOR = 1;
inline constexpr double SHEET_PERF_RELIEF_FACTOR = 0.5;
inline constexpr double SHEET_PERF_GAP_FACTOR = 1;
inline constexpr double SHEET_PERF_MIN_CUT = 0.2;

struct BendReliefResolved {
    bool on = true;
    double width = 0, depth = 0, bottomRadius = 0, edgeRadius = 0;
};
BendReliefResolved resolveBendRelief(const BendRelief& r, double thickness);
struct EdgeReliefResolved {
    bool on = false;
    double width = 0, gap = 0, innerRadius = 0, edgeRadius = 0;
};
EdgeReliefResolved resolveEdgeRelief(const EdgeRelief& r, double thickness);
double trimGap(const NeighbourTrim& t);

const char* formKindName(FormTool::Kind k);

double hemSetback(Position pos, double angle, double radius, double thickness);

Transform3 bendMotion(const Piece& bend, double thickness, double kFactor = SHEET_DEFAULT_K);

struct ConeSector {
    Point2 P0 = Point2::Zero(), P1 = Point2::Zero(), Q0 = Point2::Zero(), Q1 = Point2::Zero();
    Vec2 e1 = Vec2::UnitY();
};
ConeSector coneSector(const ConeZone& z);
struct ConeTurn {
    Point3 A;
    Vec3 d;
    double psi = 0;
};
Result<ConeTurn> coneTurn(const Piece& b, double thickness, double kFactor);
Region coneSectorRegion(const ConeZone& z, const ConeSector& c, const std::string& atL0, const std::string& atW1, const std::string& atL1,
                        const std::string& atW0);

std::vector<double> lineCrossings(const Region& r, const Point2& origin, const Vec2& dir);

Result<std::vector<kernel::Curve2>> formFootprint(const kernel::Kernel& k, const Form& form, double thickness);
struct FormBody {
    kernel::Shape body;
    std::vector<int> remove;
    bool shell = true;
};
Result<FormBody> formBody(const kernel::Kernel& k, const Form& form, double thickness, const Transform3& F);

bool lineBendKeepsLeft(const Model& m, int wall, const Point2& q, const Vec2& a, bool fixedLeft);
double jogMinHeight(double angle, double radius, double thickness);

struct PerfResolved {
    bool on = false;
    double slot = 0, bridge = 0;
};
PerfResolved resolvePerforation(const Perforation& p, double thickness);
struct PerfRow {
    std::vector<std::pair<double, double>> slotSpans;
    bool tooShort = false;
    double minLength = 0;
};
PerfRow perforationRow(double a, double c, const PerfResolved& p, double reliefA = 0, double reliefC = 0);
double regionArea(const Region& r);
struct ZoneFrame {
    const Piece* b = nullptr;
    std::optional<ConeZone> cone;
    Point2 at(double w, double s) const;
    std::pair<double, double> local(const Point2& p) const;
    double ell(double w) const;
};
ZoneFrame zoneFrame(const Model& m, int bend);
void appendLocalSide(const ZoneFrame& f, double wa, double sa, double wb, double sb, const std::string& label, Loop& out);
std::vector<std::pair<double, double>> bendSegments(const Model& m, int bend);
std::vector<EndCut> endReliefs(const Model& m);
bool freeEnd(const Model& m, int bend, int end, const EndReliefs& trims);
std::pair<std::string, std::string> perfLabels(const Model& m, int bend);
void fillPerfLabels(Model& m);

std::vector<int> developOpenFaces(const kernel::Kernel& k, const kernel::Shape& S);

}
