// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "solver/equations.h"
#include "solver/types.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace construe::solver {

struct SystemFn {
    virtual ~SystemFn() = default;
    virtual double value(const double* x) const = 0;
    virtual void gradient(const double* x, double* g) const = 0;
};

struct System {
    double L = 1;
    std::vector<double> x0;
    std::vector<bool> fixed;
    struct Eq {
        uint64_t owner = 0;
        std::vector<int> params;
        std::shared_ptr<const SystemFn> fn;
        bool aux = false;
        bool ineq = false;
    };
    std::vector<Eq> equations;
    bool skipDiagnosis = false;
};

using SystemStatus = EquationsStatus;
using SystemResult = EquationsResult;

SystemResult solveSystem(const System& s, const CancelToken* cancel = nullptr);

}
