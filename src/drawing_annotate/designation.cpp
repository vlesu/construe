// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/designation.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/connections.h"

namespace construe::drawing {

std::optional<std::string> effectiveDesignation(const doc::Document& X, const doc::Element& E, const expr::VariableTable* vars) {
    if (!E.designation()) return std::nullopt;
    if (E.designation()->find('{') == std::string::npos) return *E.designation();
    if (vars) return expr::substitute(*E.designation(), *vars, regen::documentUnits(X));
    return expr::substitute(*E.designation(), regen::documentVariables(X), regen::documentUnits(X));
}

std::string drawingModelId(const doc::Element& drawing) {
    if (drawing.sheets().empty()) return {};
    for (const auto& v : drawing.sheets().front().views()) {
        if (v.kind() != "base" || v.refElement().empty()) continue;
        return v.refFile().empty() ? v.refElement() : std::string();
    }
    return {};
}

DrawingModelRef drawingModelRef(const doc::Element& drawing) {
    if (drawing.sheets().empty()) return {};
    for (const auto& v : drawing.sheets().front().views())
        if (v.kind() == "base" && !v.refElement().empty()) return {v.refFile(), v.refElement()};
    return {};
}

const doc::Element* drawingModelOf(const doc::Document& d, const doc::Element& drawing) {
    const std::string id = drawingModelId(drawing);
    if (id.empty()) return nullptr;
    const int i = d.elementIndex(id);
    return i >= 0 ? &d.elements()[size_t(i)] : nullptr;
}

std::optional<std::string> documentDesignation(const doc::Document& d, const doc::Element& el, const doc::Element* model,
                                               const std::string& suffix, const doc::Document* modelDoc) {
    if (auto own = effectiveDesignation(d, el)) return own;
    if (model)
        if (auto m = effectiveDesignation(modelDoc ? *modelDoc : d, *model)) return *m + suffix;
    return std::nullopt;
}

std::string contract::exportFileStem(const doc::Document& d, const doc::Element& el) {
    const auto des = effectiveDesignation(d, el);
    return des ? *des + " " + el.name() : el.name();
}

}
