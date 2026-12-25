// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "regen/assembly_model.h"
#include "regen_assembly/assembly_solve.h"
#include "regen_assembly/mates.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::regen {

inline constexpr double EXPLODE_GAP = 0.2;
inline constexpr double EXPLODE_SCALE = 1.0;
inline constexpr double EXPLODE_RESIDUAL_TOL = 1e-6;
inline constexpr double EXPLODE_FASTENER_GAP = 2.0;
inline constexpr double EXPLODE_FASTENER_TOL = 0.01;
inline constexpr const char* EXPLODE_FASTENER_KINDS[] = {"bolt", "screw", "nut", "washer", "stud"};

void evaluateInstancePatterns(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                              const expr::DocumentUnits& units, AssemblyState& st, const AssemblyState* reuse = nullptr);
void solveMatesOnPatternChildren(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                 const expr::DocumentUnits& units, AssemblyState& st, const MateSolveOptions& base = {},
                                 const std::optional<std::pair<std::string, Motion3>>& drag = std::nullopt);
bool matesOnPatternChildren(const doc::Element& asmEl);

struct ExplodedStart {
    std::map<std::string, Motion3> placements;
    std::vector<std::string> suppressedMates;
};
ExplodedStart autoExplode(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                          const expr::DocumentUnits& units, const AssemblyState& st);

struct ExplodedFastener {
    std::string path;
    std::string attached;
    Vec3 shift = Vec3::Zero();
};
std::vector<ExplodedFastener> explodedFasteners(const kernel::Kernel& k, const AssemblyState& st, const doc::Element* asmEl);

void moveTopInstances(AssemblyState& st, const std::map<std::string, Motion3>& X);

AssemblyState explodedSolve(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                            const expr::DocumentUnits& units, const AssemblyState& st, bool& autoComputed,
                            std::vector<std::string>& autoSuppressed);

AssemblyPtr applyExploded(const kernel::Kernel& k, const doc::Element& asmEl, const AssemblyState& final, const AssemblyState& solved,
                          bool autoComputed, const std::vector<std::string>& autoSuppressed);

}
