// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/drawing_marks.h"
#include "api_drawing/drawings.h"

#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "base_geom/geom2.h"
#include "api_drawing/drawing_types.h"
#include "doc/model.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::app {

namespace {

double primDist(const drawing::Primitive& pr, const Point2& p) {
    switch (pr.kind) {
        case drawing::PrimitiveKind::Line:
        case drawing::PrimitiveKind::Polyline: {
            double best = 1e300;
            const size_t n = pr.points.size();
            for (size_t i = 0; i + 1 < n; ++i) best = std::min(best, geom2::distToSegment(p, pr.points[i], pr.points[i + 1]));
            if (pr.closed && n > 2) best = std::min(best, geom2::distToSegment(p, pr.points[n - 1], pr.points[0]));
            if (n == 1) best = (p - pr.points[0]).norm();
            return best;
        }
        case drawing::PrimitiveKind::Circle:
        case drawing::PrimitiveKind::Arc: return std::abs((p - pr.center).norm() - pr.radius);
        case drawing::PrimitiveKind::Text: {
            size_t chars = 0;
            for (unsigned char ch : pr.text) chars += (ch & 0xC0) != 0x80;
            const double w = 0.7 * pr.height * double(chars);
            const Point2 q = p - pr.position;
            const double dx = std::max({-q.x() - w, q.x() - w, 0.0}), dy = std::max({-q.y() - pr.height, q.y() - pr.height, 0.0});
            return std::hypot(dx, dy);
        }
        case drawing::PrimitiveKind::Image: return 1e300;
    }
    return 1e300;
}

}

SheetMarkTool::SheetMarkTool(DrawingView* view, SheetHost host, QObject* parent) : SheetObjectTool(view, std::move(host), parent) {}

const drawing::MarkPlacement* SheetMarkTool::placement(const std::string& id) const {
    for (const auto& m : view_->graphics().marks)
        if (m.mark == id) return &m;
    return nullptr;
}

std::string SheetMarkTool::markAt(const Point2& at) const {
    const double tol = safeDiv(PICK_CURVE_PX, view_->zoom());
    const auto& g = view_->graphics();
    std::string best;
    double bestD = tol;
    for (const auto& m : g.marks)
        for (const auto& pr : g.primitives) {
            if (std::find(m.roles.begin(), m.roles.end(), pr.role) == m.roles.end()) continue;
            const double d = primDist(pr, at);
            if (d <= bestD) {
                bestD = d;
                best = m.mark;
            }
        }
    return best;
}

bool SheetMarkTool::exists(const SheetRef&, const std::string& id) const { return placement(id) != nullptr; }

Status SheetMarkTool::deleteObject(const std::string& id) { return api_drawing::drawingsOf(h_.session()).deleteMark(id); }

std::vector<std::string> SheetMarkTool::objectsAt(const Point2& at) const {
    if (view_->toolActive()) return {};
    const std::string end = leaderEndAt(at);
    const std::string id = end.empty() ? markAt(at) : end;
    return id.empty() ? std::vector<std::string>{} : std::vector<std::string>{id};
}

std::vector<std::string> SheetMarkTool::rolesOf(const std::string& id) const {
    const drawing::MarkPlacement* m = placement(id);
    return m ? m->roles : std::vector<std::string>{};
}

std::vector<std::string> SheetMarkTool::objectIds() const {
    std::vector<std::string> out;
    if (const SheetRef sh = sheet())
        for (const auto& o : sh->marks()) out.push_back(o.id);
    return out;
}

Status SheetMarkTool::moveBy(const std::string& id, const Point2& d) {
    const drawing::MarkPlacement* m = placement(id);
    if (!m) return okStatus();
    const Point2 pos = m->anchor + d;
    return api_drawing::drawingsOf(h_.session()).updateMark(id, api::Json{{"position", {pos.x(), pos.y()}}});
}

QString SheetMarkTool::caption(const std::string& id) const {
    const QString name = drawnText(rolesOf(id), id);
    bool balloon = false;
    if (const SheetRef sh = sheet())
        for (const auto& m : sh->marks())
            if (m.id == id) balloon = m.kind == "balloon";
    return text(balloon ? "ui.sel.sheetBalloon" : "ui.sel.sheetMark", {{"name", name}});
}

bool SheetMarkTool::canEdit(const std::string& id, QString* why) const { return canEdit_ && canEdit_(id, why); }

bool SheetMarkTool::edit(const std::string& id) { return edit_ && edit_(id); }

std::string SheetMarkTool::leaderEndAt(const Point2& at) const {
    const double tol = safeDiv(PICK_CURVE_PX, view_->zoom());
    std::string best;
    double bestD = tol;
    for (const auto& m : view_->graphics().marks)
        if (m.leaderEnd)
            if (const double d = (*m.leaderEnd - at).norm(); d <= bestD) {
                bestD = d;
                best = m.mark;
            }
    return best;
}

bool SheetMarkTool::press(const Point2& at) {
    if (view_->toolActive()) return false;
    const std::string end = leaderEndAt(at);
    const std::string id = end.empty() ? markAt(at) : end;
    if (id.empty()) return false;
    select(id);
    endDrag_ = !end.empty();
    pressed_ = true;
    dragging_ = false;
    pressAt_ = at;
    dragDelta_ = Point2(0, 0);
    return true;
}

void SheetMarkTool::move(const Point2& at, bool leftDown) {
    if (!leftDown || !pressed_) return;
    if (!dragging_ && (at - pressAt_).norm() * view_->zoom() > DRAG_THRESHOLD_PX) dragging_ = true;
    if (!dragging_) return;
    dragDelta_ = at - pressAt_;
    view_->update();
}

void SheetMarkTool::release(const Point2&) {
    pressed_ = false;
    if (!dragging_) return;
    dragging_ = false;
    const Point2 d = dragDelta_;
    dragDelta_ = Point2(0, 0);
    view_->update();
    const drawing::MarkPlacement* m = placement(selected_);
    if (!m) return;
    if (endDrag_ && m->leaderEnd) {
        const std::string role = m->roles.empty() ? std::string() : m->roles.front();
        const auto colon = role.find(':', 5);
        const std::string viewId = role.rfind("view:", 0) == 0 && colon != std::string::npos ? role.substr(5, colon - 5) : std::string();
        const auto& pls = view_->graphics().placements;
        const auto pl = std::find_if(pls.begin(), pls.end(), [&](const drawing::ViewPlacement& p) { return p.view == viewId; });
        if (pl == pls.end() || pl->scale <= 0) return;
        const Point2 q = pl->toView(*m->leaderEnd + d);
        if (auto s = api_drawing::drawingsOf(h_.session()).updateMark(selected_, api::Json{{"target", {q.x(), q.y()}}}); !s) failed(h_, s.error());
        return;
    }
    const Point2 pos = m->anchor + d;
    if (const SheetRef sh = sheet()) {
        const std::string to = view_->viewAt(pos);
        for (const auto& mk : sh->marks())
            if (mk.id == selected_ && mk.kind == "annotation" && !to.empty() && to != mk.view)
                if (api_drawing::drawingsOf(h_.session()).updateMark(selected_, api::Json{{"view", to}, {"position", {pos.x(), pos.y()}}})) return;
    }
    if (auto s = api_drawing::drawingsOf(h_.session()).updateMark(selected_, api::Json{{"position", {pos.x(), pos.y()}}}); !s) failed(h_, s.error());
}

void SheetMarkTool::paint(QPainter& p) {
    const drawing::MarkPlacement* m = placement(selected_);
    if (!m) return;
    QPen pen(COLOR_SELECTED.color, 2);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    for (const auto& pr : view_->graphics().primitives) {
        const auto it = std::find(m->roles.begin(), m->roles.end(), pr.role);
        if (it == m->roles.end()) continue;
        const Point2 off = dragging_ && !endDrag_ && it == m->roles.begin() ? dragDelta_ : Point2(0, 0);
        auto w = [&](const Point2& q) { return view_->sheetToWidget(q + off); };
        switch (pr.kind) {
            case drawing::PrimitiveKind::Line:
            case drawing::PrimitiveKind::Polyline: {
                QPainterPath path;
                for (size_t i = 0; i < pr.points.size(); ++i) i == 0 ? path.moveTo(w(pr.points[i])) : path.lineTo(w(pr.points[i]));
                if (pr.closed) path.closeSubpath();
                p.drawPath(path);
                break;
            }
            case drawing::PrimitiveKind::Circle:
            case drawing::PrimitiveKind::Arc: {
                const double r = pr.radius * view_->zoom();
                p.drawEllipse(w(pr.center), r, r);
                break;
            }
            case drawing::PrimitiveKind::Text: {
                size_t chars = 0;
                for (unsigned char ch : pr.text) chars += (ch & 0xC0) != 0x80;
                const QPointF a = w(pr.position), b = w(pr.position + Point2(0.7 * pr.height * double(chars), pr.height));
                p.drawLine(a, QPointF(b.x(), a.y()));
                break;
            }
            case drawing::PrimitiveKind::Image: break;
        }
    }
    if (dragging_ && endDrag_ && m->leaderEnd) {
        const QPointF c = view_->sheetToWidget(*m->leaderEnd + dragDelta_);
        p.drawEllipse(c, 4.0, 4.0);
        p.drawLine(view_->sheetToWidget(m->anchor), c);
    }
}

std::string SheetMarkTool::hiddenRole() const {
    if (!dragging_ || endDrag_) return {};
    const drawing::MarkPlacement* m = placement(selected_);
    return m && !m->roles.empty() ? m->roles.front() : std::string();
}

}
