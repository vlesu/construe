// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/output_path.h"
#include "api_drawing/host.h"
#include "api_drawing/session_models.h"
#include "api_drawing/element_record.h"
#include "drawing_views/graphics.h"
#include "drawing_views/build.h"
#include "drawing_views/sheet_views.h"
#include "drawing_views/view_edit.h"
#include "drawing_views/standard.h"
#include "drawing_views/standards.h"
#include "drawing_views/render.h"
#include "drawing_views/view_parts.h"
#include "drawing_views/view_refs.h"
#include "drawing_views/primitive_builders.h"
#include "drawing_views/compose_memo.h"
#include "drawing_views/flat_view.h"
#include "drawing_views/paint.h"
#include "drawing_cut/cut_list.h"
#include "drawing_cut/cut_nesting.h"
#include "drawing_cut/cutting.h"
#include "drawing_cut/frame_cut_list.h"
#include "drawing_annotate/compose.h"
#include "drawing_annotate/cut_sheet.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/frame.h"
#include "drawing_annotate/specs.h"
#include "drawing_annotate/tables.h"
#include "drawing_annotate/view_objects.h"
#include "drawing_annotate/welding.h"
#include "io_sheet/sheet_files.h"
#include "api_drawing/drawing.h"

#include "api/errors.h"

#include <memory>

namespace construe::api_drawing {

using namespace construe::api;

Result<ExportId> DrawingApi::exportSheet(const std::string& sheetId, const std::string& p0, exchange::SheetFileFormat format) {
    auto target = self().outputPath(p0);
    if (!target) return target.error();
    const std::string& p = *target;
    const auto& el = self().doc().active();
    std::optional<drawing::SheetGraphics> out;
    if (const int si = el.isDrawing() ? el.sheetIndex(sheetId) : -1; si >= 0) {
        auto sheets = drawingSheets({el.id()});
        if (!sheets) return sheets.error();
        if (size_t(si) >= sheets->size()) return notFound(sheetId);
        out = std::move((*sheets)[size_t(si)]);
    } else {
        auto g = sheetGraphics(sheetId);
        if (!g) return g.error();
        out = std::move(*g);
    }
    auto graphics = std::make_shared<const drawing::SheetGraphics>(std::move(*out));
    return self().enqueueExportJob([graphics, p, format, o = self().sheetFileOptions_](const Cancel*, exchange::Report&) { return exchange::writeSheetFile(p, *graphics, format, o); }, p);
}

Result<ExportId> DrawingApi::exportDrawingsPdf(const std::vector<std::string>& drawings, const std::string& p0) {
    auto target = self().outputPath(p0);
    if (!target) return target.error();
    const std::string& p = *target;
    auto pages = drawingSheets(drawings);
    if (!pages) return pages.error();
    auto graphics = std::make_shared<const std::vector<drawing::SheetGraphics>>(std::move(*pages));
    return self().enqueueExportJob([graphics, p, o = self().sheetFileOptions_](const Cancel*, exchange::Report&) { return exchange::writeSheetsPdf(p, *graphics, o); }, p);
}

Result<ExportId> DrawingApi::exportDrawingsDxf(const std::vector<std::string>& drawings, const std::string& p0) {
    auto target = self().outputPath(p0);
    if (!target) return target.error();
    const std::string& p = *target;
    auto pages = drawingSheets(drawings);
    if (!pages) return pages.error();
    auto graphics = std::make_shared<const std::vector<drawing::SheetGraphics>>(std::move(*pages));
    return self().enqueueExportJob([graphics, p, o = self().sheetFileOptions_](const Cancel*, exchange::Report&) { return exchange::writeSheetsDxf(p, *graphics, o); }, p);
}

Result<ExportId> DrawingApi::exportDrawingsSvg(const std::vector<std::string>& drawings, const std::string& p0) {
    auto target = self().outputPath(p0);
    if (!target) return target.error();
    const std::string& p = *target;
    auto pages = drawingSheets(drawings);
    if (!pages) return pages.error();
    auto graphics = std::make_shared<const std::vector<drawing::SheetGraphics>>(std::move(*pages));
    return self().enqueueExportJob([graphics, p, o = self().sheetFileOptions_](const Cancel*, exchange::Report&) { return exchange::writeSheetsSvg(p, *graphics, o); }, p);
}

}
