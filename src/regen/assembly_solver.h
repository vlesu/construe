// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/model.h"
#include "doc/types.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "regen/assembly_model.h"
#include "regen/regen_export.h"

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::regen {

struct MatePull {
    std::string instance;
    Vec3 grab = Vec3::Zero();
    Vec3 target = Vec3::Zero();
};

struct MateSolveOptions {
    bool translationOnly = false;
    std::optional<MatePull> pull;
    std::set<std::string> rigid;
    std::set<std::string> still;
    std::map<std::string, double> drives;
};

class CONSTRUE_REGEN_API AssemblySolver {
public:
    virtual ~AssemblySolver();
    virtual void solveMates(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                            const expr::DocumentUnits& units, AssemblyState& st,
                            const std::optional<std::pair<std::string, Motion3>>& drag, std::map<std::string, double>* residuals,
                            const MateSolveOptions& opts) const = 0;
    virtual void solveMatesOnPatternChildren(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                             const expr::DocumentUnits& units, AssemblyState& st, const MateSolveOptions& base,
                                             const std::optional<std::pair<std::string, Motion3>>& drag) const = 0;
    virtual void evaluateInstancePatterns(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                          const expr::DocumentUnits& units, AssemblyState& st, const AssemblyState* reuse) const = 0;
    virtual AssemblyState explodedSolve(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                        const expr::DocumentUnits& units, const AssemblyState& st, bool& autoComputed,
                                        std::vector<std::string>& autoSuppressed) const = 0;
    virtual AssemblyPtr applyExploded(const kernel::Kernel& k, const doc::Element& asmEl, const AssemblyState& final,
                                      const AssemblyState& solved, bool autoComputed, const std::vector<std::string>& autoSuppressed) const = 0;
    virtual std::string mateUnitOf(const AssemblyState& st, const std::string& path, const std::set<std::string>* rigid) const = 0;
    virtual std::optional<double> flexMeasure(const kernel::Kernel& k, const AssemblyState& st, const std::string& a,
                                              const std::string& b, const std::string& kind) const;
};

CONSTRUE_REGEN_API void setAssemblySolver(std::shared_ptr<const AssemblySolver> solver);

}
