// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/seam_migration.h"

#include "api/ref_sites.h"
#include "base_util/files.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "base_error/error.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_error/cancel.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/profile.h"
#include "kernel/projection.h"
#include "regen/public_constants.h"
#include "base_json/json.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "regen/frame_profile.h"
#include "sketch/sketch.h"
#include "regen/connections.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "sketch/formula_curve.h"
#include "solutions/solutions.h"
#include "regen/refs.h"
#include "sketch/data.h"

#include <fstream>
#include <map>
#include <regex>
#include <utility>
#include <vector>

namespace construe::api {

using construe::Json;

int fileSchemaVersion(const std::string& path) {
    std::ifstream f(u8path(path), std::ios::binary);
    if (!f) return -1;
    std::string head(65536, '\0');
    f.read(head.data(), std::streamsize(head.size()));
    head.resize(size_t(f.gcount()));
    std::smatch m;
    if (!std::regex_search(head, m, std::regex("\"schemaVersion\"\\s*:\\s*([0-9]+)"))) return -1;
    return std::stoi(m[1].str());
}

namespace {

void replaceStrings(Json& j, const std::map<std::string, std::string>& repl) {
    if (j.is_string()) {
        if (auto it = repl.find(j.get<std::string>()); it != repl.end()) j = it->second;
        return;
    }
    if (j.is_array()) {
        for (auto& v : j) replaceStrings(v, repl);
        return;
    }
    if (!j.is_object()) return;
    for (auto& [key, v] : j.items())
        if (key != "id" && key != "name" && key != "suppressed" && key != "tolerances" && key != "refHints") replaceStrings(v, repl);
}

std::map<std::string, std::map<std::string, std::string>> replacements(const kernel::Kernel& k, const doc::Document& d, size_t ei) {
    std::map<std::string, std::map<std::string, std::string>> out;
    doc::Document probe = d;
    probe.activeElement() = d.elements()[ei].id();
    regen::Rebuild rg(k);
    const auto pr = rg.regenerate(probe, 0, nullptr, false);
    if (!pr) return out;
    const doc::Element& el = probe.active();
    const auto contexts = refsites::contextStates(el, *pr);
    for (const auto& f : el.features()) {
        const auto st = pr->featureStatus.find(f->id());
        if (st == pr->featureStatus.end() || st->second.status == regen::FeatureStatus::Suppressed ||
            st->second.status == regen::FeatureStatus::RolledBack)
            continue;
        const auto c = contexts.find(f->id());
        if (c == contexts.end() || !c->second) continue;
        if (f->sketchData() && f->sketchData()->plane.sheetFlat) continue;
        const regen::PartState& ctx = *c->second;
        const regen::RefHintsScope hints(f->refHints() ? &*f->refHints() : nullptr);
        for (const auto& s : refsites::nameSites(*f)) {
            if (s.name.find('#') == std::string::npos) continue;
            const auto r = regen::resolveRef(k, ctx, s.name, s.kind, regen::SplitPolicy::None);
            if (r.fate != naming::RefFate::Resolved || r.rr.status != naming::ResolveStatus::Remapped || r.rr.geometric ||
                r.rr.merged || r.rr.ordinal || r.entities.size() != 1)
                continue;
            const auto& e = r.entities.front();
            const std::string& full = e.kind == naming::EntityKind::Face   ? ctx.names.faces.at(size_t(e.index)).full
                                      : e.kind == naming::EntityKind::Edge ? ctx.names.edges.at(size_t(e.index)).full
                                                                           : ctx.names.vertices.at(size_t(e.index)).full;
            if (full == s.name) continue;
            out[f->id()][s.stored] = s.stored.substr(0, s.stored.size() - s.name.size()) + full;
        }
    }
    return out;
}

}

int migrateSeamNames(const kernel::Kernel& k, doc::Document& d) {
    int count = 0;
    for (size_t ei = 0; ei < d.elements().size(); ++ei) {
        const doc::Element& el = d.elements()[ei];
        if (el.isAssembly() || el.isDrawing() || el.features().empty()) continue;
        bool any = false;
        for (const auto& f : el.features())
            for (const auto& s : refsites::nameSites(*f)) any = any || s.name.find('#') != std::string::npos;
        if (!any) continue;
        const auto repl = replacements(k, d, ei);
        if (repl.empty()) continue;
        Json j = doc::documentToJsonValue(d);
        for (auto& fj : j["elements"][ei]["features"]) {
            const auto it = repl.find(fj["id"].get<std::string>());
            if (it == repl.end()) continue;
            replaceStrings(fj, it->second);
            count += int(it->second.size());
        }
        auto nd = doc::readDocumentJson(std::move(j));
        if (!nd) continue;
        nd->activeElement() = d.activeElement();
        nd->geometryCache() = std::move(d.geometryCache());
        d = std::move(*nd);
    }
    return count;
}

}
