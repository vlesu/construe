// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_editor.h"

#include "sketch/data.h"

#include <QPainter>
#include <QPolygonF>
#include <QTransform>

namespace construe::app {

const QImage* SketchEditor::underlayPicture() const {
    const auto* d = data();
    if (!d || !d->underlay) return nullptr;
    if (underlayKey_ == d->underlay || (underlayKey_ && underlayKey_->bytes == d->underlay->bytes)) {
        underlayKey_ = d->underlay;
        return underlayImage_.isNull() ? nullptr : &underlayImage_;
    }
    underlayKey_ = d->underlay;
    const std::string& b = d->underlay->bytes;
    if (!underlayImage_.loadFromData(reinterpret_cast<const uchar*>(b.data()), int(b.size()))) underlayImage_ = QImage();
    return underlayImage_.isNull() ? nullptr : &underlayImage_;
}

std::optional<std::array<QPointF, 4>> SketchEditor::underlayScreenQuad() const {
    const auto* d = data();
    if (!d || !d->underlay || !d->underlay->visible) return std::nullopt;
    const QImage* img = underlayPicture();
    if (!img || img->width() <= 0) return std::nullopt;
    const auto& u = *d->underlay;
    const double h = u.width * img->height() / img->width();
    return std::array<QPointF, 4>{toScreen(Point2(u.x, u.y)), toScreen(Point2(u.x + u.width, u.y)),
                                  toScreen(Point2(u.x + u.width, u.y + h)), toScreen(Point2(u.x, u.y + h))};
}

void SketchEditor::paintUnderlay(QPainter& p) const {
    const auto q = underlayScreenQuad();
    const QImage* img = underlayPicture();
    if (!q || !img) return;
    const QPolygonF from(QRectF(0, 0, img->width(), img->height()));
    QPolygonF to;
    to << (*q)[3] << (*q)[2] << (*q)[1] << (*q)[0];
    QTransform t;
    if (!QTransform::quadToQuad(QPolygonF(QList<QPointF>{from[0], from[1], from[2], from[3]}), to, t)) return;
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setOpacity(data()->underlay->opacity);
    p.setTransform(t, true);
    p.drawImage(QPointF(0, 0), *img);
    p.restore();
}

void SketchEditor::startUnderlayPoints(std::function<void(int)> progress, std::function<void(const Point2&, const Point2&)> done,
                                       std::function<void()> cancelled) {
    underlayPick_ = UnderlayPick{{}, std::move(progress), std::move(done), std::move(cancelled)};
    view_.update();
}

void SketchEditor::cancelUnderlayPoints() {
    if (!underlayPick_) return;
    auto c = std::move(underlayPick_->cancelled);
    underlayPick_.reset();
    view_.update();
    (void)c;
}

bool SketchEditor::underlayPointPress(const QPointF& at) {
    if (!underlayPick_) return false;
    const auto l = toLocal(at);
    if (!l) return true;
    underlayPick_->points.push_back(*l);
    if (underlayPick_->points.size() < 2) {
        if (underlayPick_->progress) underlayPick_->progress(1);
        return true;
    }
    auto pick = std::move(*underlayPick_);
    underlayPick_.reset();
    if (pick.done) pick.done(pick.points[0], pick.points[1]);
    view_.update();
    return true;
}

}
