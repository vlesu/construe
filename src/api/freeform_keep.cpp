// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/freeform_keep.h"

#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_json/json.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "sketch/data.h"

#include <set>

namespace construe::api {

namespace {

bool targetExists(const doc::Element& el, const Json& t) {
    if (!t.is_object()) return true;
    auto pointIn = [&](const std::string& sketch, const std::string& ent) {
        const auto f = el.find(sketch);
        if (!f || !f->sketchData()) return false;
        for (const auto& e : f->sketchData()->entities) {
            if (e.id == ent || e.p1 == ent || e.p2 == ent || e.center == ent || e.start == ent || e.end == ent) return true;
            for (const auto& p : e.poles)
                if (p == ent) return true;
        }
        return false;
    };
    for (const char* k : {"sketchPoint", "sketchCurve"})
        if (t.contains(k) && t[k].is_object())
            return pointIn(t[k].value("sketch", std::string()), t[k].value("entity", std::string()));
    if (t.contains("cageNode") && t["cageNode"].is_object()) return el.find(t["cageNode"].value("feature", std::string())) != nullptr;
    for (const char* k : {"feature", "csys"})
        if (t.contains(k) && t[k].is_string()) return el.find(t[k].get<std::string>()) != nullptr;
    return true;
}

}

void keepFreeformNodes(doc::Document& nd, const doc::Document& before, const PartResultPtr& result) {
    if (!result) return;
    doc::Element& el = nd.active();
    const int bi = before.elementIndex(el.id());
    if (bi < 0) return;
    const doc::Element& old = before.elements()[size_t(bi)];
    for (auto& fp : el.features()) {
        if (fp->type() != doc::FeatureType::Freeform || !fp->pattern()) continue;
        const Json& def = fp->pattern()->def();
        if (!def.contains("bindings") || !def["bindings"].is_array()) continue;
        bool lost = false;
        for (const auto& b : def["bindings"]) {
            const Json t = b.value("target", Json());
            lost = lost || (targetExists(old, t) && !targetExists(el, t));
        }
        if (!lost) continue;
        const auto a = result->after.find(fp->id());
        if (a == result->after.end() || !a->second) continue;
        const auto e = a->second->freeforms.find(fp->id());
        if (e == a->second->freeforms.end()) continue;
        auto nf = std::make_shared<doc::Feature>(*fp);
        Json& nodes = std::get<doc::PatternData>(nf->data()).def()["nodes"];
        for (const auto& [n, p] : e->second.nodes)
            if (nodes.contains(n)) nodes[n] = {p.x(), p.y(), p.z()};
        fp = nf;
    }
}

}
