// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_editor.h"
#include "api_sketch/sketch.h"

#include "app_widgets/theme.h"

#include <QPainter>
#include <QPainterPath>

#include <cmath>
#include <numbers>

namespace construe::app {

namespace {

std::optional<Point2> pointAt(const api::SketchState& st, const std::string& id) {
    auto it = st.result.state.points.find(id);
    if (it == st.result.state.points.end()) return std::nullopt;
    return it->second;
}

}

std::optional<Point2> SketchEditor::shownPoint(const std::string& id) const {
    if (dragState_) return pointAt(*dragState_, id);
    return state_ ? pointAt(*state_, id) : std::nullopt;
}

void SketchEditor::updateFreedom() {
    std::string pid;
    const auto* d = data();
    if (state_ && d && tool_ == Tool::Select && !dragging_ && !pressed_ && !isWiggling() && !inlineEdit_.isOpen() &&
        hover_.kind == Hit::Kind::Point)
        if (const auto* e = d->findEntity(hover_.id); e && e->type == sketch::EntityType::Point) pid = hover_.id;
    const uint64_t rev = state_ ? state_->revision : 0;
    if (pid == freedomPoint_ && (pid.empty() || rev == freedomRevision_)) return;
    const bool had = !freedomDirs_.empty();
    freedomPoint_ = pid;
    freedomRevision_ = rev;
    freedomDirs_.clear();
    if (!pid.empty())
        if (auto r = api_sketch::of(session_).sketchPointMotions(pid)) freedomDirs_ = *r;
    if (had || !freedomDirs_.empty()) view_.update();
}

void SketchEditor::paintFreedom(QPainter& p) const {
    if (freedomDirs_.empty() || !state_ || dragging_ || isWiggling()) return;
    const auto at = pointAt(*state_, freedomPoint_);
    if (!at) return;
    const QPointF c = toScreen(*at);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QColor color = COLOR_SK_UNDER.color;
    p.setPen(QPen(color, SK_LINE_PX, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(color);
    for (const Point2& u : freedomDirs_) {
        QPointF d = toScreen(*at + u) - c;
        const double len = std::hypot(d.x(), d.y());
        if (len < 1e-12) continue;
        d /= len;
        const QPointF a = c - d * FREEDOM_ARROW_PX, b = c + d * FREEDOM_ARROW_PX;
        p.drawLine(a, b);
        const QPointF n(-d.y(), d.x());
        for (const auto& [tip, dir] : {std::pair{b, d}, std::pair{a, -d}}) {
            QPainterPath head;
            head.moveTo(tip);
            head.lineTo(tip - dir * FREEDOM_HEAD_PX + n * (FREEDOM_HEAD_PX / 2));
            head.lineTo(tip - dir * FREEDOM_HEAD_PX - n * (FREEDOM_HEAD_PX / 2));
            head.closeSubpath();
            p.drawPath(head);
        }
    }
    p.restore();
}

void SketchEditor::startWiggle(const std::string& pointId) {
    stopWiggle();
    if (!state_ || dragging_) return;
    auto& s = session_;
    auto dirs = api_sketch::of(s).sketchPointMotions(pointId);
    if (!dirs || dirs->empty()) return;
    const auto at = pointAt(*state_, pointId);
    if (!at) return;
    const QPointF c = toScreen(*at);
    const auto side = toLocal(c + QPointF(WIGGLE_AMPLITUDE_PX, 0));
    if (!side) return;
    if (!api_sketch::of(s).sketchDragBegin(pointId, *at).ok()) return;
    Wiggle w;
    w.point = pointId;
    w.dirs = std::move(*dirs);
    w.origin = *at;
    w.amplitude = (*side - *at).norm();
    w.clock.start();
    wiggle_ = std::move(w);
    wiggleTrace_.clear();
    freedomDirs_.clear();
    freedomPoint_.clear();
    if (!wiggleTimer_) {
        wiggleTimer_ = new QTimer(this);
        wiggleTimer_->setInterval(WIGGLE_FRAME_MS);
        connect(wiggleTimer_, &QTimer::timeout, this, [this] { wiggleFrame(); });
    }
    wiggleTimer_->start();
}

void SketchEditor::wiggleFrame() {
    if (!wiggle_) return;
    const qint64 t = wiggle_->clock.elapsed();
    const size_t k = size_t(t / WIGGLE_PERIOD_MS);
    if (k >= wiggle_->dirs.size()) {
        stopWiggle();
        return;
    }
    const double phase = double(t % WIGGLE_PERIOD_MS) / WIGGLE_PERIOD_MS;
    const Point2 target = wiggle_->origin + wiggle_->dirs[k] * (wiggle_->amplitude * std::sin(2 * std::numbers::pi * phase));
    if (auto r = api_sketch::of(session_).sketchDragUpdate(target)) dragState_ = *r;
    if (const auto p = shownPoint(wiggle_->point)) wiggleTrace_.push_back(*p);
    view_.update();
}

void SketchEditor::stopWiggle() {
    if (!wiggle_) return;
    if (wiggleTimer_) wiggleTimer_->stop();
    wiggle_.reset();
    api_sketch::of(session_).sketchDragEnd(false);
    dragState_.reset();
    view_.update();
}

}
