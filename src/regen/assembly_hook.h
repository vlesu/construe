// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/assembly_solver.h"

namespace construe::regen::assembly_hook {

void solveMates(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                AssemblyState& st, const std::optional<std::pair<std::string, Motion3>>& drag = std::nullopt,
                std::map<std::string, double>* residuals = nullptr, const MateSolveOptions& opts = {});
void solveMatesOnPatternChildren(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                 const expr::DocumentUnits& units, AssemblyState& st, const MateSolveOptions& base = {},
                                 const std::optional<std::pair<std::string, Motion3>>& drag = std::nullopt);
void evaluateInstancePatterns(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                              const expr::DocumentUnits& units, AssemblyState& st, const AssemblyState* reuse = nullptr);
AssemblyState explodedSolve(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                            const expr::DocumentUnits& units, const AssemblyState& st, bool& autoComputed,
                            std::vector<std::string>& autoSuppressed);
AssemblyPtr applyExploded(const kernel::Kernel& k, const doc::Element& asmEl, const AssemblyState& final, const AssemblyState& solved,
                          bool autoComputed, const std::vector<std::string>& autoSuppressed);
std::string mateUnitOf(const AssemblyState& st, const std::string& path, const std::set<std::string>* rigid = nullptr);
std::optional<double> flexMeasure(const kernel::Kernel& k, const AssemblyState& st, const std::string& a, const std::string& b,
                                  const std::string& kind);

}
