// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/element_record.h"
#include "api/errors.h"
#include "api/model_lookup.h"
#include "api/session_state.h"
#include "drawing_cut/frame_cut_list.h"
#include "drawing_annotate/compose.h"
#include "drawing_annotate/cut_sheet.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/frame.h"
#include "drawing_annotate/specs.h"
#include "drawing_annotate/tables.h"
#include "drawing_annotate/view_objects.h"
#include "drawing_annotate/welding.h"
#include "drawing_views/sheet_views.h"
#include "font/font.h"
#include "drawing_views/view_edit.h"
#include "api/session_models.h"
#include "base_util/files.h"

#include <algorithm>
#include <set>

namespace construe::api {

namespace {

}

std::vector<std::pair<std::string, const doc::Document*>> folderDocuments(const regen::LinkMap* links, const std::string& selfPath) {
    std::vector<std::pair<std::string, const doc::Document*>> out;
    if (!links || selfPath.empty()) return out;
    const std::string dir = regen::parentDir(selfPath);
    std::set<std::string> seen{fileNameU8(selfPath)};
    for (const auto& [key, ld] : *links) {
        if (!ld.doc || ld.error || doc::isLibraryRef(key)) continue;
        const std::string abs = isFolderLink(key) ? key.substr(FOLDER_LINK_PREFIX.size()) : key;
        if (regen::parentDir(abs) != dir) continue;
        const std::string name = fileNameU8(abs);
        if (!seen.insert(name).second) continue;
        out.emplace_back(name, static_cast<const doc::Document*>(ld.doc));
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return drawing::naturalLess(a.first, b.first); });
    return out;
}

drawing::SpecDrawingFiles SessionState::specDrawingFiles() const {
    drawing::SpecDrawingFiles out;
    const std::string self = selfPath();
    if (self.empty()) return out;
    out.self = fileNameU8(self);
    out.files = folderDocuments(&links_, self);
    return out;
}

drawing::LinkedDocs SessionState::specLinkedDocs() const {
    const std::string dir = regen::parentDir(selfPath());
    return [this, dir](const std::string& file) { return linkedDocument(&links_, regen::linkPath(dir, file)); };
}

regen::StatePtr SessionState::specAssemblyState(const doc::Element& spec) const {
    const PartResultPtr pr = regenResult();
    if (!pr || spec.specAssembly().empty()) return nullptr;
    const doc::Element& act = doc().active();
    if (act.id() == spec.id()) return pr->specAssembly;
    if (act.id() == spec.specAssembly() && act.isAssembly()) return pr->final;
    if (act.isDrawing())
        if (const auto it = pr->models.find(regen::drawingModelKey("", spec.specAssembly())); it != pr->models.end() && !it->second.error)
            return it->second.state;
    return nullptr;
}

drawing::SpecContent SessionState::specContent(const doc::Element& spec) const {
    const regen::StatePtr st = specAssemblyState(spec);
    const auto frames = drawing::assemblyCutList(doc(), spec.specAssembly(), st.get(), k_);
    const drawing::SpecVolumes volumes = drawing::instanceVolumes(k_, st);
    const drawing::SpecVolumes thicknesses = drawing::instanceSheetThickness(st);
    const drawing::SpecDrawingFiles drawings = specDrawingFiles();
    auto c = drawing::specificationContentWithDrives(doc(), spec, specLinkedDocs(), st ? &st->connections : nullptr, &frames, &volumes,
                                           drawings.self.empty() ? nullptr : &drawings, &thicknesses, st ? &st->drives : nullptr);
    fillSpecZones(c, spec);
    return c;
}

void SessionState::fillSpecZones(drawing::SpecContent& c, const doc::Element& spec) const {
    const doc::Element* D = drawing::zoneDrawing(doc(), spec);
    if (!D || drawing::zoneSheetsNeeded(*D).empty()) return;
    doc::Document zd = doc();
    zd.activeElement() = D->id();
    auto pr = const_cast<SessionState*>(this)->elementResult(zd);
    if (!pr) return;
    auto ms = std::make_shared<const SessionModels::Models>((*pr)->models);
    SessionModels models(k_, ms, selfPath(), projCache_, true, nullptr, &links_);
    drawing::fillDrawingZones(c, doc(), spec, [&](const doc::Sheet& sh) {
        return std::optional<drawing::SheetGraphics>(drawing::composeSheet(zd, zd.active(), sh, models));
    });
}

}
