// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/model.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "regen/assembly_model.h"
#include "regen/assembly_solver.h"
#include "regen_assembly/regen_assembly_export.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::regen {

CONSTRUE_REGEN_ASSEMBLY_API std::pair<Vec3, Vec3> orthoPair(const Vec3& n);

CONSTRUE_REGEN_ASSEMBLY_API MatePrimitive movedPrimitive(const MatePrimitive& p, const Motion3& m);

CONSTRUE_REGEN_ASSEMBLY_API void solveMates(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                AssemblyState& st, const std::optional<std::pair<std::string, Motion3>>& drag = std::nullopt,
                std::map<std::string, double>* residuals = nullptr, const MateSolveOptions& opts = {});

CONSTRUE_REGEN_ASSEMBLY_API doc::Element explodedMateElement(const doc::Element& asmEl);

CONSTRUE_REGEN_ASSEMBLY_API std::optional<int> mateFace(const kernel::Kernel& k, const PartState& st, const std::string& name);

CONSTRUE_REGEN_ASSEMBLY_API std::optional<MatePrimitive> partPrimitive(const kernel::Kernel& k, const PartState& st, const std::string& name);

CONSTRUE_REGEN_ASSEMBLY_API std::optional<std::pair<std::string, MatePrimitive>> matePrimitive(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref);

CONSTRUE_REGEN_ASSEMBLY_API bool mateRefHasMode(const std::string& type, const MatePrimitive& prim);
CONSTRUE_REGEN_ASSEMBLY_API bool mateReadingSupported(const std::string& type, const MatePrimitive& a, const std::string& modeA,
                                                      const MatePrimitive& b, const std::string& modeB);

CONSTRUE_REGEN_ASSEMBLY_API std::optional<std::array<double, 7>> mateRelative(const kernel::Kernel& k, const AssemblyState& st, const std::string& refA,
                                                  const std::string& refB);

CONSTRUE_REGEN_ASSEMBLY_API std::optional<std::array<double, 2>> mateScrewAngles(const kernel::Kernel& k, const AssemblyState& st, const std::string& refA, const std::string& refB);
CONSTRUE_REGEN_ASSEMBLY_API std::optional<std::array<double, 2>> mateGearAngles(const kernel::Kernel& k, const AssemblyState& st, const std::string& refA, const std::string& refB);
CONSTRUE_REGEN_ASSEMBLY_API std::optional<std::array<double, 2>> mateGearPairAngles(const kernel::Kernel& k, const AssemblyState& st, const doc::Mate& m);
CONSTRUE_REGEN_ASSEMBLY_API std::optional<std::array<double, 2>> mateGearMeshAngles(const kernel::Kernel& k, const AssemblyState& st, const doc::Mate& m);

using MateRefModes = std::array<std::string, 2>;

extern CONSTRUE_REGEN_ASSEMBLY_API const MateRefModes MATE_AXIS_MODES;

struct MateOptions {
    bool nonParallel = false;
    bool pointContact = false;
};

struct MateOptionsOffered {
    bool nonParallel = false;
    bool contact = false;
};

CONSTRUE_REGEN_ASSEMBLY_API std::array<std::string, 2> mateSidePair(const std::string& type, const std::vector<std::string>& refs);

enum class MateSideKind { None, Turn, Side };

CONSTRUE_REGEN_ASSEMBLY_API MateRefModes mateDefaultRefModes(const kernel::Kernel& k, const AssemblyState& st, const std::string& type, const std::array<std::string, 2>& refs);

CONSTRUE_REGEN_ASSEMBLY_API bool mateHasSide(const kernel::Kernel& k, const AssemblyState& st, const std::string& type, const std::array<std::string, 2>& refs,
                 const MateRefModes& modes = MATE_AXIS_MODES, const MateOptions& o = {});

CONSTRUE_REGEN_ASSEMBLY_API MateSideKind mateSideKind(const kernel::Kernel& k, const AssemblyState& st, const std::string& type, const std::array<std::string, 2>& refs,
                          const MateRefModes& modes = MATE_AXIS_MODES, const MateOptions& o = {});

CONSTRUE_REGEN_ASSEMBLY_API bool mateSideInsideOutside(const kernel::Kernel& k, const AssemblyState& st, const std::string& type, const std::array<std::string, 2>& refs,
                           const MateRefModes& modes = MATE_AXIS_MODES, const MateOptions& o = {});

CONSTRUE_REGEN_ASSEMBLY_API std::optional<int> mateCurrentSide(const kernel::Kernel& k, const AssemblyState& st, const std::string& type, const std::array<std::string, 2>& refs,
                                   const MateRefModes& modes = MATE_AXIS_MODES, const MateOptions& o = {});

CONSTRUE_REGEN_ASSEMBLY_API MateOptionsOffered mateOptionsOffered(const kernel::Kernel& k, const AssemblyState& st, const std::string& type,
                                      const std::array<std::string, 2>& refs, const MateRefModes& modes = MATE_AXIS_MODES);

CONSTRUE_REGEN_ASSEMBLY_API std::optional<double> mateCurrentValue(const kernel::Kernel& k, const AssemblyState& st, const std::string& type,
                                       const std::array<std::string, 2>& refs, const MateRefModes& modes = MATE_AXIS_MODES,
                                       const MateOptions& o = {});

CONSTRUE_REGEN_ASSEMBLY_API std::optional<std::pair<std::string, Motion3>> mateTurn(const kernel::Kernel& k, const AssemblyState& st, const std::string& type,
                                                        const std::array<std::string, 2>& refs, const MateRefModes& modes = MATE_AXIS_MODES,
                                                        const MateOptions& o = {});

CONSTRUE_REGEN_ASSEMBLY_API bool mateCoincidenceImpossible(const kernel::Kernel& k, const AssemblyState& st, const std::array<std::string, 2>& refs);

CONSTRUE_REGEN_ASSEMBLY_API std::optional<double> mateConcentricAngle(const kernel::Kernel& k, const AssemblyState& st, const std::array<std::string, 2>& refs);

CONSTRUE_REGEN_ASSEMBLY_API std::string mateAngleBranch(const kernel::Kernel& k, const AssemblyState& st, const std::array<std::string, 2>& refs, double theta);

CONSTRUE_REGEN_ASSEMBLY_API std::optional<std::string> mateRefUnit(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref);

CONSTRUE_REGEN_ASSEMBLY_API std::string mateUnitOf(const AssemblyState& st, const std::string& path, const std::set<std::string>* rigid = nullptr);

CONSTRUE_REGEN_ASSEMBLY_API std::optional<MatePrimitive> worldMatePrimitive(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref);
CONSTRUE_REGEN_ASSEMBLY_API std::optional<double> flexMeasure(const kernel::Kernel& k, const AssemblyState& st, const std::string& a,
                                                              const std::string& b, const std::string& kind);

CONSTRUE_REGEN_ASSEMBLY_API std::set<std::string> patternStillBodies(const doc::Element& asmEl, const AssemblyState& st);

CONSTRUE_REGEN_ASSEMBLY_API bool solvePreviewMates(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                       const expr::DocumentUnits& units, AssemblyState& st,
                       const std::optional<std::pair<std::string, Motion3>>& drag, const MateSolveOptions& opts);

using PatternPartLookup = std::function<std::pair<const doc::Document*, const doc::Element*>(const std::string& instancePath)>;

CONSTRUE_REGEN_ASSEMBLY_API int patternChildCount(const doc::Element& asmEl, const doc::InstancePattern& p, const expr::VariableTable& vars,
                      const expr::DocumentUnits& units, const PatternPartLookup& part);

CONSTRUE_REGEN_ASSEMBLY_API std::string patternRootSource(const doc::Element& asmEl, const std::string& source);

CONSTRUE_REGEN_ASSEMBLY_API bool isLibraryFastener(const InstanceEntry& e);

CONSTRUE_REGEN_ASSEMBLY_API void installAssemblySolver();

}
