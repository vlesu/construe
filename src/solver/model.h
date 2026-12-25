// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/spline.h"
#include "solver/problem.h"

#include <functional>
#include <map>
#include <optional>
#include <memory>
#include <vector>

namespace construe::solver {

inline constexpr double L_MIN = 1e-6;
inline constexpr double COORD_MAX = 1e9;
inline constexpr double TOL_CONV = 1e-10;
inline constexpr double INEQ_TOL = 1e-9;
inline constexpr int INEQ_MAX_PASSES = 8;
inline constexpr double ETA_REG = 1e-9;
inline constexpr double EPS_LEN = 1e-8;
inline constexpr double SCALED_MAX = 1e6;
inline constexpr double ARC_SWEEP_JUMP = 3.14159265358979323846;
inline constexpr double TAU_ZERO = 1e-12;
inline constexpr double TAU_RANK = 1e-9;
inline constexpr double TAU_GROUP = 1e-6;
inline constexpr double TAU_FREE = 1e-6;
inline constexpr double TOL_GRAD = 1e-13;
inline constexpr double EPS_STEP = 1e-14;
inline constexpr double DL_DELTA0 = 0.1;
inline constexpr double DL_GROW = 3.0;
inline constexpr double DL_SHRINK = 0.5;
inline constexpr double RHO_LOW = 0.25;
inline constexpr double RHO_HIGH = 0.75;
inline constexpr int DL_MAX_ITER = 100;
inline constexpr double LM_TAU = 1e-3;
inline constexpr double LM_NU0 = 2.0;
inline constexpr int LM_MAX_ITER = 100;
inline constexpr double HOMOTOPY_REL = 0.1;
inline constexpr double HOMOTOPY_ANGLE = 3.14159265358979323846 / 18;
inline constexpr int HOMOTOPY_MAX_N0 = 64;
inline constexpr double HOMOTOPY_MIN_DT = 1.0 / 256;
inline constexpr int HOMOTOPY_MAX_HALVINGS = 4;
inline constexpr double HOMOTOPY_TOL_MID = 1e-6;
inline constexpr double SHAPE_WEIGHT = 1e-3;
inline constexpr int SHAPE_MAX_ITER = 50;
inline constexpr int SHAPE_BACKTRACK = 8;
inline constexpr double SHAPE_STEP_MAX = 0.5;
inline constexpr double SHAPE_TOL = 1e-9;
inline constexpr double HOMOTOPY_MOVE_MAX = 1.0;
inline constexpr double SOLVE_MOVE_MAX = 10.0;
inline constexpr int DRAG_INIT_CORR = 10;
inline constexpr int DRAG_MAX_OUTER = 25;
inline constexpr int DRAG_MAX_CORR = 5;
inline constexpr double DRAG_STEP_CAP = 0.25;
inline constexpr int DRAG_BACKTRACK = 8;
inline constexpr double DRAG_EPS_STEP = 1e-10;
inline constexpr double DRAG_ARMIJO = 1e-4;
inline constexpr double TOL_REACH = 1e-9;
inline constexpr int DENSE_WARN = 1000;
inline constexpr int SPARSE_MIN_COLS = 100;
inline constexpr double SPARSE_MAX_DENSITY = 0.1;
inline constexpr double SPARSE_RANK_MARGIN = 1e3;

enum class EqKind { Subst, Fixation, General };

struct GenFn {
    virtual ~GenFn() = default;
    virtual double value(const double* x) const = 0;
    virtual void gradient(const double* x, double* g) const = 0;
};

struct Equation {
    int group = 1;
    uint64_t owner = 0;
    int k = 0;
    EqKind kind = EqKind::General;
    int i = -1, j = -1;
    double c = 0.0;
    std::vector<int> params;
    std::shared_ptr<const GenFn> fn;
    bool ineq = false;

    double residual(const std::vector<double>& x, double L) const;
    void gradient(const std::vector<double>& x, double L, std::vector<std::pair<int, double>>& out) const;
    std::vector<int> allParams() const;
};

struct ModelEntity {
    EntityId id = 0;
    EntityKind kind = EntityKind::Point;
    int px = -1, py = -1;
    int pr = -1;
    int pux = -1, puy = -1, pb = -1;
    EntityId p1 = 0, p2 = 0, center = 0, start = 0, end = 0;
    std::vector<EntityId> poles;
    std::shared_ptr<const spline::Flat> curve;
};

struct ValueOverrides {
    std::map<ConstraintId, double> value;
    std::map<ConstraintId, double> phi;
    std::map<ConstraintId, std::vector<double>> target;
};

struct Model {
    double L = L_MIN;
    std::vector<ParamKey> keys;
    std::vector<double> x0;
    std::vector<bool> fixed;
    std::map<ParamKey, int> index;
    std::map<EntityId, ModelEntity> entities;
    std::vector<Equation> equations;
    std::vector<int> origin;
    std::map<EntityId, EntityId> coincidentRoot;
    std::map<ConstraintId, int> curveParam;
    std::map<std::pair<ConstraintId, int>, int> contactParam;
    std::map<std::pair<ConstraintId, int>, int> offsetParam;
    std::map<std::pair<ConstraintId, int>, int> distParam;
    std::map<ConstraintId, ConstraintId> contactShare;
    EntityId rootOf(EntityId e) const {
        auto it = coincidentRoot.find(e);
        return it == coincidentRoot.end() ? e : it->second;
    }

    int param(EntityId e, int slot) const { return index.at({e, slot}); }
    std::pair<int, int> pointParams(EntityId e) const { return {param(e, 0), param(e, 1)}; }
};

Model buildModel(const Problem& p, const ValueOverrides* overrides = nullptr, std::optional<double> lengthScale = std::nullopt);
double computeL(const Problem& p);
double dragLength(const Problem& p, const std::vector<DragTarget>& targets);
std::vector<Equation> constraintEquations(const Model& m, const ConstraintSpec& c, const ValueOverrides* ov = nullptr);
double measureAt(const Model& m, const ConstraintSpec& c, const std::vector<double>& x);
bool guardsAccept(const Model& m, const Problem& p, const std::vector<double>& xOld, const std::vector<double>& xNew);
std::vector<EntityId> degenerateEntities(const Model& m, const std::vector<double>& x);
std::vector<EntityId> underconstrained(const Model& m, const std::vector<bool>& paramFree);

}
