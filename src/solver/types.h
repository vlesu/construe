// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "solver/solver_export.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::solver {

using EntityId = uint64_t;
using ConstraintId = uint64_t;

inline constexpr EntityId ORIGIN_ID = 0xFFFFFFFFFFFFFFFFull;
inline constexpr EntityId PROJ_ID_BASE = 0x8000000000000000ull;
inline constexpr EntityId PROJ_POLE_BASE = PROJ_ID_BASE + 4000000000000000000ull;
inline constexpr EntityId CURVE_PARAM_ID = 0xFFFFFFFFFFFFFFFEull;

struct ParamKey {
    EntityId entity = 0;
    int slot = 0;
    auto operator<=>(const ParamKey&) const = default;
};

enum class EntityKind { Point, Line, Circle, Arc, Ellipse, EllipseArc, BSpline };
inline bool isEllipseKind(EntityKind k) { return k == EntityKind::Ellipse || k == EntityKind::EllipseArc; }

enum class ConstraintType {
    Coincident,
    Horizontal,
    Vertical,
    Parallel,
    Perpendicular,
    Tangent,
    Equal,
    Concentric,
    PointOnObject,
    Midpoint,
    Symmetric,
    Fix,
    Collinear,
    ArcLength,
    ArcAngle,
    PathLength,
    Distance,
    DistanceX,
    DistanceY,
    Length,
    Radius,
    Diameter,
    Angle,
    SemiMajor,
    SemiMinor,
    EllipseAngle,
    Translate,
    Rotate,
    Curvature,
    OffsetCurve,
    CarrierJoint,
};

CONSTRUE_SOLVER_API const char* constraintTypeName(ConstraintType t);
CONSTRUE_SOLVER_API std::optional<ConstraintType> parseConstraintType(const std::string& s);
CONSTRUE_SOLVER_API bool isDimension(ConstraintType t);

enum class Contact { External, Internal1, Internal2 };

struct Branch {
    enum class Kind { Side, Contact, Angle };
    Kind kind = Kind::Side;
    int side = 1;
    Contact contact = Contact::External;
    int sign = 1;
    bool supplementary = false;
    bool operator==(const Branch&) const = default;
};

struct ConstraintSpec {
    ConstraintId id = 0;
    ConstraintType type = ConstraintType::Coincident;
    std::vector<EntityId> refs;
    std::optional<double> value;
    std::vector<double> target;
    bool driving = true;
    std::optional<Branch> branch;
    bool far = false;
    bool inside = false;
    bool removeLast = false;
};

enum class Bound { None, Min, Max };

enum class SolveStatus { Converged, ConvergedRedundant, Inconsistent, NotConverged, Cancelled };
enum class SolveMethod { DogLeg, LevenbergMarquardt, Homotopy, None };
enum class GroupKind { Redundant, Conflicting, Undetermined };

CONSTRUE_SOLVER_API const char* solveStatusName(SolveStatus s);
CONSTRUE_SOLVER_API const char* groupKindName(GroupKind k);

struct Group {
    GroupKind kind = GroupKind::Redundant;
    std::vector<ConstraintId> constraints;
    std::vector<EntityId> arcs;
    ConstraintId suggested = 0;
};

struct Diagnosis {
    int dof = 0;
    int rank = 0;
    std::vector<Group> groups;
    std::vector<ConstraintId> conflicting;
    std::vector<ConstraintId> redundant;
    std::vector<ConstraintId> suggestedRemoval;
    std::vector<ParamKey> freeParams;
    std::vector<EntityId> underconstrainedEntities;
    std::vector<EntityId> degenerateArcs;
    std::optional<bool> resolveConverged;
};

struct SolveResult {
    SolveStatus status = SolveStatus::Converged;
    int dof = 0;
    double maxResidual = 0;
    double bestResidual = 0;
    int iterations = 0;
    SolveMethod method = SolveMethod::None;
    std::vector<ConstraintId> unsatisfied;
    std::vector<EntityId> unsatisfiedArcs;
    std::vector<ParamKey> freeParams;
    std::vector<EntityId> underconstrainedEntities;
    std::vector<EntityId> degenerateEntities;
    std::map<ConstraintId, double> referenceValues;
    std::optional<Diagnosis> diagnosis;
};

struct CancelToken {
    std::atomic<bool> requested{false};
};

struct SolveOptions {
    bool diagnosis = true;
    const CancelToken* cancel = nullptr;
};

struct DragTarget {
    enum class Kind { Point, Radius };
    Kind kind = Kind::Point;
    EntityId entity = 0;
    double x = 0, y = 0;
};

enum class DragStatus { Reached, Constrained, Failed, Cancelled };
CONSTRUE_SOLVER_API const char* dragStatusName(DragStatus s);

struct DragResult {
    DragStatus status = DragStatus::Failed;
    int iterations = 0;
    double maxResidual = 0;
    double targetDistance = 0;
};

}
