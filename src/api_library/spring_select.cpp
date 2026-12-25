// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_library/parts.h"

#include "api/core.h"
#include "api/errors.h"
#include "api/theme_host.h"
#include "api_features/elastic_json.h"
#include "api_features/features.h"
#include "doc/model.h"
#include "doc/types.h"
#include "elastic/elastic.h"
#include "library/catalog.h"
#include "library/package.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace construe::api_library {

namespace {

double cellNumber(const std::string& cell) {
    char* end = nullptr;
    const double v = std::strtod(cell.c_str(), &end);
    return end == cell.c_str() ? std::nan("") : v;
}

std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.10g", v);
    return buf;
}

std::vector<elastic::Row> springRows(const library::Catalog& cat, elastic::Kind kind) {
    std::vector<elastic::Row> out;
    for (const auto& item : cat.items) {
        if (!item.shadowedBy.empty()) continue;
        const library::Package& pk = item.package;
        const doc::Document& t = *pk.templateDoc;
        const int ei = t.elementIndex(pk.element);
        if (ei < 0) continue;
        const auto& el = t.elements()[size_t(ei)];
        if (!el.elastic() || !el.elastic()->is_object()) continue;
        const Json& e = *el.elastic();
        const auto k = elastic::kindOf(e.value("kind", std::string()));
        if (!k || *k != kind) continue;
        const auto& sz = pk.sizes;
        auto col = [&](const char* name) { return sz.column(name); };
        if (kind == elastic::Kind::Compression && (col("d1") >= 0 || col("c1") < 0 || col("s3") < 0 || col("D1") < 0 || col("F3") < 0)) continue;
        if (kind == elastic::Kind::Disc && (col("D2") < 0 || col("l0") < 0 || col("t") < 0)) continue;
        for (const auto& r : sz.rows) {
            auto v = [&](const char* name) { return cellNumber(r.values[size_t(col(name))]); };
            elastic::Row row;
            row.package = pk.description.id;
            row.row = r.name;
            row.springClass = e.value("springClass", 1);
            row.grade = e.value("grade", 1);
            row.D1 = v("D1"), row.F3 = v("F3"), row.s3 = v("s3");
            if (kind == elastic::Kind::Compression) row.d = v("d"), row.c1 = v("c1");
            else row.D2 = v("D2"), row.t = v("t"), row.H0 = v("l0");
            out.push_back(row);
        }
    }
    return out;
}

}

Result<Json> Parts::selectSpring(const Json& requirement) const {
    auto r = api_features::requirementOf(requirement);
    if (!r) return r.error();
    std::vector<elastic::Row> rows;
    if (r->kind == elastic::Kind::Compression || r->kind == elastic::Kind::Disc) rows = springRows(*ThemeHost(*s_).libraryCatalog(), r->kind);
    const elastic::Selection sel = elastic::select(*r, rows);
    Json variants = Json::array();
    for (const auto& v : sel.variants) variants.push_back(api_features::variantJson(v));
    return Json{{"variants", variants}, {"reason", sel.reason}};
}

Result<Json> Parts::insertSpring(const Json& variant, const std::optional<std::array<double, 3>>& position) {
    auto v = api_features::variantOf(variant);
    if (!v) return v.error();
    Json out;
    const Status s = api::core(*s_).runInUndoGroup("undo.insertSpring", [&]() -> Status {
        if (v->package.empty()) {
            auto made = api_features::of(*s_).createSpringPart(variant, position);
            if (!made) return made.error();
            out = *made;
            return okStatus();
        }
        auto inst = insertLibraryPart(v->package, v->row, position);
        if (!inst) return inst.error();
        out = Json{{"instance", *inst}};
        if (v->params.kind != elastic::Kind::Compression || !(v->params.n > 0)) return okStatus();
        doc::Document nd = *ThemeHost(*s_).document();
        for (auto& in : nd.active().instances()) {
            if (in.id() != *inst) continue;
            const doc::LibraryPart* lp = nd.libraryPart(doc::libraryRefId(in.refFile()));
            if (!lp || !lp->document) return okStatus();
            for (const auto& var : lp->document->variables())
                if (var.name == "n") in.overrides().push_back({var.id, num(v->params.n)});
        }
        return ThemeHost(*s_).commit(std::move(nd), "undo.insertSpring");
    });
    if (!s) return s.error();
    return out;
}

}
