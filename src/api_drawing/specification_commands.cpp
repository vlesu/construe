// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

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

namespace construe::api_drawing {

using namespace construe::api;

Status DrawingApi::updateSpecification(const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    const doc::Element& el = self().doc().active();
    if (!el.isSpecification()) return notSpecification(el.id());
    const std::string id = el.id();
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    for (auto it = def.begin(); it != def.end(); ++it) {
        const std::string& k = it.key();
        if (k != "designation" && k != "assembly" && k != "titleBlock" && k != "rows" && k != "extraRows" && k != "language" &&
            k != "changeLog" && k != "standard")
            return invalidDefinition(k + " not allowed", "/" + k);
    }
    auto r = applyElementFields(self().doc(), [&](Json& ej) {
        mergePatch(ej, def);
        for (const char* k : {"titleBlock", "rows", "extraRows"})
            if (ej.contains(k) && ej[k].empty()) ej.erase(k);
        if (ej.contains("language") && ej["language"] == "ru") ej.erase("language");
        if (ej.contains("changeLog") && ej["changeLog"] == false) ej.erase("changeLog");
        if (ej.contains("standard") && ej["standard"] == "gost") ej.erase("standard");
    });
    if (!r) return r.error();
    return self().commit(std::move(*r), "undo.updateSpecification", {}, id);
}

Result<std::string> DrawingApi::specificationCsv(const std::string& element) const {
    auto info = specification(element);
    if (!info) return info.error();
    return drawing::specificationCsv(info->content.items);
}

Result<SpecificationInfo> DrawingApi::specification(const std::string& element) const {
    const int i = element.empty() ? self().doc().activeIndex() : self().doc().elementIndex(element);
    if (i < 0) return notFound(element);
    const doc::Element& el = self().doc().elements()[size_t(i)];
    if (!el.isSpecification()) return notSpecification(el.id());
    SpecificationInfo info;
    info.content = self().specContent(el);
    info.pages = int(drawing::specificationPagesOf(info.content, el).size());
    return info;
}

Result<drawing::SheetGraphics> DrawingApi::specificationSheet(const std::string& pageId) const {
    const doc::Element& el = self().doc().active();
    const auto content = self().specContent(el);
    const auto pages = drawing::specificationPagesOf(content, el);
    const int page = drawing::specPageIndex(pageId);
    if (page < 0 || page >= int(pages.size())) return notFound(pageId);
    return drawing::composeSpecificationPage(self().doc(), el, content, pages, page);
}

Result<std::map<std::string, std::string>> DrawingApi::specificationTitleDefaults(const std::string& pageId) const {
    const doc::Element& el = self().doc().active();
    const auto pages = drawing::specificationPagesOf(self().specContent(el), el);
    const int page = drawing::specPageIndex(pageId);
    if (page < 0 || page >= int(pages.size())) return notFound(pageId);
    return drawing::specificationTitleDefaults(self().doc(), el, page, int(pages.size()));
}

}
