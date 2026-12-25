// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cam/document.h"

#include "doc/document_io.h"
#include "doc/model.h"
#include "expr/expression.h"
#include "regen/part_queries.h"

namespace construe::cam {

Result<Machining> machiningOf(const doc::Document& d, const std::string& machiningId) {
    const int i = d.elementIndex(machiningId);
    if (i < 0 || !d.elements()[size_t(i)].isMachining() || !d.elements()[size_t(i)].machining())
        return Error("API_NOT_FOUND").with("id", machiningId);
    const expr::VariableTable vars = regen::documentVariables(d);
    const expr::DocumentUnits units = regen::documentUnits(d);
    return machiningFromJson(*d.elements()[size_t(i)].machining(), [&](const std::string& text) -> Result<double> {
        auto q = expr::evaluateField(text, expr::LENGTH, vars.env(), units);
        if (!q) return q.error();
        return q->value;
    });
}

std::vector<ThreadRef> threadRefs(const doc::Element& part) {
    std::vector<ThreadRef> out;
    for (const auto& f : part.features()) {
        if (!f || f->suppressed()) continue;
        const Json j = doc::featureToJsonValue(*f);
        if (j.value("type", std::string()) != "thread" || !j.contains("designation")) continue;
        out.push_back({j["designation"].get<std::string>(), j.value("face", std::string()), j.value("hand", std::string()) == "left"});
    }
    return out;
}

}
