// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/tree_node_ops.h"
#include "api_drawing/drawings.h"
#include "api_drawing/drawing_types.h"
#include "api_drawing/presentation.h"
#include "api_assembly/assembly_state.h"
#include "api_sheet/sheet_metal.h"
#include "kernel/tessellation.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "api_annotations/annotations.h"
#include "api_elements/elements.h"
#include "api_features/features.h"
#include "api/owned_cuts.h"
#include "api_sections/sections.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <algorithm>
#include <map>
#include <set>

namespace construe::app {

namespace {

const std::vector<std::pair<QString, TreeNodeOps>>& table() {
    static const std::vector<std::pair<QString, TreeNodeOps>> t = {
        {"group", {[](api::Session& s, const std::string& id, const std::string& n) { return api_elements::of(s).renameElementGroup(id, n); }, nullptr, "", 0}},
        {"folder",
         {[](api::Session& s, const std::string& id, const std::string& n) { return api_features::of(s).renameFolder(id, n); },
          [](api::Session& s, const std::string& id) { return api_features::of(s).dissolveFolder(id); }, "undo.dissolveFolder", 0}},
        {"instancePattern",
         {[](api::Session& s, const std::string& id, const std::string& n) { return api_assembly::of(s).renameInstancePattern(id, n); },
          [](api::Session& s, const std::string& id) { return api_assembly::of(s).deleteInstancePattern(id); }, "undo.deleteInstancePattern", 2}},
        {"weld",
         {[](api::Session& s, const std::string& id, const std::string& n) { return api_sheet::of(s).renameWeld(id, n); },
          [](api::Session& s, const std::string& id) { return api_sheet::of(s).deleteWeld(id); }, "undo.deleteWeld", 0}},
        {"instance",
         {[](api::Session& s, const std::string& id, const std::string& n) { return api_assembly::of(s).renameInstance(id, n); },
          [](api::Session& s, const std::string& id) { return api_assembly::of(s).deleteInstance(id); }, "undo.deleteInstance", 3}},
        {"section",
         {[](api::Session& s, const std::string& id, const std::string& n) { return api_sections::of(s).renameSection(id, n); },
          [](api::Session& s, const std::string& id) { return api_sections::of(s).deleteSection(id); }, "undo.deleteSection", 1, false, true}},
        {"mate",
         {[](api::Session& s, const std::string& id, const std::string& n) { return api_assembly::of(s).renameMate(id, n); },
          [](api::Session& s, const std::string& id) { return api_assembly::of(s).deleteMate(id); }, "undo.deleteMate", 0}},
        {"feature",
         {[](api::Session& s, const std::string& id, const std::string& n) { return api_features::of(s).renameFeature(id, n); },
          [](api::Session& s, const std::string& id) { return api_features::of(s).deleteFeature(id); }, "undo.deleteFeature", 4, true}},
        {"element",
         {[](api::Session& s, const std::string& id, const std::string& n) { return api_elements::of(s).renameElement(id, n); },
          [](api::Session& s, const std::string& id) { return api_elements::of(s).deleteElement(id); }, "undo.deleteElement", 6}},
        {"annotation", {nullptr, [](api::Session& s, const std::string& id) { return api_annotations::of(s).deleteAnnotation(id); }, "undo.deleteAnnotation", 0}},
        {"dimension", {nullptr, [](api::Session& s, const std::string& id) { return api_drawing::drawingsOf(s).deleteDimension(id); }, "undo.deleteDimension", 0}},
        {"sheet", {nullptr, [](api::Session& s, const std::string& id) { return api_drawing::drawingsOf(s).deleteSheet(id); }, "undo.deleteSheet", 5}},
    };
    return t;
}

const std::set<QString>& containers() {
    static const std::set<QString> c = {"basis", "sections", "annotations", "welds", "constructionGroup", "group"};
    return c;
}

}

const TreeNodeOps* treeNodeOps(const QString& kind) {
    for (const auto& [k, ops] : table())
        if (k == kind) return &ops;
    return nullptr;
}

const std::vector<QString>& treeNodeKinds() {
    static const std::vector<QString> kinds = [] {
        std::vector<QString> out;
        for (const auto& row : table()) out.push_back(row.first);
        return out;
    }();
    return kinds;
}

TreeDeletionPlan treeDeletionPlan(const std::vector<TreeNodeRef>& selected) {
    TreeDeletionPlan plan;
    std::set<QString> kinds;
    for (const auto& n : selected) {
        const TreeNodeOps* ops = treeNodeOps(n.kind);
        auto& list = ops && ops->remove ? plan.remove : plan.skipped;
        if (!(ops && ops->remove) && containers().count(n.kind)) continue;
        if (std::find(list.begin(), list.end(), n) != list.end()) continue;
        list.push_back(n);
        if (ops && ops->remove) {
            kinds.insert(n.kind);
            plan.features = plan.features || ops->feature;
        }
    }
    std::stable_sort(plan.remove.begin(), plan.remove.end(), [](const TreeNodeRef& a, const TreeNodeRef& b) {
        return treeNodeOps(a.kind)->removeOrder < treeNodeOps(b.kind)->removeOrder;
    });
    plan.undoKey = kinds.size() == 1 ? treeNodeOps(*kinds.begin())->undoKey : "undo.deleteObjects";
    return plan;
}

void skipAliveOwnedCuts(TreeDeletionPlan& plan, const doc::Document& d) {
    auto alive = [&](const TreeNodeRef& n) {
        if (n.kind != "feature") return false;
        const doc::FeaturePtr f = d.active().find(n.id);
        return f && api::ownedCutAlive(d, *f);
    };
    for (const auto& n : plan.remove)
        if (alive(n) && std::find(plan.skipped.begin(), plan.skipped.end(), n) == plan.skipped.end()) plan.skipped.push_back(n);
    plan.remove.erase(std::remove_if(plan.remove.begin(), plan.remove.end(), alive), plan.remove.end());
}

std::vector<std::string> elementUsers(const doc::Document& d, const std::string& id) {
    std::vector<std::string> out;
    for (const auto& e : d.elements()) {
        if (e.id() == id) continue;
        bool uses = e.isSpecification() && e.specAssembly() == id;
        for (const auto& in : e.instances()) uses = uses || (in.refFile().empty() && in.refElement() == id);
        for (const auto& sh : e.sheets())
            for (const auto& v : sh.views()) uses = uses || (v.kind() == "base" && v.refFile().empty() && v.refElement() == id);
        if (uses) out.push_back(e.name());
    }
    return out;
}

}
