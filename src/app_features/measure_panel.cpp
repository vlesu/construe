// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/measure_panel.h"

#include "app_features/panel_model.h"
#include "app_widgets/captions.h"
#include "app_widgets/icons.h"
#include "app_widgets/messages.h"
#include "app_widgets/selection_field_api.h"
#include "app_widgets/theme.h"
#include "app_view/view.h"
#include "base_util/number_format.h"
#include "api_drawing/drawings.h"
#include "api_drawing/drawing_types.h"
#include "api_drawing/presentation.h"
#include "api_geometry/geometry.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>

#include <cmath>
#include <numbers>

namespace construe::app {

namespace {

QString num(double v) { return QString::fromStdString(localizeNumber(fixedTrimmed(v, MEASURE_DIGITS))); }
QString pointText(const Point3& p) { return QString("%1; %2; %3").arg(num(p.x())).arg(num(p.y())).arg(num(p.z())); }

class MeasureArrow : public QWidget {
public:
    MeasureArrow(View* view, const std::optional<std::array<Point3, 2>>& span) : QWidget(view), view_(view), span_(span) {
        setObjectName("measureArrow");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_TranslucentBackground);
        hide();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (!span_) return;
        auto P = [&](const Point3& p) { return view_->camera().project(QVector3D(float(p.x()), float(p.y()), float(p.z()))); };
        const QPointF a = P((*span_)[0]), b = P((*span_)[1]);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPen pen(COLOR_MANIP.color, MEASURE_ARROW_WIDTH_PX);
        p.setPen(pen);
        p.drawLine(a, b);
        const QPointF d = b - a;
        const double len = std::hypot(d.x(), d.y());
        if (len < 2.0 * MEASURE_ARROW_HEAD_PX) return;
        const QPointF u = d / len, n(-u.y(), u.x());
        const double h = MEASURE_ARROW_HEAD_PX, w = h * std::tan(20.0 * std::numbers::pi / 180);
        p.setBrush(COLOR_MANIP.color);
        for (const auto& [tip, dir] : {std::pair{b, u}, std::pair{a, -u}}) {
            QPainterPath head;
            head.moveTo(tip);
            head.lineTo(tip - dir * h + n * w);
            head.lineTo(tip - dir * h - n * w);
            head.closeSubpath();
            p.drawPath(head);
        }
    }

private:
    View* view_;
    const std::optional<std::array<Point3, 2>>& span_;
};

}

QString measureItemText(const std::string& kind, double value) {
    return text("ui.measure." + kind, {{"value", num(kind == "angle" ? value * 180 / std::numbers::pi : value)}});
}

MeasurePanel::MeasurePanel(PanelModel& model, View* view) : QFrame(view), model_(model), view_(view) {
    setObjectName("measurePanel");
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(8, 6, 4, 6);
    text_ = new QLabel(this);
    text_->setObjectName("measureText");
    text_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(text_, 1, Qt::AlignTop);
    close_ = new QToolButton(this);
    close_->setObjectName("measureClose");
    close_->setText(QString::fromUtf8("✕"));
    close_->setToolTip(txt("ui.measure.close"));
    close_->setAutoRaise(true);
    lay->addWidget(close_, 0, Qt::AlignTop);
    connect(close_, &QToolButton::clicked, this, &QWidget::hide);
    arrow_ = new MeasureArrow(view_, span_);
    connect(view_, &View::cameraChanged, arrow_, [this] {
        arrow_->setGeometry(view_->rect());
        arrow_->update();
    });
    connect(view_, &View::selectionChanged, this, [this] {
        if (isVisible()) refresh();
    });
    model_.onRegenerated(this, [this] {
        if (isVisible()) refresh();
    });
    hide();
}

void MeasurePanel::open() {
    show();
    raise();
    refresh();
}

std::optional<std::string> measureRefOf(const PickTarget& t, bool assembly) {
    using K = PickTarget::Kind;
    switch (t.kind) {
        case K::Face:
        case K::Edge:
        case K::Vertex: {
            std::string name = t.name;
            if (const auto slash = t.body.rfind('/'); slash != std::string::npos && assembly) {
                const std::string path = t.body.substr(0, slash);
                if (name.rfind(path + "/", 0) != 0) name = path + "/" + name;
            }
            return name;
        }
        case K::Plane:
            if (!t.body.empty() || csysPartOf(t.name)) return std::nullopt;
            return t.name;
        case K::Origin:
            if (!t.body.empty()) return std::nullopt;
            if (t.name == "origin") return t.name;
            return refPointOf(t.name);
        case K::Axis:
            if (!t.body.empty() || csysPartOf(t.name) || paramCurveOf(t.name)) return std::nullopt;
            return t.name;
        case K::SketchEntity:
            if (t.body.empty() || assembly) return std::nullopt;
            return t.body + ":" + t.name;
        default: return std::nullopt;
    }
}

namespace {

QString unmeasuredCaption(const api::Session& s, const PickTarget& t) {
    using K = PickTarget::Kind;
    std::string ref = t.name;
    if (t.kind == K::Region) ref = t.body;
    else if (t.kind == K::SketchEntity && !t.body.empty()) ref = t.body + ":" + t.name;
    else if (const auto c = csysPartOf(t.name)) ref = c->csys;
    else if (const auto pc = paramCurveOf(t.name)) ref = *pc;
    else if (const auto rp = refPointOf(t.name)) ref = *rp;
    if (ref.empty()) return txt("ui.common.object2");
    return objectCaption(s, ref, CaptionStyle::List);
}

}

MeasureView measureSelection(const api::Session& s, const std::vector<PickTarget>& selection, bool assembly) {
    MeasureView v;
    std::vector<std::string> refs;
    for (const auto& t : selection) {
        if (const auto r = measureRefOf(t, assembly)) refs.push_back(*r);
        else v.lines << text("ui.measure.unmeasured", {{"object", unmeasuredCaption(s, t)}});
    }
    if (refs.empty() && !v.lines.isEmpty()) return v;
    if (refs.empty() || refs.size() > 2) {
        v.lines << txt("ui.measure.hint");
    } else if (auto r = api_geometry::of(s).measure(refs, api::StateRef::final()); !r) {
        v.lines << errorText(r.error());
    } else if (r->empty()) {
        v.lines << txt("ui.measure.nothing");
    } else {
        for (const auto& m : *r) {
            if ((m.kind == "distance" || m.kind == "bodyDistance") && m.span && !v.span) v.span = m.span;
            if (m.kind == "point" || m.kind == "centroid") v.lines << text("ui.measure." + m.kind, {{"value", pointText(m.point.value_or(Point3::Zero()))}});
            else v.lines << measureItemText(m.kind, m.value);
        }
    }
    return v;
}

void MeasurePanel::refresh() {
    const MeasureView v = measureSelection(model_.session(), {view_->selection().begin(), view_->selection().end()}, model_.doc()->active().isAssembly());
    const QStringList& lines = v.lines;
    span_ = v.span;
    text_->setText(lines.join("\n"));
    adjustSize();
    move(MEASURE_PANEL_MARGIN_PX, MEASURE_PANEL_MARGIN_PX);
    arrow_->setGeometry(view_->rect());
    arrow_->setVisible(span_.has_value());
    arrow_->update();
    raise();
}

std::optional<std::array<Point3, 2>> MeasurePanel::arrowSpan() const {
    return arrow_->isHidden() ? std::nullopt : span_;
}

void MeasurePanel::hideEvent(QHideEvent* e) {
    arrow_->hide();
    QFrame::hideEvent(e);
}

SheetMeasurePanel::SheetMeasurePanel(PanelModel& model, QWidget* view) : QFrame(view), model_(model) {
    setObjectName("sheetMeasurePanel");
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(8, 6, 4, 6);
    text_ = new QLabel(this);
    text_->setObjectName("measureText");
    text_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(text_, 1, Qt::AlignTop);
    close_ = new QToolButton(this);
    close_->setObjectName("measureClose");
    close_->setText(QString::fromUtf8("✕"));
    close_->setToolTip(txt("ui.measure.close"));
    close_->setAutoRaise(true);
    lay->addWidget(close_, 0, Qt::AlignTop);
    hide();
}

void SheetMeasurePanel::showFor(const std::string& sheetId, const std::string& viewId, const std::vector<doc::DimensionRef>& refs) {
    QStringList lines;
    if (refs.empty()) {
        lines << txt("ui.measure.sheetHint");
    } else if (auto r = api_drawing::drawingsOf(model_.session()).measureView(sheetId, viewId, refs); !r) {
        lines << errorText(r.error());
    } else if (r->empty()) {
        lines << txt("ui.measure.nothing");
    } else {
        for (const auto& m : *r) lines << measureItemText(m.kind, m.value);
    }
    text_->setText(lines.join("\n"));
    adjustSize();
    move(MEASURE_PANEL_MARGIN_PX, MEASURE_PANEL_MARGIN_PX);
    show();
    raise();
}

}
