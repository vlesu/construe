// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_geom/math.h"
#include "kernel/kernel_fwd.h"
#include "kernel/queries.h"
#include "kernel/shape.h"
#include "rec/rec_export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace construe::rec {

inline constexpr double REC_LIN_TOL = 1e-6;
inline constexpr double REC_ANGLE_TOL = 1e-6;
inline constexpr double REC_MATCH_DIST = 1e-3;
inline constexpr double REC_ROUND_SPREAD = 4;
inline constexpr double REC_FINISH_CHAIN_REL = 0.02;
#ifdef CONSTRUE_OPTIMIZED_BUILD
inline constexpr double REC_TIME_SCALE = 1;
#else
inline constexpr double REC_TIME_SCALE = 8;
#endif

struct EdgeKey {
    Point3 key = Point3::Zero();
    double length = 0;
    kernel::CurveInfo::Kind kind = kernel::CurveInfo::Kind::Other;
    std::vector<EdgeKey> pieces;
};

struct Op {
    enum class Kind { Extrude, Revolve, Hole, CircleCut, Pattern, Mirror, Chamfer, Fillet, Draft, Loft, Shell, Sweep, Rib };
    Kind kind = Kind::Extrude;
    Plane plane;
    std::vector<kernel::Curve2> curves;
    double depth = 0;
    bool cut = false;
    bool reverse = false;
    Point3 axisOrigin = Point3::Zero();
    Vec3 axisDir = Vec3::UnitY();
    double sector = 0;
    std::vector<Point3> points;
    std::string holeKind;
    std::string size, fit;
    double pitch = 0;
    double radius = 0;
    bool through = false;
    bool both = false;
    int target = -1;
    struct Direction {
        Vec3 dir = Vec3::UnitX();
        int count = 1;
        double spacing = 0;
    };
    std::vector<Direction> linear;
    bool circular = false;
    int count = 0;
    std::string mirrorPlane;
    double size2 = 0;
    double size3 = 0;
    std::vector<EdgeKey> edges;
    std::vector<Vec3> normals;
    double angle = 0;
    Plane plane2;
    std::vector<kernel::Curve2> curves2;
    struct Text {
        std::string text, font;
        double height = 0;
        Point2 anchor = Point2::Zero();
        double angle = 0;
        bool kerning = false;
    };
    std::optional<Text> text;
    std::vector<Text> moreTexts;
    int sketchOf = -1;
    std::vector<kernel::Curve2> shared;
};

struct Note {
    std::string kind;
    std::string detail;
    std::vector<Point3> at = {};
};

struct Plan {
    std::vector<Op> ops;
    kernel::Shape core;
    std::string baseKind = "none";
    size_t baseOps = 0;
    std::vector<kernel::Shape> after;
    std::vector<double> dv;
    std::vector<size_t> resume;
    std::vector<Note> notes;
};

CONSTRUE_REC_API Plan recognize(const kernel::Kernel& k, const kernel::Shape& body, const Cancel* cancel = nullptr);

CONSTRUE_REC_API std::vector<Plan> finishingReordered(const Plan& plan, size_t failed);

CONSTRUE_REC_API std::vector<Plan> finishingMovedEarlier(const Plan& plan, size_t failed);

CONSTRUE_REC_API std::vector<Plan> finishingJoinedRun(const Plan& plan);

CONSTRUE_REC_API bool bodiesMatch(const kernel::Kernel& k, const kernel::Shape& a, const kernel::Shape& b,
                                  double roundTol = 0);

CONSTRUE_REC_API double roundValue(double v, double tol);

CONSTRUE_REC_API bool insideCurves(const std::vector<kernel::Curve2>& curves, const Point2& q);

}
