// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/errors.h"
#include "api/model_lookup.h"
#include "api/session_state.h"
#include "api/session_models.h"

#include "base_util/thread.h"
#include "drawing_views/render.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "kernel/operation_params.h"
#include "base_geom/approx.h"
#include "base_error/cancel.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/profile.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/public_constants.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "base_json/json.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "regen/frame_profile.h"
#include "regen/connections.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "sketch/formula_curve.h"
#include "solutions/solutions.h"
#include "sketch/sketch.h"
#include "kernel/kernel_fwd.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <thread>

namespace construe::api {

Result<regen::StatePtr> SessionState::viewModelStateNow(const std::string& file, const std::string& element, bool exploded) const {
    const doc::Document* D = &doc();
    std::string path = selfPath();
    if (!file.empty()) {
        const std::string abs = regen::linkPath(regen::parentDir(selfPath()), file);
        D = linkedDocument(&links_, abs);
        if (!D) return Error("ASM_FILE_NOT_FOUND").with("path", file);
        path = abs;
    }
    const int ei = D->elementIndex(element);
    if (ei < 0) {
        Error e("DRAWING_VIEW_MODEL_NOT_FOUND");
        e.with("element", element);
        if (!file.empty()) e.with("file", file);
        return e;
    }
    const doc::Element& el = D->elements()[size_t(ei)];
    if (el.isDrawing() || el.isSpecification()) return Error("DRAWING_VIEW_MODEL_INVALID").with("element", element);
    doc::Document pd = *D;
    pd.activeElement() = el.id();
    if (el.isAssembly()) {
        auto& views = pd.active().explodedViews();
        if (exploded && views.empty()) views.emplace_back();
        for (size_t i = 0; i < views.size(); ++i) views[i].active() = exploded && i == 0;
    }
    regen::Rebuild rg(k_);
    auto r = rg.regenerate(pd, revision_, nullptr, false, &links_, path);
    if (!r || !r->final) return regen::StatePtr();
    if (exploded && r->assembly) {
        auto st = std::make_shared<regen::PartState>(*r->final);
        st->bodies.clear();
        st->names = decltype(st->names){};
        for (const auto& e : r->assembly->instances) {
            if (!e.state || e.suppressed || e.hidden || e.error) continue;
            regen::appendInstanceState(k_, *st, e.path, *e.state, e.world);
        }
        return regen::StatePtr(st);
    }
    return r->final;
}

}
