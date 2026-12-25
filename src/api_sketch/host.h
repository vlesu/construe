// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/core.h"
#include "api/theme_host.h"
#include "api_sketch/sketch_types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "regen/part_model.h"
#include "sketch/data.h"
#include "sketch/trim.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::api_sketch {

using namespace construe::api;

struct ExpressionCheck {
    double value = 0;
    double valueInDocUnits = 0;
    expr::Dim dim;
};

class SketchHost {
public:
    explicit SketchHost(Session& s);

    std::optional<std::string> ctx_;
    const kernel::Kernel& k_;

    const doc::Document& doc() const;
    Status checkNoDrag() const;
    Status commit(doc::Document nd, const std::string& labelKey, std::vector<std::string> touchedSketches = {},
                  const std::string& subject = {}, bool changed = false, const std::string& labelName = {});
    PartResultPtr regenResult() const;
    Result<SketchState> sketchState(const std::string& featureId) const;
    std::string selfPath() const;
    template <typename T>
    Result<T> inGroup(const std::string& labelKey, const std::function<Result<T>()>& steps) {
        std::optional<Result<T>> out;
        Status s = core(session_).runInUndoGroup(labelKey, [&]() -> Status {
            out.emplace(steps());
            return out->ok() ? okStatus() : Status(out->error());
        });
        if (!out) return s.error();
        return std::move(*out);
    }
    static void setDragState(Session& s, std::optional<sketch::SolvedState> state);

    Result<std::string> createSketch(const Json& plane, const std::vector<Json>& aux = {});
    Result<std::map<std::string, std::string>> sketchAdd(const Json& items);
    Result<SketchState> sketchAddPreview(const Json& items) const;
    Status sketchUpdate(const Json& changes);
    Status sketchDelete(const std::vector<std::string>& ids);
    Result<std::vector<Point2>> sketchPointMotions(const std::string& pointId) const;
    Status applyDimensionNames(doc::Document& nd, const std::string& sketchId, const sketch::SketchData& before,
                               const sketch::SketchData& after) const;
    Result<std::vector<std::string>> fullyDefineWith(const FullyDefineLayout& layout,
                                                     const std::function<std::string(double, bool)>& valueText,
                                                     bool splines = true);
    void restoreYielded(const doc::Document& d, const doc::Feature& f, const sketch::SketchData& old,
                        sketch::SketchData& sd) const;
    Status setSketchGridStep(double stepMm);
    Result<std::string> placeFacePoint(const std::optional<std::string>& sketch, const std::string& faceRef,
                                       const std::array<double, 3>& at);
    expr::VariableTable sketchVariables(const doc::Document& d, const std::string& featureId) const;
    Result<Plane> sketchFrame(const doc::Feature& f) const;
    regen::StatePtr sketchBeforeState(int idx) const;
    std::optional<sketch::SketchData> withProjections(const doc::Document& d, const doc::Feature& f) const;
    std::optional<sketch::SketchData> withProjections(const doc::Document& d, const doc::Feature& f,
                                                      sketch::SketchData sd) const;
    std::map<std::string, std::string> addWeakBases(const doc::Document& d, const doc::Feature& f, sketch::SketchData& sd,
                                                    sketch::SolvedState& st) const;
    bool refreshFormulas(const doc::Document& d, const doc::Feature& f, sketch::SketchData& sd, const expr::VariableTable& vars,
                         std::function<std::string()> newId, std::function<bool(const std::string&)> issued = nullptr) const;
    Result<std::vector<std::optional<sketch::Projection>>> projectionPreview(const std::string& sketchId,
                                                                             const std::vector<std::string>& sources) const;
    Result<std::vector<std::string>> sketchEdgeContour(const std::string& sketchId, const std::string& edge) const;
    Result<std::vector<std::string>> sketchFaceEdges(const std::string& sketchId, const std::string& face) const;
    Result<std::shared_ptr<const std::vector<regen::BodyTarget>>> sketchBodyTargets(const std::string& sketchId) const;
    Result<RegionMesh> regionMesh(const std::string& sketchFeatureId, const std::string& regionId, double chordTol) const;
    Result<sketch::TrimPlan> sketchTrimPreview(const std::string& curve, const Point2& pick) const;
    Result<ExpressionCheck> checkExpression(const std::string& text, std::optional<expr::Dim> expected) const;
    expr::DocumentUnits units() const;

private:
    Session& session_;
    ThemeHost host_;
    mutable std::vector<std::shared_ptr<const doc::Document>> held_;
};

}
