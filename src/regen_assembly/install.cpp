// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/assembly_solve.h"
#include "regen_assembly/instance_patterns.h"
#include "regen_assembly/mates.h"

#include <memory>

namespace construe::regen {

namespace {

class Solver final : public AssemblySolver {
public:
    void solveMates(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                    AssemblyState& st, const std::optional<std::pair<std::string, Motion3>>& drag, std::map<std::string, double>* residuals,
                    const MateSolveOptions& opts) const override {
        regen::solveMates(k, asmEl, vars, units, st, drag, residuals, opts);
    }
    void solveMatesOnPatternChildren(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                     const expr::DocumentUnits& units, AssemblyState& st, const MateSolveOptions& base,
                                     const std::optional<std::pair<std::string, Motion3>>& drag) const override {
        regen::solveMatesOnPatternChildren(k, asmEl, vars, units, st, base, drag);
    }
    void evaluateInstancePatterns(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                  const expr::DocumentUnits& units, AssemblyState& st, const AssemblyState* reuse) const override {
        regen::evaluateInstancePatterns(k, asmEl, vars, units, st, reuse);
    }
    AssemblyState explodedSolve(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                const expr::DocumentUnits& units, const AssemblyState& st, bool& autoComputed,
                                std::vector<std::string>& autoSuppressed) const override {
        return regen::explodedSolve(k, asmEl, vars, units, st, autoComputed, autoSuppressed);
    }
    AssemblyPtr applyExploded(const kernel::Kernel& k, const doc::Element& asmEl, const AssemblyState& final, const AssemblyState& solved,
                              bool autoComputed, const std::vector<std::string>& autoSuppressed) const override {
        return regen::applyExploded(k, asmEl, final, solved, autoComputed, autoSuppressed);
    }
    std::string mateUnitOf(const AssemblyState& st, const std::string& path, const std::set<std::string>* rigid) const override {
        return regen::mateUnitOf(st, path, rigid);
    }
    std::optional<double> flexMeasure(const kernel::Kernel& k, const AssemblyState& st, const std::string& a, const std::string& b,
                                      const std::string& kind) const override {
        return regen::flexMeasure(k, st, a, b, kind);
    }
};

}

void installAssemblySolver() { setAssemblySolver(std::make_shared<const Solver>()); }

}
