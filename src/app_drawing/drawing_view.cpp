// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/drawing_view.h"
#include "app_widgets/session_log_api.h"

#include "app_widgets/keys.h"
#include "app_drawing/sheet_print.h"
#include "app_widgets/theme.h"

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::app {

namespace {
constexpr double FIT_MARGIN_PX = 24;
constexpr double ZOOM_MIN = 0.05, ZOOM_MAX = 200;
constexpr double MIN_PEN_PX = 1.0;

std::string viewOfRole(const std::string& role) {
    if (role.rfind("view:", 0) != 0) return {};
    const auto e = role.find(':', 5);
    return role.substr(5, e == std::string::npos ? std::string::npos : e - 5);
}
std::string itemOfRole(const std::string& role) {
    if (role.rfind("view:", 0) != 0) return {};
    const auto a = role.find(':', 5);
    if (a == std::string::npos || role.compare(a + 1, 1, "@") != 0) return {};
    const auto b = role.find(':', a + 2);
    return role.substr(5, a - 5) + "|" + role.substr(a + 2, b == std::string::npos ? std::string::npos : b - a - 2);
}
}

DrawingView::DrawingView(QWidget* parent) : QWidget(parent) {
    setObjectName("drawingView");
    setAutoFillBackground(false);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}

void DrawingView::setGraphics(drawing::SheetGraphics g) {
    const bool sizeChanged = g.width != g_.width || g.height != g_.height;
    g_ = std::move(g);
    textPaths_.assign(g_.primitives.size(), QPainterPath());
    images_.assign(g_.primitives.size(), QImage());
    for (size_t i = 0; i < g_.primitives.size(); ++i) {
        if (g_.primitives[i].kind == drawing::PrimitiveKind::Text) textPaths_[i] = sheetTextPath(g_.primitives[i]);
        if (g_.primitives[i].kind == drawing::PrimitiveKind::Image && g_.primitives[i].image) images_[i] = rasterQImage(*g_.primitives[i].image);
    }
    viewBoxes_.clear();
    itemBoxes_.clear();
    for (const auto& p : g_.primitives) {
        if (const std::string item = itemOfRole(p.role); !item.empty()) {
            auto it = std::find_if(itemBoxes_.begin(), itemBoxes_.end(), [&](const auto& b) { return b.first == item; });
            if (it == itemBoxes_.end()) it = itemBoxes_.insert(itemBoxes_.end(), {item, Eigen::AlignedBox2d()});
            for (const auto& q : p.points) it->second.extend(q);
            if (p.kind == drawing::PrimitiveKind::Circle || p.kind == drawing::PrimitiveKind::Arc) {
                it->second.extend(p.center + Point2(p.radius, p.radius));
                it->second.extend(p.center - Point2(p.radius, p.radius));
            }
        }
        const std::string v = viewOfRole(p.role);
        if (v.empty()) continue;
        auto it = std::find_if(viewBoxes_.begin(), viewBoxes_.end(), [&](const auto& b) { return b.first == v; });
        if (it == viewBoxes_.end()) it = viewBoxes_.insert(viewBoxes_.end(), {v, Eigen::AlignedBox2d()});
        for (const auto& q : p.points) it->second.extend(q);
        if (p.kind == drawing::PrimitiveKind::Circle || p.kind == drawing::PrimitiveKind::Arc) {
            it->second.extend(p.center + Point2(p.radius, p.radius));
            it->second.extend(p.center - Point2(p.radius, p.radius));
        }
    }
    if (sizeChanged || !fitted_) fitSheet();
    update();
}

Eigen::AlignedBox2d DrawingView::viewRect(const std::string& viewId) const {
    for (const auto& [id, b] : viewBoxes_)
        if (id == viewId && !b.isEmpty())
            return Eigen::AlignedBox2d(b.min() - Point2(VIEW_PICK_MARGIN_MM, VIEW_PICK_MARGIN_MM),
                                       b.max() + Point2(VIEW_PICK_MARGIN_MM, VIEW_PICK_MARGIN_MM));
    return {};
}

std::string DrawingView::viewAt(const Point2& p) const {
    for (auto it = viewBoxes_.rbegin(); it != viewBoxes_.rend(); ++it)
        if (const auto r = viewRect(it->first); !r.isEmpty() && r.contains(p)) return it->first;
    return {};
}

std::string DrawingView::cutItemAt(const Point2& p) const {
    for (auto it = itemBoxes_.rbegin(); it != itemBoxes_.rend(); ++it) {
        if (it->second.isEmpty()) continue;
        const Eigen::AlignedBox2d r(it->second.min() - Point2(VIEW_PICK_MARGIN_MM, VIEW_PICK_MARGIN_MM),
                                    it->second.max() + Point2(VIEW_PICK_MARGIN_MM, VIEW_PICK_MARGIN_MM));
        if (r.contains(p)) return it->first;
    }
    return {};
}

std::vector<std::string> DrawingView::viewsAt(const Point2& p) const {
    std::vector<std::string> out;
    for (auto it = viewBoxes_.rbegin(); it != viewBoxes_.rend(); ++it)
        if (const auto r = viewRect(it->first); !r.isEmpty() && r.contains(p)) out.push_back(it->first);
    return out;
}

void DrawingView::setOverlay(std::vector<drawing::Primitive> prims) {
    overlay_ = std::move(prims);
    update();
}

void DrawingView::setSelectedView(const std::string& viewId) {
    if (selected_ == viewId && selection_.size() == (viewId.empty() ? 0u : 1u)) return;
    selected_ = viewId;
    selection_.clear();
    if (!viewId.empty()) selection_.push_back(viewId);
    traceAction(viewId.empty() ? QString("sheet view selection cleared") : "sheet view selected " + QString::fromStdString(viewId));
    update();
}

void DrawingView::toggleSelectedView(const std::string& viewId) {
    if (viewId.empty()) return;
    const auto it = std::find(selection_.begin(), selection_.end(), viewId);
    if (it != selection_.end()) selection_.erase(it);
    else selection_.push_back(viewId);
    selected_ = selection_.empty() ? std::string() : selection_.back();
    traceAction("sheet view selection toggled " + QString::fromStdString(viewId));
    update();
}

void DrawingView::setSelectedViews(const std::vector<std::string>& ids) {
    selection_.clear();
    for (const auto& id : ids)
        if (!id.empty() && std::find(selection_.begin(), selection_.end(), id) == selection_.end()) selection_.push_back(id);
    selected_ = selection_.empty() ? std::string() : selection_.back();
    traceAction("sheet views selected " + QString::number(int(selection_.size())));
    update();
}

std::vector<std::string> DrawingView::viewsInside(const Point2& a, const Point2& b) const {
    const Eigen::AlignedBox2d band(Point2(std::min(a.x(), b.x()), std::min(a.y(), b.y())), Point2(std::max(a.x(), b.x()), std::max(a.y(), b.y())));
    std::vector<std::string> out;
    for (const auto& [id, box] : viewBoxes_)
        if (!box.isEmpty() && band.contains(box)) out.push_back(id);
    return out;
}

Eigen::AlignedBox2d DrawingView::rolesBox(const std::vector<std::string>& roles) const {
    Eigen::AlignedBox2d box;
    for (size_t i = 0; i < g_.primitives.size(); ++i) {
        const auto& p = g_.primitives[i];
        if (std::find(roles.begin(), roles.end(), p.role) == roles.end()) continue;
        for (const auto& q : p.points) box.extend(q);
        if (p.kind == drawing::PrimitiveKind::Circle || p.kind == drawing::PrimitiveKind::Arc) {
            box.extend(p.center + Point2(p.radius, p.radius));
            box.extend(p.center - Point2(p.radius, p.radius));
        }
        if (p.kind == drawing::PrimitiveKind::Text) {
            box.extend(p.position);
            if (i < textPaths_.size() && !textPaths_[i].isEmpty()) {
                const QRectF r = textPaths_[i].boundingRect();
                box.extend(Point2(r.left(), r.top()));
                box.extend(Point2(r.right(), r.bottom()));
            }
        }
    }
    return box;
}

void DrawingView::setGroupRoles(std::vector<std::string> roles) {
    if (roles == groupRoles_) return;
    groupRoles_ = std::move(roles);
    update();
}

void DrawingView::setGroupShift(const Point2& shift) {
    if (shift == groupShift_) return;
    groupShift_ = shift;
    update();
}

void DrawingView::selectAllViews() {
    lastBand_.reset();
    lastBandAdds_ = false;
    std::vector<std::string> all;
    for (const auto& [id, box] : viewBoxes_)
        if (!box.isEmpty()) all.push_back(id);
    setSelectedViews(all);
    emit viewsSelected();
}

void DrawingView::fitSheet() {
    if (g_.width <= 0 || g_.height <= 0 || width() <= 0 || height() <= 0) return;
    zoom_ = std::min((width() - 2 * FIT_MARGIN_PX) / g_.width, (height() - 2 * FIT_MARGIN_PX) / g_.height);
    zoom_ = std::clamp(zoom_, ZOOM_MIN, ZOOM_MAX);
    origin_ = QPointF((width() - g_.width * zoom_) / 2, (height() + g_.height * zoom_) / 2);
    fitted_ = true;
    update();
}

QPointF DrawingView::sheetToWidget(const Point2& p) const { return QPointF(origin_.x() + p.x() * zoom_, origin_.y() - p.y() * zoom_); }

QTransform DrawingView::sheetTransform() const { return app::sheetTransform(zoom_, origin_); }

Point2 DrawingView::widgetToSheet(const QPointF& p) const { return Point2((p.x() - origin_.x()) / zoom_, (origin_.y() - p.y()) / zoom_); }

void DrawingView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), COLOR_SHEET_MARGIN.color);
    if (g_.width <= 0) return;
    const QRectF sheet(sheetToWidget(Point2(0, g_.height)), sheetToWidget(Point2(g_.width, 0)));
    p.fillRect(sheet, COLOR_SHEET_PAPER.color);
    const QTransform toWidget = sheetTransform();
    auto dragged = [&](const std::string& role) {
        if (!dragging_ || role.rfind("view:", 0) != 0) return false;
        if (!pressItem_.empty()) return itemOfRole(role) == pressItem_;
        for (const auto& v : dragGroupNow_)
            if (role.size() > v.size() + 5 && role.compare(5, v.size(), v) == 0 && role[5 + v.size()] == ':') return true;
        return false;
    };
    const std::string hidden = tool_ ? tool_->hiddenRole() : std::string();
    for (size_t i = 0; i < g_.primitives.size(); ++i) {
        const auto& pr = g_.primitives[i];
        if (!hidden.empty() && pr.role == hidden) continue;
        if (pr.penOnly) continue;
        const Point2 off = dragged(pr.role) ? dragDelta_ : Point2(0, 0);
        auto W = [&](const Point2& q) { return sheetToWidget(q + off); };
        const QColor ink = pr.local ? COLOR_DRAWING_LOCAL.color : screenSheetInk(primitiveColor(pr));
        if (paintSheetPrimitive(p, pr, zoom_, W, SheetInk{ink, MIN_PEN_PX, Qt::BevelJoin})) continue;
        switch (pr.kind) {
            case drawing::PrimitiveKind::Image: {
                if (images_[i].isNull() || pr.points.size() < 2) break;
                p.save();
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                p.drawImage(QRectF(W(Point2(pr.points[0].x(), pr.points[1].y())), W(Point2(pr.points[1].x(), pr.points[0].y()))), images_[i]);
                p.restore();
                break;
            }
            case drawing::PrimitiveKind::Text: {
                if (!textPaths_[i].isEmpty()) {
                    p.fillPath(toWidget.map(textPaths_[i].translated(off.x(), off.y())), screenSheetInk(primitiveColor(pr)));
                    break;
                }
                QFont f = font();
                f.setPixelSize(std::max(1, int(std::lround(pr.height * zoom_))));
                p.setFont(f);
                p.setPen(ink);
                p.save();
                p.translate(W(pr.position));
                p.rotate(-pr.angle * 180 / std::numbers::pi);
                p.drawText(QPointF(0, 0), QString::fromStdString(pr.text));
                p.restore();
                break;
            }
            default: break;
        }
    }
    if (!hoverRoles_.empty() || !hoverView_.empty()) {
        const QColor hc = COLOR_LIST_HOVER.color;
        for (size_t i = 0; i < g_.primitives.size(); ++i) {
            const auto& pr = g_.primitives[i];
            if (std::find(hoverRoles_.begin(), hoverRoles_.end(), pr.role) == hoverRoles_.end()) continue;
            auto W = [&](const Point2& q) { return sheetToWidget(q); };
            if (pr.kind == drawing::PrimitiveKind::Text && i < textPaths_.size() && !textPaths_[i].isEmpty()) p.fillPath(toWidget.map(textPaths_[i]), hc);
            else paintSheetPrimitive(p, pr, zoom_, W, SheetInk{hc, 2.0, Qt::BevelJoin});
        }
        if (const auto r = viewRect(hoverView_); !hoverView_.empty() && !r.isEmpty()) {
            QPen pen(hc);
            pen.setWidthF(2);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(sheetToWidget(Point2(r.min().x(), r.max().y())), sheetToWidget(Point2(r.max().x(), r.min().y()))));
        }
    }
    if (!errorPlace_.empty()) {
        const QColor ec = COLOR_ERROR_PLACE.color;
        auto W = [&](const Point2& q) { return sheetToWidget(q); };
        for (size_t i = 0; i < g_.primitives.size(); ++i) {
            const auto& pr = g_.primitives[i];
            if (std::find(errorPlace_.roles.begin(), errorPlace_.roles.end(), pr.role) == errorPlace_.roles.end()) continue;
            if (pr.kind == drawing::PrimitiveKind::Text && i < textPaths_.size() && !textPaths_[i].isEmpty()) p.fillPath(toWidget.map(textPaths_[i]), ec);
            else paintSheetPrimitive(p, pr, zoom_, W, SheetInk{ec, double(ERROR_PLACE_HOVER_WIDTH_PX), Qt::BevelJoin});
        }
        QPen pen(ec, ERROR_PLACE_HOVER_WIDTH_PX, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        for (const auto& v : errorPlace_.frames)
            if (const auto r = viewRect(v); !r.isEmpty())
                p.drawRect(QRectF(sheetToWidget(Point2(r.min().x(), r.max().y())), sheetToWidget(Point2(r.max().x(), r.min().y()))));
        const double h = ERROR_PLACE_POINT_PX / 2.0;
        for (const auto& c : errorPlace_.crosses) {
            const QPointF s0 = sheetToWidget(c);
            p.drawLine(s0 + QPointF(-h, -h), s0 + QPointF(h, h));
            p.drawLine(s0 + QPointF(-h, h), s0 + QPointF(h, -h));
        }
    }
    const bool viewGroupDrag = dragging_ && pressItem_.empty() && std::find(selection_.begin(), selection_.end(), pressView_) != selection_.end();
    const Point2 gs = viewGroupDrag ? dragDelta_ : groupShift_;
    if (!groupRoles_.empty()) {
        const QColor sc = COLOR_SELECTED.color;
        auto W = [&](const Point2& q) { return sheetToWidget(q + gs); };
        for (size_t i = 0; i < g_.primitives.size(); ++i) {
            const auto& pr = g_.primitives[i];
            if (std::find(groupRoles_.begin(), groupRoles_.end(), pr.role) == groupRoles_.end()) continue;
            if (pr.kind == drawing::PrimitiveKind::Text && i < textPaths_.size() && !textPaths_[i].isEmpty()) p.fillPath(toWidget.map(textPaths_[i].translated(gs.x(), gs.y())), sc);
            else paintSheetPrimitive(p, pr, zoom_, W, SheetInk{sc, 1.5, Qt::BevelJoin});
        }
    }
    for (const auto& pr : overlay_) {
        const bool guide = pr.role == "hover" && pr.lineType == drawing::LineType::Dashed;
        QPen pen(pr.role == "hover" ? COLOR_HOVER.color : COLOR_SELECTED.color);
        pen.setWidthF(guide ? 1.0 : 1.5);
        if (guide) pen.setStyle(Qt::DashLine);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        if (pr.kind == drawing::PrimitiveKind::Line && pr.points.size() == 2) p.drawLine(sheetToWidget(pr.points[0]), sheetToWidget(pr.points[1]));
        if (pr.kind == drawing::PrimitiveKind::Circle) p.drawEllipse(sheetToWidget(pr.center), pr.radius * zoom_, pr.radius * zoom_);
    }
    for (const auto& sv : selection_) {
        const auto r = viewRect(sv);
        if (r.isEmpty()) continue;
        const Point2 off = dragging_ && pressItem_.empty() && std::find(dragGroupNow_.begin(), dragGroupNow_.end(), sv) != dragGroupNow_.end() ? dragDelta_ : groupShift_;
        QPen pen(COLOR_SELECTED.color);
        pen.setWidthF(1.5);
        pen.setStyle(Qt::DashLine);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(sheetToWidget(Point2(r.min().x(), r.max().y()) + off), sheetToWidget(Point2(r.max().x(), r.min().y()) + off)));
    }
    if (banding_) {
        QPen pen(COLOR_SELECTED.color);
        pen.setWidthF(1.0);
        pen.setStyle(Qt::DashLine);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(QPointF(pressAt_), QPointF(bandTo_)).normalized());
    }
    if (tool_) tool_->paint(p);
    if (!snapHint_.isEmpty()) {
        p.setPen(COLOR_HOVER.color);
        p.setFont(font());
        p.drawText(sheetToWidget(snapHintAt_) + QPointF(SNAP_HINT_OFFSET_PX, SNAP_HINT_OFFSET_PX + p.fontMetrics().ascent()), snapHint_);
    }
}

void DrawingView::setSnapHint(const QString& text, const Point2& at) {
    if (text == snapHint_ && (text.isEmpty() || at == snapHintAt_)) return;
    snapHint_ = text;
    snapHintAt_ = at;
    update();
}

void DrawingView::setErrorPlace(ErrorPlace place) {
    if (place.roles == errorPlace_.roles && place.frames == errorPlace_.frames && place.crosses == errorPlace_.crosses) return;
    errorPlace_ = std::move(place);
    update();
}

void DrawingView::setListHover(std::vector<std::string> roles, std::string viewId) {
    if (roles == hoverRoles_ && viewId == hoverView_) return;
    hoverRoles_ = std::move(roles);
    hoverView_ = std::move(viewId);
    update();
}

double DrawingView::wheelZoomFactor(int deltaY, bool invert) {
    return std::pow(ZOOM_STEP_FACTOR, (invert ? -1 : 1) * deltaY / 120.0);
}

void DrawingView::wheelEvent(QWheelEvent* e) {
    const double k = wheelZoomFactor(e->angleDelta().y(), invertWheel_);
    const double nz = std::clamp(zoom_ * k, ZOOM_MIN, ZOOM_MAX);
    const Point2 at = widgetToSheet(e->position());
    zoom_ = nz;
    const QPointF w = sheetToWidget(at);
    origin_ += e->position() - w;
    update();
    e->accept();
}

void DrawingView::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::MiddleButton) {
        panning_ = true;
        panFrom_ = e->position().toPoint();
        e->accept();
        return;
    }
    if (e->button() == Qt::LeftButton) {
        setFocus(Qt::MouseFocusReason);
        clickModifiers_ = e->modifiers();
        inputModifiers_ = e->modifiers();
        if (!doublePress_ && pressFilter_ && pressFilter_(widgetToSheet(e->position()), e->position().toPoint(), e->modifiers())) {
            e->accept();
            return;
        }
        if (tool_ && tool_->press(widgetToSheet(e->position()))) {
            toolGesture_ = true;
            e->accept();
            return;
        }
        leftDown_ = true;
        dragging_ = false;
        banding_ = false;
        pressAt_ = e->position().toPoint();
        pressView_ = toolActive_ ? std::string() : viewAt(widgetToSheet(e->position()));
        pressItem_ = pressView_.empty() ? std::string() : cutItemAt(widgetToSheet(e->position()));
        dragDelta_ = Point2(0, 0);
        e->accept();
        return;
    }
    QWidget::mousePressEvent(e);
}

void DrawingView::mouseMoveEvent(QMouseEvent* e) {
    if (panning_) {
        const QPoint p = e->position().toPoint();
        origin_ += QPointF(p - panFrom_);
        panFrom_ = p;
        update();
        return;
    }
    inputModifiers_ = e->modifiers();
    if (!leftDown_ && !toolGesture_) {
        lastHover_ = widgetToSheet(e->position());
        emit sheetHovered(*lastHover_);
    } else {
        lastHover_.reset();
    }
    if (tool_ && (toolGesture_ || !leftDown_)) {
        tool_->move(widgetToSheet(e->position()), toolGesture_);
        return;
    }
    if (leftDown_ && pressView_.empty() && !toolActive_) {
        const QPoint p = e->position().toPoint();
        if (!banding_ && (p - pressAt_).manhattanLength() > DRAG_THRESHOLD_PX) banding_ = true;
        if (banding_) {
            bandTo_ = p;
            update();
        }
        return;
    }
    if (leftDown_ && !pressView_.empty()) {
        const QPoint p = e->position().toPoint();
        if (!dragging_ && (p - pressAt_).manhattanLength() > DRAG_THRESHOLD_PX) {
            dragging_ = true;
            dragGroupNow_ = dragGroup_ ? dragGroup_(pressView_) : std::vector<std::string>{};
            if (std::find(dragGroupNow_.begin(), dragGroupNow_.end(), pressView_) == dragGroupNow_.end()) dragGroupNow_.push_back(pressView_);
        }
        if (dragging_) {
            const Point2 d = widgetToSheet(p) - widgetToSheet(pressAt_);
            dragDelta_ = constrain_ ? constrain_(pressView_, d) : d;
            update();
        }
    }
}

void DrawingView::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && doubleClick_ && doubleClick_(widgetToSheet(e->position()))) {
        e->accept();
        return;
    }
    doublePress_ = true;
    mousePressEvent(e);
    doublePress_ = false;
}

void DrawingView::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::MiddleButton) panning_ = false;
    if (e->button() == Qt::LeftButton) inputModifiers_ = e->modifiers();
    if (e->button() == Qt::LeftButton && toolGesture_) {
        toolGesture_ = false;
        if (tool_) tool_->release(widgetToSheet(e->position()));
        return;
    }
    if (e->button() != Qt::LeftButton || !leftDown_) return;
    leftDown_ = false;
    if (banding_) {
        banding_ = false;
        const Point2 a = widgetToSheet(QPointF(pressAt_)), b = widgetToSheet(e->position());
        const auto inside = viewsInside(a, b);
        lastBand_ = Eigen::AlignedBox2d(Point2(std::min(a.x(), b.x()), std::min(a.y(), b.y())), Point2(std::max(a.x(), b.x()), std::max(a.y(), b.y())));
        lastBandAdds_ = e->modifiers() & Qt::ControlModifier;
        std::vector<std::string> ids;
        if (lastBandAdds_) ids = selection_;
        ids.insert(ids.end(), inside.begin(), inside.end());
        setSelectedViews(ids);
        emit viewsSelected();
        return;
    }
    if (dragging_) {
        dragging_ = false;
        const Point2 d = dragDelta_;
        dragDelta_ = Point2(0, 0);
        update();
        if (!pressItem_.empty()) {
            const auto bar = pressItem_.find('|');
            emit cutItemDragged(QString::fromStdString(pressItem_.substr(0, bar)), QString::fromStdString(pressItem_.substr(bar + 1)), d);
        } else {
            emit viewDragged(QString::fromStdString(pressView_), d);
        }
        return;
    }
    clickModifiers_ = e->modifiers();
    emit sheetClicked(widgetToSheet(e->position()));
}

void DrawingView::contextMenuEvent(QContextMenuEvent* e) { emit contextRequested(widgetToSheet(e->pos()), e->globalPos()); }

void DrawingView::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Shift) modifiersChanged(e->modifiers() | Qt::ShiftModifier);
    if (e->key() == Qt::Key_Control) modifiersChanged(e->modifiers() | Qt::ControlModifier);
    if (deleteSource_ && isDeleteKey(e)) {
        runDelete(*deleteSource_, {});
        e->accept();
        return;
    }
    if (tool_ && tool_->key(isDeleteKey(e) ? int(Qt::Key_Delete) : e->key())) {
        e->accept();
        return;
    }
    if (e->matches(QKeySequence::SelectAll) && !toolActive_) {
        selectAllViews();
        e->accept();
        return;
    }
    if (e->key() == Qt::Key_Escape) {
        emit escapePressed();
        e->accept();
        return;
    }
    QWidget::keyPressEvent(e);
}

void DrawingView::keyReleaseEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Shift) modifiersChanged(e->modifiers() & ~Qt::KeyboardModifiers(Qt::ShiftModifier));
    if (e->key() == Qt::Key_Control) modifiersChanged(e->modifiers() & ~Qt::KeyboardModifiers(Qt::ControlModifier));
    QWidget::keyReleaseEvent(e);
}

void DrawingView::modifiersChanged(Qt::KeyboardModifiers m) {
    const bool changed = inputModifiers_.testFlag(Qt::ShiftModifier) != m.testFlag(Qt::ShiftModifier) ||
                         inputModifiers_.testFlag(Qt::ControlModifier) != m.testFlag(Qt::ControlModifier);
    inputModifiers_ = m;
    if (!changed || !lastHover_ || leftDown_ || toolGesture_ || panning_) return;
    const Point2 at = *lastHover_;
    emit sheetHovered(at);
    if (tool_) tool_->move(at, false);
}

void DrawingView::resizeEvent(QResizeEvent*) { fitSheet(); }

}
