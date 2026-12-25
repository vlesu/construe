// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_underlay_panel.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api/core.h"

#include "app_widgets/messages.h"
#include "app_sketch/sketch_editor.h"
#include "sketch/data.h"
#include "doc/model.h"

#include <QCheckBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

#include <cmath>

namespace construe::app {

namespace {

QString megabytes(size_t bytes) { return formatNumber(std::round(double(bytes) / (1 << 20) * 10) / 10); }

}

UnderlayPanel::UnderlayPanel(api::Session& session, SketchEditor& editor, bool testMode, QWidget* parent)
    : QDialog(parent, Qt::Tool), session_(session), editor_(editor), testMode_(testMode) {
    setObjectName("sketchUnderlayPanel");
    setWindowTitle(txt("ui.underlay.title"));
    auto* top = new QVBoxLayout(this);
    info_ = new QLabel;
    info_->setObjectName("underlayInfo");
    info_->setWordWrap(true);
    top->addWidget(info_);
    open_ = new QPushButton(txt("ui.underlay.open"));
    open_->setObjectName("underlayOpen");
    top->addWidget(open_);
    auto* form = new QFormLayout;
    visible_ = new QCheckBox(txt("ui.underlay.visible"));
    visible_->setObjectName("underlayVisible");
    form->addRow(QString(), visible_);
    auto* opRow = new QHBoxLayout;
    opacity_ = new QSlider(Qt::Horizontal);
    opacity_->setObjectName("underlayOpacity");
    opacity_->setRange(UNDERLAY_OPACITY_MIN_PERCENT, 100);
    opacity_->setSingleStep(UNDERLAY_OPACITY_STEP_PERCENT);
    opacity_->setPageStep(UNDERLAY_OPACITY_STEP_PERCENT * 2);
    opacityText_ = new QLabel;
    opacityText_->setObjectName("underlayOpacityText");
    opRow->addWidget(opacity_, 1);
    opRow->addWidget(opacityText_);
    form->addRow(txt("ui.underlay.opacity"), opRow);
    width_ = new QLineEdit;
    width_->setObjectName("underlayWidth");
    form->addRow(txt("ui.underlay.width"), width_);
    top->addLayout(form);
    scale_ = new QPushButton(txt("ui.underlay.scale"));
    scale_->setObjectName("underlayScale");
    top->addWidget(scale_);
    scaleHint_ = new QLabel;
    scaleHint_->setObjectName("underlayScaleHint");
    scaleHint_->setWordWrap(true);
    top->addWidget(scaleHint_);
    auto* distRow = new QHBoxLayout;
    distance_ = new QLineEdit;
    distance_->setObjectName("underlayDistance");
    apply_ = new QPushButton(txt("ui.underlay.apply"));
    apply_->setObjectName("underlayApply");
    distRow->addWidget(distance_, 1);
    distRow->addWidget(apply_);
    top->addLayout(distRow);
    auto* bottom = new QHBoxLayout;
    remove_ = new QPushButton(txt("ui.underlay.remove"));
    remove_->setObjectName("underlayRemove");
    close_ = new QPushButton(txt("ui.common.close"));
    close_->setObjectName("underlayClose");
    bottom->addWidget(remove_);
    bottom->addStretch(1);
    bottom->addWidget(close_);
    top->addLayout(bottom);

    for (QPushButton* b : {open_, scale_, apply_, remove_, close_}) b->setAutoDefault(false), b->setDefault(false);
    connect(open_, &QPushButton::clicked, this, &UnderlayPanel::chooseFile);
    connect(visible_, &QCheckBox::toggled, this, [this](bool on) {
        if (updating_) return;
        if (auto u = current()) {
            u->visible = on;
            set(u);
        }
    });
    connect(opacity_, &QSlider::valueChanged, this, [this](int v) {
        opacityText_->setText(QString::number(v) + " %");
        if (!updating_ && !opacity_->isSliderDown()) applyOpacity();
    });
    connect(opacity_, &QSlider::sliderReleased, this, &UnderlayPanel::applyOpacity);
    connect(width_, &QLineEdit::editingFinished, this, &UnderlayPanel::applyWidth);
    connect(scale_, &QPushButton::clicked, this, &UnderlayPanel::startScale);
    connect(apply_, &QPushButton::clicked, this, &UnderlayPanel::applyScale);
    connect(distance_, &QLineEdit::returnPressed, this, &UnderlayPanel::applyScale);
    connect(remove_, &QPushButton::clicked, this, [this] {
        cancelScale();
        set(std::nullopt);
    });
    connect(close_, &QPushButton::clicked, this, &QDialog::close);
    refresh();
}

std::optional<sketch::Underlay> UnderlayPanel::current() const {
    const auto d = api::core(session_).document().document;
    if (!editor_.isOpen() || !d) return std::nullopt;
    const auto f = d->active().find(editor_.feature());
    const auto* sd = f ? f->sketchData() : nullptr;
    if (!sd || !sd->underlay) return std::nullopt;
    return *sd->underlay;
}

void UnderlayPanel::set(const std::optional<sketch::Underlay>& u) {
    if (auto st = api_sketch::of(session_).sketchSetUnderlay(u); !st) emit failed(st.error());
    refresh();
    editor_.refresh();
}

void UnderlayPanel::refresh() {
    updating_ = true;
    const auto u = current();
    const bool has = u.has_value();
    info_->setText(has ? QString(txt("ui.underlay.info")).arg(u->mime == "image/png" ? "PNG" : "JPEG", megabytes(u->bytes.size()))
                       : txt("ui.underlay.none"));
    open_->setText(has ? txt("ui.underlay.replace") : txt("ui.underlay.open"));
    for (QWidget* w : {static_cast<QWidget*>(visible_), static_cast<QWidget*>(opacity_), static_cast<QWidget*>(width_),
                       static_cast<QWidget*>(scale_), static_cast<QWidget*>(remove_)})
        w->setEnabled(has);
    if (has) {
        visible_->setChecked(u->visible);
        opacity_->setValue(int(std::lround(u->opacity * 100)));
        width_->setText(plainNumber(u->width / expr::lengthFactor(api_variables::of(session_).units().length)));
    } else {
        width_->clear();
    }
    opacityText_->setText(QString::number(opacity_->value()) + " %");
    const bool waiting = points_.has_value();
    distance_->setVisible(waiting);
    apply_->setVisible(waiting);
    if (!waiting && !editor_.underlayPointsActive()) scaleHint_->clear();
    updating_ = false;
}

void UnderlayPanel::chooseFile() {
    QFileDialog::Options opt = testMode_ ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
    const QString path = QFileDialog::getOpenFileName(this, txt("ui.underlay.open"), {}, txt("ui.underlay.fileFilter"), nullptr, opt);
    if (!path.isEmpty()) insertFile(path);
}

void UnderlayPanel::insertFile(const QString& path) {
    QFile f(path);
    const QString file = QFileInfo(path).fileName();
    if (!f.open(QIODevice::ReadOnly)) {
        emit notice(text("ui.underlay.unreadable", {{"file", file}}));
        return;
    }
    const QByteArray data = f.readAll();
    const std::string bytes(data.constData(), size_t(data.size()));
    const std::string mime = api_sketch::Sketch::underlayImageType(bytes);
    QImage img;
    if (mime.empty() || !img.loadFromData(data) || img.width() <= 0 || img.height() <= 0) {
        emit notice(text("ui.underlay.unreadable", {{"file", file}}));
        return;
    }
    if (bytes.size() > sketch::UNDERLAY_MAX_BYTES) {
        emit notice(text("ui.underlay.tooLarge", {{"file", file}, {"size", megabytes(bytes.size())},
                                                  {"max", megabytes(sketch::UNDERLAY_MAX_BYTES)}}));
        return;
    }
    sketch::Underlay u;
    if (auto old = current()) u = *old;
    else {
        u.width = UNDERLAY_DEFAULT_WIDTH_MM;
        u.x = -u.width / 2;
        u.y = -u.width * img.height() / img.width() / 2;
    }
    u.bytes = bytes;
    u.mime = mime;
    set(u);
    if (bytes.size() > sketch::UNDERLAY_WARN_BYTES) emit notice(text("ui.underlay.large", {{"size", megabytes(bytes.size())}}));
}

void UnderlayPanel::applyWidth() {
    if (updating_) return;
    auto u = current();
    if (!u) return;
    const auto q = api_variables::of(session_).checkExpression(width_->text().trimmed().replace(',', '.').toStdString(), expr::LENGTH);
    if (!q || !(q->value > 0)) {
        refresh();
        return;
    }
    if (std::abs(q->value - u->width) < 1e-12) return;
    u->width = q->value;
    set(u);
}

void UnderlayPanel::applyOpacity() {
    if (updating_) return;
    auto u = current();
    if (!u) return;
    const double op = opacity_->value() / 100.0;
    if (std::abs(op - u->opacity) < 1e-9) return;
    u->opacity = op;
    set(u);
}

void UnderlayPanel::startScale() {
    if (!current()) return;
    points_.reset();
    scaleHint_->setText(txt("ui.underlay.pickFirst"));
    editor_.startUnderlayPoints(
        [this](int n) { scaleHint_->setText(n == 1 ? txt("ui.underlay.pickSecond") : txt("ui.underlay.pickFirst")); },
        [this](const Point2& a, const Point2& b) {
            points_ = std::make_pair(a, b);
            scaleHint_->setText(txt("ui.underlay.enterDistance"));
            const double mm = (b - a).norm();
            distance_->setText(plainNumber(mm / expr::lengthFactor(api_variables::of(session_).units().length)));
            refresh();
            distance_->setFocus();
            distance_->selectAll();
        },
        [this] { cancelScale(); });
}

void UnderlayPanel::hideEvent(QHideEvent* e) {
    if (points_ || editor_.underlayPointsActive()) cancelScale();
    QDialog::hideEvent(e);
}

void UnderlayPanel::cancelScale() {
    points_.reset();
    editor_.cancelUnderlayPoints();
    scaleHint_->clear();
    refresh();
}

void UnderlayPanel::applyScale() {
    if (!points_) return;
    auto u = current();
    const auto [a, b] = *points_;
    const double measured = (b - a).norm();
    const auto q = api_variables::of(session_).checkExpression(distance_->text().trimmed().replace(',', '.').toStdString(), expr::LENGTH);
    if (!u || !q || !(q->value > 0) || !(measured > 1e-9)) {
        emit notice(txt("ui.underlay.badDistance"));
        return;
    }
    const double k = q->value / measured;
    u->x = a.x() + (u->x - a.x()) * k;
    u->y = a.y() + (u->y - a.y()) * k;
    u->width *= k;
    points_.reset();
    scaleHint_->clear();
    set(u);
}

}
