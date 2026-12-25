// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_geom/spline.h"
#include "sketch/data.h"
#include "sketch/result.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::sketch {

using Values = std::map<std::string, Result<double>>;

CONSTRUE_SKETCH_API SolvedState stateOf(const SketchData& s);
CONSTRUE_SKETCH_API spline::Curve splineCurve(const Entity& e, const SolvedState& state, const SketchData* s = nullptr);
CONSTRUE_SKETCH_API SketchData applySolution(SketchData s, const SolvedState& state);

CONSTRUE_SKETCH_API SketchResult solve(const SketchData& s, const Values& values);
CONSTRUE_SKETCH_API uint64_t solveCount();
CONSTRUE_SKETCH_API Result<Branch> inferBranch(const SketchData& s, const Constraint& c, std::optional<double> value = std::nullopt);
CONSTRUE_SKETCH_API Result<double> measure(const SketchData& s, const std::string& constraintId);

struct DragPlan {
    struct Target {
        bool radius = false;
        std::string entity;
        Point2 start = Point2::Zero();
    };
    std::vector<Target> targets;
    Point2 grab = Point2::Zero();
};

struct SketchDragResult {
    enum class Status { Reached, Constrained, Failed };
    Status status = Status::Failed;
    SolvedState state;
    std::map<std::string, double> reference;
};

CONSTRUE_SKETCH_API Result<DragPlan> dragBegin(const SketchData& s, const SolvedState& state, const std::string& entity, const Point2& grab);
CONSTRUE_SKETCH_API SketchDragResult drag(const SketchData& s, const Values& values, const SolvedState& state, const DragPlan& plan,
                      const Point2& cursor);

CONSTRUE_SKETCH_API std::vector<Point2> pointMotions(const SketchData& s, const Values& values, const SolvedState& state, const std::string& point);
CONSTRUE_SKETCH_API ProfileSet regions(const SketchData& s, const SolvedState& state);
CONSTRUE_SKETCH_API RegionTriangles triangulateRegion(const Region& region, double chordTol);

struct WeakSet {
    std::vector<Constraint> items;
    std::vector<Constraint> implicit;
    std::vector<Constraint> auxiliary;
    std::map<std::string, double> values;
    int dof = 0;
};
CONSTRUE_SKETCH_API WeakSet weakConstraints(const SketchData& s, const SolvedState& state, const Values& values);
CONSTRUE_SKETCH_API std::map<std::string, double> measureWeak(const SketchData& s, const SolvedState& state, const std::vector<Constraint>& weak);
CONSTRUE_SKETCH_API std::optional<double> weakValue(const Constraint& c, const SolvedState& state);
CONSTRUE_SKETCH_API bool isWeakId(const std::string& id);
CONSTRUE_SKETCH_API std::set<std::string> axisLines(const SketchData& s);
struct AxisLine {
    Point2 p, dir;
};
CONSTRUE_SKETCH_API bool diametralAxisAtPoint(const SketchData& s, const Constraint& c, const SolvedState* st = nullptr, const std::vector<AxisLine>& axes = {});
CONSTRUE_SKETCH_API SketchResult solveHeld(const SketchData& s, const Values& values);
CONSTRUE_SKETCH_API SketchResult solveWithWeak(const SketchData& s, const Values& values, const WeakSet& ws);
CONSTRUE_SKETCH_API SketchResult solveKeeping(const SketchData& s, const Values& values);

CONSTRUE_SKETCH_API std::optional<std::vector<std::string>> normalizeRefs(const SketchData& s, const Constraint& c);

inline constexpr std::array<const char*, 3> DATUM_PLANE_IDS = {"plane:front", "plane:top", "plane:right"};
inline constexpr std::array<const char*, 3> DATUM_AXIS_IDS = {"axis:x", "axis:y", "axis:z"};
CONSTRUE_SKETCH_API std::optional<construe::Plane> datumPlane(const std::string& datumId);
CONSTRUE_SKETCH_API std::optional<Vec3> datumAxis(const std::string& axisId);
struct DatumDirection {
    const char* id;
    Vec3 dir;
};
CONSTRUE_SKETCH_API const std::array<DatumDirection, 3>& datumPlaneNormals();
CONSTRUE_SKETCH_API const std::array<DatumDirection, 3>& datumAxisDirections();
CONSTRUE_SKETCH_API construe::Plane faceFrame(const Point3& pointOnPlane, const Vec3& outwardNormal);

inline constexpr double PROFILE_MERGE_TOL = 1e-6;
inline constexpr int TEXT_PATH_SAMPLES = 4096;
CONSTRUE_SKETCH_API std::optional<font::TextPath> textPathOf(const SketchData& s, const Entity& text, const SolvedState& state);
CONSTRUE_SKETCH_API font::Layout textLayout(const SketchData& s, const Entity& text, const font::Font& f, const SolvedState& state,
                                            bool* badPath = nullptr);
inline constexpr double PROFILE_ANGLE_TOL = 1e-9;
inline constexpr double FRAME_DEGENERATE_TOL = 1e-9;
inline constexpr double REGION_MIN_CHORD = 1e-4;
inline constexpr double REGION_MAX_CHORD = 1e3;
inline constexpr double REGION_ARC_MAX_STEP = 0.78539816339744830962;
inline constexpr int REGION_ARC_MAX_SEGMENTS = 1024;
inline constexpr int REGION_ROW_DEPTH = 6;
inline constexpr double REGION_EAR_EPS = 1e-12;
inline constexpr int ELLIPSE_CROSS_SAMPLES = 256;
inline constexpr int ELLIPSE_REFINE_ITER = 60;
inline constexpr double WEAK_ALIGN_TOL = 1e-9;
inline constexpr int WEAK_ROUND_DIGITS = 3;
inline constexpr double WEAK_ROUND_TOL = 1e-6;
inline constexpr double WEAK_BASE_ROUND_TOL = 1e-6;
inline constexpr double WEAK_COND_TOL = 1e-2;

}
