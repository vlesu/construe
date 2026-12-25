// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/document_read.h"

#include "api/rename_refs.h"
#include "api/sketch_groups_internal.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"

#include <map>
#include <memory>
#include <set>

namespace construe::api {

std::vector<VariableRename> migrateReservedNames(doc::Document& d) {
    std::vector<VariableRename> renamed;
    std::set<std::string> names;
    for (const auto& v : d.variables()) names.insert(v.name);
    std::map<std::string, std::string> local;
    for (auto& v : d.variables()) {
        if (!expr::isReservedName9p(v.name)) continue;
        std::string to;
        for (int k = 1;; ++k) {
            to = v.name + "_" + std::to_string(k);
            if (!names.count(to)) break;
        }
        names.insert(to);
        local.emplace(v.name, to);
        renamed.push_back({v.name, to});
        v.name = to;
    }
    const auto quals = localQualifiers(d);
    const auto fn = [&](const std::string& n) -> std::optional<std::string> {
        if (auto it = local.find(n); it != local.end()) return it->second;
        const size_t dot = n.rfind('.');
        if (dot == std::string::npos) return std::nullopt;
        const std::string last = n.substr(dot + 1), q = n.substr(0, dot);
        if (!expr::isReservedName9p(last)) return std::nullopt;
        if (quals.count(q))
            if (auto it = local.find(last); it != local.end()) return q + "." + it->second;
        return q + "." + last + "_1";
    };
    doc::visitExpressions(d, [&](std::string& t, doc::ExprDim) { t = expr::renameReferencesLegacy(t, fn); });
    for (auto& el : d.elements())
        if (el.designation())
            for (const auto& [from, to] : local) el.designation() = expr::renameTemplateReference(*el.designation(), from, to);
    return renamed;
}

doc::Document migrateLoaded(doc::Document d, std::vector<VariableRename>* renamed) {
    d = migrateOffsetGroups(std::move(d));
    auto r = migrateReservedNames(d);
    if (renamed) *renamed = std::move(r);
    for (auto& lp : d.libraryParts()) {
        if (!lp.document) continue;
        bool changed = false;
        doc::Document nd = migrateOffsetGroups(*lp.document, &changed);
        if (!migrateReservedNames(nd).empty()) changed = true;
        if (changed) lp.document = std::make_shared<const doc::Document>(std::move(nd));
    }
    return d;
}

Result<doc::Document> readDocument(const std::string& path, std::vector<VariableRename>* renamed) {
    auto d = doc::readDocumentFile(path);
    if (!d) return d.error();
    return migrateLoaded(std::move(*d), renamed);
}

Result<doc::Document> readDocumentData(const Json& j, std::vector<VariableRename>* renamed) {
    auto d = doc::readDocumentJson(j);
    if (!d) return d.error();
    return migrateLoaded(std::move(*d), renamed);
}

}
