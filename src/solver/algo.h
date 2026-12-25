// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "solver/linalg.h"
#include "solver/model.h"

#include <Eigen/Dense>

#include <functional>

#include <vector>

namespace construe::solver {

struct Substitution {
    std::vector<int> unk;
    std::vector<double> off;
    std::vector<int> rootParam;
    std::vector<std::vector<int>> members;
    std::vector<double> z0;
    std::vector<int> generalEqs;
    std::vector<int> constantEqs;
    bool depsFlag = false;
};

Substitution substitute(const Model& m, const std::vector<int>& eqs, const std::vector<double>& x0,
                        const std::vector<int>& dragParams = {});

struct Component {
    std::vector<int> unknowns;
    std::vector<int> eqs;
};

std::vector<Component> components(const Model& m, const Substitution& s);

std::vector<double> unfold(const Substitution& s, const std::vector<double>& z, const std::vector<double>& base);

void evalSystem(const Model& m, const Substitution& s, const std::vector<int>& eqs, const std::vector<int>& unknowns,
                const std::vector<double>& x, Eigen::VectorXd& r, Eigen::MatrixXd* J);

enum class IterOutcome { Converged, Stationary, SmallStep, IterLimit, Cancelled };

struct IterSystem {
    std::function<void(const Eigen::VectorXd&, Eigen::VectorXd&, Eigen::MatrixXd*)> eval;
    std::function<bool(const Eigen::VectorXd&, const Eigen::VectorXd&)> accept;
    const CancelToken* cancel = nullptr;
};

struct IterResult {
    IterOutcome outcome;
    Eigen::VectorXd z;
    int iterations;
};

IterResult dogLeg(const IterSystem& sys, const Eigen::VectorXd& z0);
IterResult levenbergMarquardt(const IterSystem& sys, const Eigen::VectorXd& z0);

struct CoreResult {
    bool converged = false;
    bool cancelled = false;
    std::vector<double> x1;
    std::vector<double> xBest;
    int iterations = 0;
    SolveMethod method = SolveMethod::None;
    std::vector<double> xFar;
};

CoreResult solveCore(const Problem& p, const Model& m, const std::vector<int>& eqs, const std::vector<double>& x0,
                     const CancelToken* cancel, bool allowHomotopy = true, bool limitMove = true);

struct ActiveResult {
    CoreResult core;
    std::vector<int> active;
};
ActiveResult solveActive(const Problem& p, const Model& m, const std::vector<int>& eqs, const std::vector<double>& x0,
                         const CancelToken* cancel, bool allowHomotopy = true, bool limitMove = true);
Model subsetModel(const Model& m, const std::vector<int>& eqs);
bool hasInequality(const Model& m);
Model bindingModel(const Model& m, const std::vector<double>& x = {});

bool withinMoveLimit(const Model& m, const std::vector<double>& x0, const std::vector<double>& x);

double maxResidual(const Model& m, const std::vector<int>& eqs, const std::vector<double>& x);

struct RankInfo {
    int dof = 0;
    int rank = 0;
    std::vector<bool> freeParam;
    OrrqrResult qr;
    std::vector<int> eqs;
    std::vector<int> freeIdx;
};
RankInfo fullRank(const Model& m, const std::vector<int>& eqs, const std::vector<double>& x);

RankInfo componentRank(const Model& m, const std::vector<int>& eqs, const std::vector<double>& x, bool& depsFlag);

Diagnosis diagnoseAt(const Problem& p, const Model& m, const std::vector<double>& x, const CancelToken* cancel,
                     std::vector<double>* xK, bool& cancelled);

std::vector<ParamKey> freeKeys(const Model& m, const std::vector<bool>& freeParam);

inline bool isCancelled(const CancelToken* c) { return c && c->requested.load(std::memory_order_relaxed); }

}
