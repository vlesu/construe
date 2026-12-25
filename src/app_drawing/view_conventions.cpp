// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/sheet_objects.h"
#include "doc/model.h"
#include "drawing_annotate/view_objects.h"

#include <algorithm>

namespace construe::app_drawing {

ViewConventionItems viewConventionItems(const doc::DrawingView& v) {
    ViewConventionItems out;
    const bool imageKind = v.kind() == "base" || v.kind() == "projected" || v.kind() == "auxiliary" || v.kind() == "section";
    out.half = imageKind;
    out.halfSide = v.half();
    out.halfExtra = imageKind && !v.half().empty();
    out.halfExtraMm = v.halfExtra();
    out.flatMarks = imageKind && !(v.kind() == "section" && v.sectionOnly());
    out.overlay = v.kind() == "section" && v.path().size() < 3 && !v.sectionOnly() && !v.superimposed();
    out.overlayOn = v.overlay();
    return out;
}

Json halfFields(const std::string& side) {
    if (side.empty()) return Json{{"half", nullptr}, {"halfExtra", nullptr}};
    return Json{{"half", side}};
}

Json halfExtraFields(double mm) {
    if (!(mm > 0)) return Json{{"halfExtra", nullptr}};
    return Json{{"halfExtra", mm}};
}

Json overlayFields(bool on) { return on ? Json{{"overlay", true}} : Json{{"overlay", nullptr}}; }

namespace {

bool facesViewer(const std::vector<drawing::ViewEntity>& entities, const std::string& face) {
    std::vector<Point2> pts;
    for (const auto& e : entities) {
        if (e.face != face) continue;
        if (e.ref == "silhouette") return false;
        switch (e.kind) {
        case drawing::ViewEntity::Kind::Point: pts.push_back(e.a); break;
        case drawing::ViewEntity::Kind::Line: pts.push_back(e.a), pts.push_back(e.b); break;
        case drawing::ViewEntity::Kind::Circle:
        case drawing::ViewEntity::Kind::Arc:
            for (const Point2& d : {Point2(1, 0), Point2(0, 1), Point2(-1, 0), Point2(0, -1)}) pts.push_back(e.center + e.radius * d);
            break;
        case drawing::ViewEntity::Kind::Curve:
            for (const auto& l : e.polylines) pts.insert(pts.end(), l.begin(), l.end());
            break;
        }
    }
    if (pts.empty()) return true;
    if (pts.size() < 3) return false;
    size_t i0 = 0, i1 = 0;
    double far = 0;
    for (size_t i = 0; i < pts.size(); ++i)
        for (size_t j = i + 1; j < pts.size(); ++j)
            if (const double d = (pts[i] - pts[j]).norm(); d > far) far = d, i0 = i, i1 = j;
    if (!(far > FLAT_MARK_SPAN_MM)) return false;
    const Point2 t = (pts[i1] - pts[i0]) / far;
    double across = 0;
    for (const auto& p : pts) across = std::max(across, std::abs((p - pts[i0]).x() * t.y() - (p - pts[i0]).y() * t.x()));
    return across > FLAT_MARK_SPAN_MM;
}

}

std::optional<Json> flatMarkFields(const doc::DrawingView& v, const std::vector<drawing::ViewEntity>& entities, const std::vector<std::string>& faces) {
    for (const auto& face : faces) {
        if (face.empty() || !facesViewer(entities, face)) continue;
        std::vector<std::string> marks = v.flatMarks();
        if (const auto it = std::find(marks.begin(), marks.end(), face); it != marks.end()) marks.erase(it);
        else marks.push_back(face);
        if (marks.empty()) return Json{{"flatMarks", nullptr}};
        return Json{{"flatMarks", marks}};
    }
    return std::nullopt;
}

}
