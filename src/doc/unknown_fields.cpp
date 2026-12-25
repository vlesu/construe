// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/unknown_fields.h"
#include "doc/schema_version.h"
#include "doc/document.h"

#include "doc/schema_ops.h"

#include <cmath>

namespace construe::doc {

namespace {

bool anyKeeps(const Json& tree, int depth = 0) {
    if (keepsUnknownFields(tree)) return true;
    if (depth > 8 || !tree.is_object() || !tree.contains("libraryParts") || !tree["libraryParts"].is_array()) return false;
    for (const auto& lp : tree["libraryParts"])
        if (lp.is_object() && lp.contains("document") && anyKeeps(lp["document"], depth + 1)) return true;
    return false;
}

Json* resolveAnchor(Json& tree, const std::vector<UnknownStep>& anchor) {
    Json* cur = &tree;
    for (const auto& step : anchor) {
        switch (step.kind) {
            case UnknownStep::Kind::Key:
                if (!cur->is_object() || !cur->contains(step.key)) return nullptr;
                cur = &(*cur)[step.key];
                break;
            case UnknownStep::Kind::Id: {
                if (!cur->is_array()) return nullptr;
                Json* found = nullptr;
                for (auto& item : *cur)
                    if (item.is_object() && item.contains("id") && item["id"].is_string() &&
                        item["id"].get<std::string>() == step.key) {
                        found = &item;
                        break;
                    }
                if (!found) return nullptr;
                cur = found;
                break;
            }
            case UnknownStep::Kind::Index:
                if (!cur->is_array() || cur->size() != step.size || step.index >= cur->size()) return nullptr;
                cur = &(*cur)[step.index];
                break;
        }
    }
    return cur;
}

}

bool anyKeepsUnknownFields(const Json& documentTree) { return anyKeeps(documentTree); }

bool UnknownFields::empty() const {
    if (!own.empty()) return false;
    for (const auto& [id, sub] : libraryDocuments)
        if (!sub.empty()) return false;
    return true;
}

bool keepsUnknownFields(const Json& documentTree) {
    if (!documentTree.is_object() || !documentTree.contains("schemaRevision")) return false;
    const Json& r = documentTree["schemaRevision"];
    if (!r.is_number()) return false;
    const double v = r.get<double>();
    return std::isfinite(v) && v > CURRENT_SCHEMA_REVISION;
}

UnknownFields extractUnknownFields(Json& documentTree) {
    if (!anyKeeps(documentTree)) return {};
    return extractUnknown(Schema::document(), documentTree);
}

void restoreUnknownFields(Json& tree, const std::vector<UnknownField>& fields) {
    for (const auto& f : fields) {
        Json* obj = resolveAnchor(tree, f.anchor);
        if (!obj || !obj->is_object() || obj->contains(f.key)) continue;
        (*obj)[f.key] = f.value;
    }
}

}
