// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "appearance/look.h"
#include "base_geom/approx.h"
#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/regen_export.h"
#include "regen/results.h"
#include "sketch/formula_curve.h"
#include "sketch/sketch.h"

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

CONSTRUE_REGEN_API expr::DocumentUnits documentUnits(const doc::Document& d);

CONSTRUE_REGEN_API expr::VariableTable documentVariables(const doc::Document& d, const LinkMap* links = nullptr, const std::string& selfPath = {});

CONSTRUE_REGEN_API std::map<std::string, std::string> instanceQualifiers(const doc::Document& d);

CONSTRUE_REGEN_API const doc::Document* instanceTarget(const doc::Document& d, const doc::Instance& in, const LinkMap* links, const std::string& selfPath,
                                    std::string* file = nullptr);

CONSTRUE_REGEN_API expr::VariableTable instanceVariableTable(const expr::VariableTable& docTable, const std::string& qualifier, const doc::Document& target,
                                          bool sameFile);

CONSTRUE_REGEN_API sketch::Values dimensionValues(const sketch::SketchData& s, const expr::VariableTable& vars,
                               const expr::DocumentUnits& units, const std::string& featurePath);

struct DimensionEvaluation {
    sketch::Values values;
    std::vector<expr::VariableEntry> named;
};

CONSTRUE_REGEN_API DimensionEvaluation evaluateDimensions(const sketch::SketchData& s, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                                       const std::string& featurePath);

CONSTRUE_REGEN_API std::vector<Error> appendDimensionNames(expr::VariableTable& table, const std::vector<expr::VariableEntry>& names);

CONSTRUE_REGEN_API expr::VariableTable variablesBefore(const doc::Document& d, const std::string& featureId, const expr::VariableTable& docVars,
                                    const PartResult* last);

struct ProjectionResult {
    std::map<std::string, sketch::Projection> projections;
    std::vector<Message> messages;
};

CONSTRUE_REGEN_API ProjectionResult resolveProjections(const sketch::SketchData& s, const Plane& frame, const PartState& state,
                                    const kernel::Kernel& k);

CONSTRUE_REGEN_API sketch::FormulaContext formulaContext(const PartState& state, const Plane& frame, const expr::VariableTable& vars,
                                      const expr::DocumentUnits& units);

CONSTRUE_REGEN_API std::vector<BodyTarget> bodyTargets(const Plane& frame, const PartState& state, const kernel::Kernel& k);

CONSTRUE_REGEN_API std::vector<BodyTarget> inPlaneEdgeTargets(const Plane& frame, const PartState& state, const kernel::Kernel& k);

CONSTRUE_REGEN_API std::vector<BodyTarget> inPlaneVertexTargets(const Plane& frame, const PartState& state, const kernel::Kernel& k);

CONSTRUE_REGEN_API Result<Plane> sketchPlaneOnFace(const std::string& face, const PartState& state, const kernel::Kernel& k,
                                std::vector<Message>& warnings);

struct RefPreview {
    std::optional<Plane> plane;
    std::optional<RefAxis> axis;
    std::optional<Point3> point;
    std::vector<Message> messages;
};

CONSTRUE_REGEN_API RefPreview previewReference(const kernel::Kernel& k, const doc::Document& d, const PartState& in, const Json& def,
                            const expr::VariableTable& vars);

CONSTRUE_REGEN_API std::vector<std::string> visibleSketchIds(const doc::Element& el);

CONSTRUE_REGEN_API std::vector<AssemblyDatum> nestedDatumsWorld(const AssemblyState& st);

CONSTRUE_REGEN_API std::optional<Plane> planeFromFrame(const std::array<double, 9>& f);

CONSTRUE_REGEN_API Plane csysPlane(const Plane& cs, const std::string& which);

CONSTRUE_REGEN_API bool surfaceClosesVolume(const approx::Surface3& s);

CONSTRUE_REGEN_API std::vector<std::string> contextRefs(const doc::Element& el);

CONSTRUE_REGEN_API std::vector<std::string> usedContextPaths(const doc::Element& el);

CONSTRUE_REGEN_API bool contextDependsOn(const doc::Document& d, const std::string& from, const std::string& target);

CONSTRUE_REGEN_API void appendInstanceState(const kernel::Kernel& k, PartState& v, const std::string& path, const PartState& part, const Motion3& M,
                         const std::map<std::string, kernel::Shape>* reuse = nullptr);

CONSTRUE_REGEN_API bool ownedByAssembly(const doc::Feature& f, const std::string& assemblyId, bool sameDocument, const std::string& partFile,
                     const std::string& assemblyFile);

CONSTRUE_REGEN_API std::string libraryCopyElement(const doc::LibraryPart& lp);

CONSTRUE_REGEN_API std::shared_ptr<const PartState> mirroredState(const kernel::Kernel& k, const PartState& src, int axis, double c, const std::string& patternId);

struct InstanceLook {
    std::optional<appearance::Appearance> appearance;
    const doc::Document* doc = nullptr;
};

CONSTRUE_REGEN_API InstanceLook instanceLook(const doc::Document& d, const AssemblyState& a, const LinkMap* links, const InstanceEntry& e);

CONSTRUE_REGEN_API const doc::Element* entryPart(const doc::Document& d, const LinkMap* links, const InstanceEntry& e, const doc::Document** partDoc);

CONSTRUE_REGEN_API std::shared_ptr<const appearance::Looks> partLooks(const doc::Document& d, const doc::Element& el, const PartState& st);

CONSTRUE_REGEN_API void appendEntryLooks(appearance::Looks& out, const doc::Document& d, const AssemblyState& a, const LinkMap* links,
                      const InstanceEntry& e, const Motion3& world);

CONSTRUE_REGEN_API std::string looksKey(const appearance::Looks& l);

struct GearPair {
    double a = 0, aw = 0;
};
CONSTRUE_REGEN_API Result<GearPair> gearPair(const GearEntry& a, const GearEntry& b);

}
