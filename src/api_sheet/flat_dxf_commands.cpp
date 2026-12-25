// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet_metal.h"

#include "api/errors.h"
#include "api/export_common.h"
#include "api/model_lookup.h"
#include "api/theme_host.h"
#include "doc/model.h"
#include "drawing_annotate/designation.h"
#include "io_sheet/flat_pattern.h"
#include "pmi/pmi.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/results.h"
#include "regen/sheet_part.h"
#include "sheet/model.h"

#include <filesystem>
#include <mutex>
#include <numbers>
#include <set>

namespace construe::api_sheet {

using namespace construe::api;

namespace {

std::string fileNameOf(const doc::Document& d, const doc::Element& el) { return sanitizeFileName(drawing::exportFileStem(d, el)); }

struct FlatLabelFormat {
    std::mutex mu;
    std::string count = "{count} шт.", up = "вверх", down = "вниз";
};

FlatLabelFormat& flatLabelFormat() {
    static FlatLabelFormat f;
    return f;
}

std::string countLabel(int count) {
    auto& f = flatLabelFormat();
    std::lock_guard lk(f.mu);
    std::string s = f.count;
    const std::string key = "{count}";
    for (size_t at = s.find(key); at != std::string::npos; at = s.find(key, at)) {
        const std::string n = std::to_string(count);
        s.replace(at, key.size(), n);
        at += n.size();
    }
    return s;
}

std::string directionLabel(bool up) {
    auto& f = flatLabelFormat();
    std::lock_guard lk(f.mu);
    return up ? f.up : f.down;
}

struct FlatSource {
    std::string key, name, fileName;
    regen::StatePtr state;
    const doc::Element* part = nullptr;
    int count = 1;
};

Status checkFlatOptions(const FlatExportOptions& o) {
    std::set<std::string> seen;
    for (const auto& it : o.items)
        if (!seen.insert(it).second) return Error("EXPORT_INVALID_OPTIONS").with("name", std::string("items")).with("actual", o.items);
    return okStatus();
}

Result<std::vector<FlatSource>> collectFlatParts(const doc::Document& d, const regen::PartResult& r, const FlatExportOptions& o,
                                                 const regen::LinkMap* links, exchange::Report* skipped = nullptr) {
    std::vector<FlatSource> all;
    const doc::Element& el = d.active();
    if (!el.isAssembly()) {
        if (!r.final) return Error("API_STATE_UNAVAILABLE");
        if (regen::hasFlatPattern(*r.final)) all.push_back({el.id(), el.name(), fileNameOf(d, el), r.final, &el, 1});
        if (skipped) reportFeatureErrors(el, r, *skipped);
    } else {
        if (!r.assembly) return Error("API_STATE_UNAVAILABLE");
        flattenAssembly(d, *r.assembly, links, [&](const OutputLeaf& leaf) {
            if (!regen::hasFlatPattern(*leaf.entry->state)) return;
            if (const auto it = std::find_if(all.begin(), all.end(), [&](const FlatSource& f) { return f.key == leaf.variantKey; }); it != all.end()) {
                ++it->count;
                return;
            }
            const std::string fileName = leaf.part ? fileNameOf(*leaf.partDocument, *leaf.part) : sanitizeFileName(leaf.baseName);
            all.push_back({leaf.variantKey, leaf.baseName, fileName, leaf.entry->state, leaf.part, 1});
        }, skipped);
    }
    for (const auto& it : o.items)
        if (std::none_of(all.begin(), all.end(), [&](const FlatSource& f) { return f.key == it; })) return notFound(it);
    std::vector<FlatSource> out;
    for (auto& f : all)
        if (o.items.empty() || std::find(o.items.begin(), o.items.end(), f.key) != o.items.end()) out.push_back(std::move(f));
    if (out.empty()) return Error("EXPORT_NO_SHEET");
    return out;
}

Result<exchange::FlatDxfPart> flatPartOf(const kernel::Kernel& k, const FlatSource& f) {
    auto fp = regen::flatPatternOf(k, f.state);
    if (!fp) return fp.error();
    auto loops = exchange::flatLoops((*fp)->curves);
    if (!loops) return Error(loops.error()).with("name", f.name);
    exchange::FlatDxfPart p;
    p.name = f.name;
    p.loops = std::move(*loops);
    auto num = [](double v) { return pmi::formatNumber(v, exchange::FLAT_LABEL_DECIMALS); };
    const std::string des = f.part && f.part->designation() ? *f.part->designation() : std::string();
    p.labels.push_back(des.empty() ? f.name : des + " " + f.name);
    if (f.part && f.part->material()) p.labels.push_back((*f.part->material())["name"].get<std::string>());
    if (f.state->sheet && f.state->sheet->model) p.labels.push_back("s = " + num(f.state->sheet->model->params.thickness));
    p.labels.push_back(countLabel(f.count));
    const auto groups = f.state->sheet && f.state->sheet->model ? sheet::bendLineGroups(*f.state->sheet->model) : std::vector<sheet::BendLineGroup>();
    const auto& bends = (*fp)->bends;
    for (size_t i = 0; i < bends.size(); ++i) {
        const auto& b = bends[i];
        const bool main = groups.size() != bends.size() || groups[i].main;
        p.bends.push_back({b.a, b.b, b.up, b.angle, b.steps, main ? directionLabel(b.up) + " " + num(b.angle * 180 / std::numbers::pi) + "° R" + num(b.radius) : std::string()});
    }
    return p;
}

}

void SheetMetal::setFlatLabelFormat(const std::string& count, const std::string& up, const std::string& down) {
    auto& f = flatLabelFormat();
    std::lock_guard lk(f.mu);
    f.count = count;
    f.up = up;
    f.down = down;
}

Result<std::vector<FlatPartInfo>> SheetMetal::flatParts(const FlatExportOptions& options) {
    if (auto s = checkFlatOptions(options); !s) return s.error();
    auto d = ThemeHost(*s_).exportDocument(options.element);
    if (!d) return d.error();
    auto pr = ThemeHost(*s_).elementResult(*d);
    if (!pr) return pr.error();
    auto parts = collectFlatParts(*d, **pr, options, &ThemeHost(*s_).links());
    if (!parts) return parts.error();
    std::vector<FlatPartInfo> out;
    for (const auto& f : *parts) {
        auto p = flatPartOf(ThemeHost(*s_).kernel(), f);
        if (!p) return p.error();
        out.push_back({f.key, f.name, int(p->loops.size()), exchange::flatArea(p->loops), regen::flatOverlap(*f.state, f.name)});
    }
    return out;
}

Result<ExportId> SheetMetal::exportFlatDxf(const std::string& p0, const FlatExportOptions& options) {
    auto out = ThemeHost(*s_).outputPath(p0);
    if (!out) return out.error();
    const std::string& p = *out;
    if (auto s = checkFlatOptions(options); !s) return s.error();
    auto d = ThemeHost(*s_).exportDocument(options.element);
    if (!d) return d.error();
    return ThemeHost(*s_).enqueueExport(std::move(*d), [kp = &ThemeHost(*s_).kernel(), p, options](const doc::Document& snap, const regen::PartResult& pr,
                                                           const regen::LinkMap& links, exchange::Report& report) -> Status {
        auto sources = collectFlatParts(snap, pr, options, &links, &report);
        if (!sources) return sources.error();
        std::vector<exchange::FlatDxfPart> parts;
        for (const auto& f : *sources) {
            auto fp = flatPartOf(*kp, f);
            if (!fp) return fp.error();
            parts.push_back(std::move(*fp));
        }
        if (!options.perPart) return exchange::writeFlatDxf(p, parts, options.bendLines, options.segments, options.labels);
        std::error_code ec;
        if (!std::filesystem::is_directory(std::filesystem::u8path(p), ec))
            return Error("IO_WRITE").with("detail", std::string("not a directory")).with("file", p);
        UniqueFileNames fileNames;
        for (size_t i = 0; i < parts.size(); ++i) {
            const auto u8 = (std::filesystem::u8path(p) / std::filesystem::u8path(fileNames.take((*sources)[i].fileName) + ".dxf")).u8string();
            const std::string file(reinterpret_cast<const char*>(u8.data()), u8.size());
            if (auto s = exchange::writeFlatDxf(file, {parts[i]}, options.bendLines, options.segments, options.labels); !s) return s;
        }
        return okStatus();
    }, p);
}

}
