// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "solver/sketch_problem.h"

#include "solver/problem.h"

namespace construe::solver {

struct SketchProblem::Impl {
    Problem p;
};

SketchProblem::SketchProblem() : impl_(std::make_unique<Impl>()) {}
SketchProblem::SketchProblem(const SketchProblem& other) : impl_(std::make_unique<Impl>(*other.impl_)) {}
SketchProblem::SketchProblem(SketchProblem&& other) noexcept : impl_(std::make_unique<Impl>()) { std::swap(impl_, other.impl_); }
SketchProblem& SketchProblem::operator=(const SketchProblem& other) {
    if (this != &other) *impl_ = *other.impl_;
    return *this;
}
SketchProblem& SketchProblem::operator=(SketchProblem&& other) noexcept {
    std::swap(impl_, other.impl_);
    return *this;
}
SketchProblem::~SketchProblem() = default;

Status SketchProblem::addPoint(EntityId id, double x, double y, bool fixed) { return impl_->p.addPoint(id, x, y, fixed); }
Status SketchProblem::addLine(EntityId id, EntityId p1, EntityId p2) { return impl_->p.addLine(id, p1, p2); }
Status SketchProblem::addCircle(EntityId id, EntityId center, double r, bool radiusFixed) {
    return impl_->p.addCircle(id, center, r, radiusFixed);
}
Status SketchProblem::addArc(EntityId id, EntityId center, EntityId start, EntityId end) {
    return impl_->p.addArc(id, center, start, end);
}
Status SketchProblem::addEllipse(EntityId id, EntityId center, double ux, double uy, double b, bool shapeFixed) {
    return impl_->p.addEllipse(id, center, ux, uy, b, shapeFixed);
}
Status SketchProblem::addEllipseArc(EntityId id, EntityId center, EntityId start, EntityId end, double ux, double uy,
                                    double b, bool shapeFixed) {
    return impl_->p.addEllipseArc(id, center, start, end, ux, uy, b, shapeFixed);
}
Status SketchProblem::addBSpline(EntityId id, const std::vector<EntityId>& poles, int degree, const std::vector<double>& knots,
                                 const std::vector<int>& mults, const std::vector<double>& weights, bool periodic) {
    return impl_->p.addBSpline(id, poles, degree, knots, mults, weights, periodic);
}
Result<std::optional<Branch>> SketchProblem::addConstraint(const ConstraintSpec& spec) { return impl_->p.addConstraint(spec); }
Status SketchProblem::remove(EntityId id) { return impl_->p.remove(id); }
Status SketchProblem::removeConstraint(ConstraintId id) { return impl_->p.removeConstraint(id); }
Status SketchProblem::setPoint(EntityId id, double x, double y) { return impl_->p.setPoint(id, x, y); }
Status SketchProblem::setRadius(EntityId id, double r) { return impl_->p.setRadius(id, r); }
Status SketchProblem::setFixed(EntityId id, bool fixed) { return impl_->p.setFixed(id, fixed); }
Status SketchProblem::setValue(ConstraintId id, double value) { return impl_->p.setValue(id, value); }
Status SketchProblem::setTarget(ConstraintId id, const std::vector<double>& target) { return impl_->p.setTarget(id, target); }
Status SketchProblem::setDriving(ConstraintId id, bool driving) { return impl_->p.setDriving(id, driving); }
Status SketchProblem::setBranch(ConstraintId id, const Branch& branch) { return impl_->p.setBranch(id, branch); }
Status SketchProblem::setBound(ConstraintId id, Bound b) { return impl_->p.setBound(id, b); }
Bound SketchProblem::bound(ConstraintId id) const { return impl_->p.bound(id); }

bool SketchProblem::hasEntity(EntityId id) const { return impl_->p.hasEntity(id); }
std::optional<EntityKind> SketchProblem::entityKind(EntityId id) const {
    const EntityData* e = impl_->p.entity(id);
    if (!e) return std::nullopt;
    return e->kind;
}
std::optional<ConstraintSpec> SketchProblem::constraint(ConstraintId id) const {
    const ConstraintSpec* c = impl_->p.constraint(id);
    if (!c) return std::nullopt;
    return *c;
}
std::vector<ConstraintSpec> SketchProblem::constraints() const {
    std::vector<ConstraintSpec> out;
    out.reserve(impl_->p.constraints().size());
    for (const auto& [id, c] : impl_->p.constraints()) out.push_back(c);
    return out;
}
std::optional<SketchEntity> SketchProblem::entity(EntityId id) const {
    const EntityData* e = impl_->p.entity(id);
    if (!e) return std::nullopt;
    return *e;
}
std::vector<EntityId> SketchProblem::entityIds() const {
    std::vector<EntityId> out;
    out.reserve(impl_->p.entities().size());
    for (const auto& [id, e] : impl_->p.entities()) out.push_back(id);
    return out;
}
std::pair<double, double> SketchProblem::point(EntityId id) const { return impl_->p.point(id); }
double SketchProblem::radius(EntityId id) const { return impl_->p.radius(id); }
std::array<double, 3> SketchProblem::ellipse(EntityId id) const { return impl_->p.ellipse(id); }
double SketchProblem::constraintResidual(ConstraintId id) const { return impl_->p.constraintResidual(id); }
double SketchProblem::measure(ConstraintId id) const { return impl_->p.measure(id); }
Result<Branch> SketchProblem::inferBranch(const ConstraintSpec& spec) const { return impl_->p.inferBranch(spec); }
double SketchProblem::characteristicLength() const { return impl_->p.characteristicLength(); }

SolveResult SketchProblem::solve(const SolveOptions& options) { return impl_->p.solve(options); }
Diagnosis SketchProblem::diagnose(const CancelToken* cancel) { return impl_->p.diagnose(cancel); }
std::vector<int> SketchProblem::selectIndependent(const std::vector<ConstraintSpec>& candidates,
                                                  const std::vector<EntityId>& targets, int* equations) const {
    return impl_->p.selectIndependent(candidates, targets, equations);
}
std::vector<int> SketchProblem::selectIndependentConditioned(const std::vector<ConstraintSpec>& candidates, const std::vector<EntityId>& targets,
                                                  int* equations, double wellConditioned, const std::vector<int>& groups) const {
    return impl_->p.selectIndependentConditioned(candidates, targets, equations, wellConditioned, groups);
}
Result<DragResult> SketchProblem::drag(const std::vector<DragTarget>& targets, const CancelToken* cancel) {
    return impl_->p.drag(targets, cancel);
}
std::vector<std::array<double, 2>> SketchProblem::pointMotions(EntityId point) const { return impl_->p.pointMotions(point); }

}
