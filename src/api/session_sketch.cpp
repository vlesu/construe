// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/session_state.h"
#include <cmath>
#include "sketch/spline_edit.h"
#include <numbers>
#include "regen/tables.h"
#include "base_json/json.h"
#include <Eigen/Eigenvalues>

#include "sketch/trim.h"

#include "api/errors.h"
#include "api/feature_commands.h"
#include "api/sketch_core.h"
#include "api/sections.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "regen/assembly_model.h"
#include "regen_assembly/assembly_solve.h"
#include "font/font.h"
#include "sketch/curves.h"
#include "sketch/corner_fillet.h"
#include "sketch/transfer.h"

#include "base_ids/ids.h"
#include "base_util/strings.h"
#include "base_util/number_format.h"
#include "doc/schema.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <regex>
#include <set>
#include <sstream>

namespace construe::api {

Status SessionState::enterSketch(const std::string& featureId) {
    if (auto s = checkNoDrag(); !s) return s;
    doc::FeaturePtr f = doc().active().find(featureId);
    if (!f) return notFound(featureId);
    if (!f->sketchData()) return Error("API_NOT_SKETCH").with("id", featureId);
    ctx_ = featureId;
    openSketch_.reset();
    sketchEntry_ = *f;
    return okStatus();
}

Status SessionState::exitSketch() {
    if (auto s = checkNoDrag(); !s) return s;
    if (!ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    ctx_.reset();
    openSketch_.reset();
    sketchEntry_.reset();
    return okStatus();
}

Status SessionState::sketchCancel() {
    if (auto s = checkNoDrag(); !s) return s;
    if (!ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    doc::FeaturePtr f = doc().active().find(*ctx_);
    if (f && sketchEntry_ && sketchEntry_->id() == *ctx_ && sketchEntry_->sketchData() && f->sketchData() &&
        doc::featureToJsonValue(*f) != doc::featureToJsonValue(*sketchEntry_)) {
        auto r = sketchcore::withSketch(doc(), *ctx_, *sketchEntry_->sketchData());
        if (!r) return r.error();
        if (auto s = commit(std::move(*r), "undo.sketchCancel", {*ctx_}, *ctx_); !s) return s;
    }
    return exitSketch();
}

bool SessionState::sketchChanged() const {
    if (!ctx_ || !sketchEntry_ || sketchEntry_->id() != *ctx_) return false;
    doc::FeaturePtr f = doc().active().find(*ctx_);
    return f && doc::featureToJsonValue(*f) != doc::featureToJsonValue(*sketchEntry_);
}

Status SessionState::sketchDragBegin(const std::string& entityId, const Point2& grabPoint) {
    if (!ctx_) return apiError("API_NO_SKETCH_CONTEXT");
    if (auto s = checkNoDrag(); !s) return s;
    const auto* sd = doc().active().find(*ctx_)->sketchData();
    if (entityId != "origin" && !sd->findEntity(entityId)) return notFound(entityId);
    auto st = sketchState(*ctx_);
    if (!st) return st.error();
    auto plan = sketch::dragBegin(*sd, st->result.state, entityId, grabPoint);
    if (!plan) return plan.error();
    sketch::SketchData data = *sd;
    data.projections = st->projections;
    drag_ = Drag{std::move(data), *plan, st->result.state, st->result.reference};
    return okStatus();
}

Result<SketchState> SessionState::sketchDragUpdate(const Point2& targetPoint) {
    if (!drag_) return apiError("API_NO_DRAG");
    const doc::Document& d = doc();
    const auto* sd = d.active().find(*ctx_)->sketchData();
    const int idx = d.active().indexOf(*ctx_);
    const auto values = regen::dimensionValues(*sd, sketchVariables(d, *ctx_), regen::documentUnits(d),
                                               "/elements/" + std::to_string(d.activeIndex()) + "/features/" + std::to_string(idx));
    const sketch::SketchDragResult r = sketch::drag(drag_->data, values, drag_->state, drag_->plan, targetPoint);
    if (r.status != sketch::SketchDragResult::Status::Failed) {
        drag_->state = r.state;
        drag_->reference = r.reference;
    }
    auto st = sketchState(*ctx_);
    if (!st) return st.error();
    SketchState out = *st;
    const auto fixedBases = out.result.state.points;
    out.result.state = drag_->state;
    for (const auto& [id, src] : out.weakBases)
        if (const auto p = fixedBases.find(id); p != fixedBases.end()) out.result.state.points[id] = p->second;
    out.result.reference = drag_->reference;
    sketch::SketchData measured = drag_->data;
    sketchcore::addWeakBaseEntities(measured, out);
    for (const auto& [id, v] : sketch::measureWeak(measured, out.result.state, out.weak)) out.result.reference[id] = v;
    out.result.profiles = sketch::regions(drag_->data, drag_->state);
    return out;
}

Status SessionState::sketchDragEnd(bool commitDrag) {
    if (!drag_) return apiError("API_NO_DRAG");
    Drag dr = *drag_;
    drag_.reset();
    if (!commitDrag) return okStatus();
    doc::Document nd = doc();
    doc::Feature nf = *nd.active().find(*ctx_);
    nf.data() = sketch::applySolution(*nf.sketchData(), dr.state);
    return commit(replaceFeature(nd, nf), "undo.sketchDragEnd", {*ctx_}, *ctx_);
}

}
