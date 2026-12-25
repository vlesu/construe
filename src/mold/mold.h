// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "mold/mold_export.h"

#include <map>
#include <optional>
#include <vector>

namespace construe::mold {

inline constexpr double MOLD_DRAFT_MIN_DEFAULT = 1.0 * 3.14159265358979323846 / 180;
inline constexpr double MOLD_VERTICAL_TOL = 1e-6;
inline constexpr double MOLD_SAMPLE_DEFLECTION = 0.1;
inline constexpr double MOLD_RAY_OFFSET = 1e-3;
inline constexpr double MOLD_CHAIN_TOL = 1e-3;
inline constexpr double MOLD_SIDE_MARGIN = 1.0;
inline constexpr double MOLD_SIDE_STROKE_EXTRA = 2.0;
inline constexpr double MOLD_COOLING_STEP = 1.0;

enum class DraftClass { Positive, Negative, NeedsDraft, Vertical, Crossing };

struct DraftOptions {
    Vec3 dir = Vec3::UnitZ();
    double minAngle = MOLD_DRAFT_MIN_DEFAULT;
};

struct FaceDraft {
    int face = 0;
    DraftClass cls = DraftClass::Vertical;
    double minAngle = 0, maxAngle = 0;
    bool undercut = false;
};

struct DraftAnalysis {
    std::vector<FaceDraft> faces;
    std::vector<int> undercuts;
    std::map<DraftClass, int> counts;
};

struct Polyline {
    std::vector<Point3> points;
    int face = -1;
    int edge = -1;
};

struct Chain {
    std::vector<Point3> points;
    bool closed = false;
    std::vector<int> pieces;
};

struct SideCore {
    std::vector<int> faces;
    Vec3 retract = Vec3::UnitX();
    double depth = 0, stroke = 0, width = 0;
    Point3 boxMin = Point3::Zero(), boxMax = Point3::Zero();
};

enum class Half { Core, Cavity };
enum class ChannelKind { Round, Trapezoid, HalfRound };

struct Channel {
    ChannelKind kind = ChannelKind::Round;
    double D = 0;
    double width = 0, depth = 0, wallAngle = 0;
    Half half = Half::Cavity;
};

enum class GateKind { Side, Tunnel, Pin };

struct Gate {
    GateKind kind = GateKind::Side;
    double b = 0, h = 0, l = 0;
    double d = 0, cone = 0, tilt = 0;
    Half half = Half::Core;
};

struct FeedDefaults {
    double h = 0, b = 0, l = 0, d = 0, D = 0;
};

struct CoolingChannel {
    Point3 a = Point3::Zero(), b = Point3::Zero();
};

struct Obstacle {
    Point3 a = Point3::Zero(), b = Point3::Zero();
    double radius = 0;
};

struct CoolingCheck {
    enum class Kind { Cavity, Obstacle } kind = Kind::Cavity;
    int channel = 0, other = -1;
    double distance = 0, required = 0;
    Point3 at = Point3::Zero();
};

CONSTRUE_MOLD_API Result<DraftAnalysis> analyzeDraft(const kernel::Kernel& k, const kernel::Shape& body, const DraftOptions& options);
CONSTRUE_MOLD_API Result<std::vector<Polyline>> partingPolylines(const kernel::Kernel& k, const kernel::Shape& body, const DraftAnalysis& analysis,
                                                                  const Vec3& dir);
CONSTRUE_MOLD_API std::vector<Chain> chainPolylines(const std::vector<Polyline>& polylines, double tol = MOLD_CHAIN_TOL);
CONSTRUE_MOLD_API std::vector<int> windowChains(const std::vector<Chain>& chains, const Vec3& dir);
CONSTRUE_MOLD_API Result<SideCore> sideCore(const kernel::Kernel& k, const kernel::Shape& body, const std::vector<int>& faces, const Vec3& dir,
                                            const std::optional<Vec3>& retract = std::nullopt);
CONSTRUE_MOLD_API Result<double> inclinedAngle(double depth, double ejectStroke);
CONSTRUE_MOLD_API Result<double> sliderPinLength(double stroke, double alpha);
CONSTRUE_MOLD_API double channelArea(const Channel& c);
CONSTRUE_MOLD_API double gateVolume(const Gate& g);
CONSTRUE_MOLD_API FeedDefaults feedDefaults(double s);
CONSTRUE_MOLD_API Result<double> nearestLength(const std::vector<double>& row, double need);
CONSTRUE_MOLD_API std::vector<CoolingCheck> coolingViolations(const kernel::Kernel& k, const std::vector<CoolingChannel>& channels, double d,
                                                               const kernel::Shape& cavity, const std::vector<Obstacle>& obstacles);

}
