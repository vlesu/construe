// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "solver/solver_export.h"
#include "solver/types.h"

#include <array>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace construe::solver {

struct SketchEntity {
    EntityKind kind = EntityKind::Point;
    double x = 0, y = 0;
    bool fixed = false;
    EntityId p1 = 0, p2 = 0, center = 0, start = 0, end = 0;
    double r = 0;
    bool radiusFixed = false;
    double ux = 0, uy = 0, b = 0;
    bool shapeFixed = false;
    std::vector<EntityId> poles;
    int degree = 0;
    std::vector<double> knots, weights;
    std::vector<int> mults;
    bool periodic = false;
};

class CONSTRUE_SOLVER_API SketchProblem {
public:
    SketchProblem();
    SketchProblem(const SketchProblem& other);
    SketchProblem(SketchProblem&& other) noexcept;
    SketchProblem& operator=(const SketchProblem& other);
    SketchProblem& operator=(SketchProblem&& other) noexcept;
    ~SketchProblem();

    Status addPoint(EntityId id, double x, double y, bool fixed = false);
    Status addLine(EntityId id, EntityId p1, EntityId p2);
    Status addCircle(EntityId id, EntityId center, double r, bool radiusFixed = false);
    Status addArc(EntityId id, EntityId center, EntityId start, EntityId end);
    Status addEllipse(EntityId id, EntityId center, double ux, double uy, double b, bool shapeFixed = false);
    Status addEllipseArc(EntityId id, EntityId center, EntityId start, EntityId end, double ux, double uy, double b,
                         bool shapeFixed = false);
    Status addBSpline(EntityId id, const std::vector<EntityId>& poles, int degree, const std::vector<double>& knots,
                      const std::vector<int>& mults, const std::vector<double>& weights, bool periodic);
    Result<std::optional<Branch>> addConstraint(const ConstraintSpec& spec);
    Status remove(EntityId id);
    Status removeConstraint(ConstraintId id);
    Status setPoint(EntityId id, double x, double y);
    Status setRadius(EntityId id, double r);
    Status setFixed(EntityId id, bool fixed);
    Status setValue(ConstraintId id, double value);
    Status setTarget(ConstraintId id, const std::vector<double>& target);
    Status setDriving(ConstraintId id, bool driving);
    Status setBranch(ConstraintId id, const Branch& branch);
    Status setBound(ConstraintId id, Bound b);
    Bound bound(ConstraintId id) const;

    bool hasEntity(EntityId id) const;
    std::optional<EntityKind> entityKind(EntityId id) const;
    std::optional<ConstraintSpec> constraint(ConstraintId id) const;
    std::vector<ConstraintSpec> constraints() const;
    std::optional<SketchEntity> entity(EntityId id) const;
    std::vector<EntityId> entityIds() const;
    std::pair<double, double> point(EntityId id) const;
    double radius(EntityId id) const;
    std::array<double, 3> ellipse(EntityId id) const;
    double constraintResidual(ConstraintId id) const;
    double measure(ConstraintId id) const;
    Result<Branch> inferBranch(const ConstraintSpec& spec) const;
    double characteristicLength() const;

    SolveResult solve(const SolveOptions& options = {});
    Diagnosis diagnose(const CancelToken* cancel = nullptr);
    std::vector<int> selectIndependent(const std::vector<ConstraintSpec>& candidates,
                                       const std::vector<EntityId>& targets, int* equations = nullptr) const;
    std::vector<int> selectIndependentConditioned(const std::vector<ConstraintSpec>& candidates, const std::vector<EntityId>& targets,
                                       int* equations, double wellConditioned, const std::vector<int>& groups) const;
    Result<DragResult> drag(const std::vector<DragTarget>& targets, const CancelToken* cancel = nullptr);
    std::vector<std::array<double, 2>> pointMotions(EntityId point) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
