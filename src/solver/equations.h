// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "solver/solver_export.h"
#include "solver/types.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace construe::solver {

struct Term {
    const void* system = nullptr;
    int node = -1;
    double constant = 0.0;

    Term() = default;
    Term(double value) : constant(value) {}
};

CONSTRUE_SOLVER_API Term operator+(const Term& a, const Term& b);
CONSTRUE_SOLVER_API Term operator-(const Term& a, const Term& b);
CONSTRUE_SOLVER_API Term operator*(const Term& a, const Term& b);
CONSTRUE_SOLVER_API Term operator/(const Term& a, const Term& b);
CONSTRUE_SOLVER_API Term operator-(const Term& a);
CONSTRUE_SOLVER_API Term sqrt(const Term& a);
CONSTRUE_SOLVER_API Term sin(const Term& a);
CONSTRUE_SOLVER_API Term cos(const Term& a);
CONSTRUE_SOLVER_API Term atan2(const Term& y, const Term& x);
CONSTRUE_SOLVER_API Term abs(const Term& a);
CONSTRUE_SOLVER_API Term floor(const Term& a);
CONSTRUE_SOLVER_API Term ceil(const Term& a);
CONSTRUE_SOLVER_API Term ifLess(const Term& a, const Term& b, const Term& then, const Term& otherwise);

class CONSTRUE_SOLVER_API ExternalFn {
public:
    virtual ~ExternalFn();
    virtual int inputs() const = 0;
    virtual int outputs() const = 0;
    virtual bool evaluate(const double* in, double* out, double* jac) const = 0;
};

enum class EquationsStatus { Converged, NotConverged, Conflict, Redundant, Cancelled };

struct EquationsResult {
    EquationsStatus status = EquationsStatus::Converged;
    std::vector<double> x;
    int dof = 0;
    std::vector<bool> freeParam;
    std::optional<Diagnosis> diagnosis;
    double maxResidual = 0;
};

class CONSTRUE_SOLVER_API Equations {
public:
    Equations();
    Equations(const Equations& other);
    Equations(Equations&& other) noexcept;
    Equations& operator=(const Equations& other);
    Equations& operator=(Equations&& other) noexcept;
    ~Equations();

    void setLength(double L);
    double length() const;
    void setSkipDiagnosis(bool skip);

    int addParam(double value, bool fixed = false);
    int paramCount() const;
    Term param(int index);
    std::vector<double> values() const;
    Status setValues(const std::vector<double>& values);
    std::vector<bool> fixed() const;
    Status setFixed(int index, bool fixed);

    Result<std::vector<Term>> external(std::shared_ptr<const ExternalFn> fn, const std::vector<Term>& inputs);

    Result<int> addEquation(uint64_t owner, const Term& residual, bool aux = false, double failValue = 1.0);
    Result<int> addInequality(uint64_t owner, const Term& g, double failValue = 1.0);
    bool isInequality(int equation) const;
    std::vector<int> activeInequalities(const std::vector<double>& x) const;
    int equationCount() const;
    uint64_t equationOwner(int equation) const;
    std::vector<int> equationParams(int equation) const;

    std::vector<double> residuals(const std::vector<double>& x) const;
    std::vector<double> jacobian(const std::vector<double>& x) const;
    EquationsResult solve(const CancelToken* cancel = nullptr) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
