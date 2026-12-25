// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_vector_import_panel.h"

#include "api/core.h"
#include "api_sketch/sketch.h"
#include "app_sketch/sketch_editor.h"
#include "app_widgets/messages.h"
#include "base_geom/constants.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>

namespace construe::app {

namespace {

const char* const ANCHORS[] = {"origin", "center", "lowerLeft"};

std::optional<double> positive(const QLineEdit* e) {
    bool ok = false;
    const double v = e->text().trimmed().replace(',', '.').toDouble(&ok);
    if (!ok || !(v > 0) || !std::isfinite(v)) return std::nullopt;
    return v;
}

}

VectorImportPanel::VectorImportPanel(api::Session& session, SketchEditor& editor, bool testMode, QWidget* parent)
    : QDialog(parent, Qt::Tool), session_(session), editor_(editor), testMode_(testMode) {
    setObjectName("vectorImportPanel");
    setWindowTitle(txt("ui.vectorImport.title"));
    auto* top = new QVBoxLayout(this);
    file_ = new QLabel;
    file_->setObjectName("vectorImportFile");
    file_->setWordWrap(true);
    top->addWidget(file_);
    open_ = new QPushButton(txt("ui.vectorImport.open"));
    open_->setObjectName("vectorImportOpen");
    top->addWidget(open_);
    top->addWidget(new QLabel(txt("ui.vectorImport.layers")));
    layers_ = new QListWidget;
    layers_->setObjectName("vectorImportLayers");
    top->addWidget(layers_);
    auto* form = new QFormLayout;
    unit_ = new QLineEdit;
    unit_->setObjectName("vectorImportUnit");
    form->addRow(txt("ui.vectorImport.unit"), unit_);
    unitHint_ = new QLabel(txt("ui.vectorImport.unitHint"));
    unitHint_->setObjectName("vectorImportUnitHint");
    unitHint_->setWordWrap(true);
    form->addRow(QString(), unitHint_);
    scale_ = new QLineEdit("1");
    scale_->setObjectName("vectorImportScale");
    form->addRow(txt("ui.vectorImport.scale"), scale_);
    anchor_ = new QComboBox;
    anchor_->setObjectName("vectorImportAnchor");
    for (const char* k : {"ui.vectorImport.anchorOrigin", "ui.vectorImport.anchorCenter", "ui.vectorImport.anchorLowerLeft"}) anchor_->addItem(txt(k));
    form->addRow(txt("ui.vectorImport.anchor"), anchor_);
    rotation_ = new QLineEdit("0");
    rotation_->setObjectName("vectorImportRotation");
    form->addRow(txt("ui.vectorImport.rotation"), rotation_);
    tolerance_ = new QLineEdit(formatNumber(api_sketch::IMPORT_GLUE_TOL));
    tolerance_->setObjectName("vectorImportTolerance");
    form->addRow(txt("ui.vectorImport.tolerance"), tolerance_);
    top->addLayout(form);
    construction_ = new QCheckBox(txt("ui.vectorImport.construction"));
    construction_->setObjectName("vectorImportConstruction");
    fix_ = new QCheckBox(txt("ui.vectorImport.fix"));
    fix_->setObjectName("vectorImportFix");
    tangents_ = new QCheckBox(txt("ui.vectorImport.tangents"));
    tangents_->setObjectName("vectorImportTangents");
    tangents_->setChecked(true);
    for (QCheckBox* c : {construction_, fix_, tangents_}) top->addWidget(c);
    summary_ = new QLabel;
    summary_->setObjectName("vectorImportSummary");
    summary_->setWordWrap(true);
    top->addWidget(summary_);
    auto* bottom = new QHBoxLayout;
    ok_ = new QPushButton(txt("ui.vectorImport.ok"));
    ok_->setObjectName("vectorImportOk");
    cancel_ = new QPushButton(txt("ui.common.cancel"));
    cancel_->setObjectName("vectorImportCancel");
    bottom->addStretch(1);
    bottom->addWidget(ok_);
    bottom->addWidget(cancel_);
    top->addLayout(bottom);
    for (QPushButton* b : {open_, ok_, cancel_}) b->setAutoDefault(false), b->setDefault(false);
    connect(open_, &QPushButton::clicked, this, &VectorImportPanel::chooseFile);
    connect(ok_, &QPushButton::clicked, this, &VectorImportPanel::accept);
    connect(cancel_, &QPushButton::clicked, this, &QDialog::reject);
    connect(layers_, &QListWidget::itemChanged, this, [this] { preview(); });
    for (QLineEdit* e : {unit_, scale_, rotation_, tolerance_}) connect(e, &QLineEdit::editingFinished, this, [this] { preview(); });
    connect(anchor_, &QComboBox::currentIndexChanged, this, [this] { preview(); });
    ok_->setEnabled(false);
}

void VectorImportPanel::chooseFile() {
    QFileDialog::Options opt = testMode_ ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
    const QString p = QFileDialog::getOpenFileName(this, txt("ui.vectorImport.title"), QString(), txt("ui.vectorImport.fileFilter"), nullptr, opt);
    if (!p.isEmpty()) setFile(p);
}

bool VectorImportPanel::setFile(const QString& path) {
    auto info = api_sketch::of(session_).vectorFileInfo(path.toStdString());
    if (!info) {
        emit failed(info.error());
        return false;
    }
    path_ = path;
    updating_ = true;
    file_->setText(path);
    layers_->clear();
    for (const auto& l : info->layers) {
        auto* it = new QListWidgetItem(l.name.empty() ? QString(txt("ui.vectorImport.noLayer")) : QString::fromStdString(l.name));
        it->setData(Qt::UserRole, QString::fromStdString(l.name));
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(l.visible ? Qt::Checked : Qt::Unchecked);
        layers_->addItem(it);
    }
    unit_->setText(formatNumber(info->unitMm));
    unitHint_->setVisible(!info->unitsFromFile);
    updating_ = false;
    ok_->setEnabled(true);
    preview();
    return true;
}

bool VectorImportPanel::options(api_sketch::VectorImportOptions& o) const {
    bool good = true;
    auto field = [&](QLineEdit* e) {
        const auto v = positive(e);
        e->setProperty("invalid", !v);
        good = good && v.has_value();
        return v.value_or(1);
    };
    o.unitMm = field(unit_);
    o.scale = field(scale_);
    o.tolerance = field(tolerance_);
    bool ok = false;
    const double deg = rotation_->text().trimmed().replace(',', '.').toDouble(&ok);
    rotation_->setProperty("invalid", !ok);
    good = good && ok;
    o.rotation = deg * DEG;
    o.anchor = ANCHORS[std::max(0, anchor_->currentIndex())];
    std::vector<std::string> chosen;
    for (int i = 0; i < layers_->count(); ++i)
        if (layers_->item(i)->checkState() == Qt::Checked) chosen.push_back(layers_->item(i)->data(Qt::UserRole).toString().toStdString());
    o.layers = chosen;
    o.construction = construction_->isChecked();
    o.fix = fix_->isChecked();
    o.tangents = tangents_->isChecked();
    return good;
}

void VectorImportPanel::preview() {
    if (updating_ || path_.isEmpty()) return;
    api_sketch::VectorImportOptions o;
    if (!options(o)) return;
    auto p = api_sketch::of(session_).vectorImportPreview(path_.toStdString(), o);
    if (!p) {
        editor_.setImportPreview({});
        summary_->setText(QString::fromStdString(p.error().code));
        return;
    }
    summary_->setText(text("ui.vectorImport.summary", {{"count", QString::number(p->size())}}));
    editor_.setImportPreview(std::move(*p));
}

void VectorImportPanel::accept() {
    if (path_.isEmpty()) return;
    api_sketch::VectorImportOptions o;
    if (!options(o)) return;
    auto r = api_sketch::of(session_).importVectorFile(path_.toStdString(), o);
    if (!r) {
        emit failed(r.error());
        return;
    }
    editor_.setImportPreview({});
    QStringList skipped;
    for (const auto& [kind, n] : r->skipped) skipped << QString::fromStdString(kind) + " — " + QString::number(n);
    const QString done = text("ui.vectorImport.done", {{"count", QString::number(r->entities.size())}});
    if (!skipped.isEmpty()) {
        const QString what = text("ui.vectorImport.skipped", {{"list", skipped.join(", ")}});
        showReport(done + "\n" + what);
    }
    emit notice(done);
    QDialog::accept();
}

void VectorImportPanel::showReport(const QString& text) {
    if (!report_) {
        report_ = new QDialog(parentWidget(), Qt::Tool);
        report_->setObjectName("vectorImportReport");
        report_->setWindowTitle(txt("ui.vectorImport.skippedTitle"));
        auto* l = new QVBoxLayout(report_);
        auto* label = new QLabel;
        label->setObjectName("vectorImportReportText");
        label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        l->addWidget(label);
        auto* close = new QPushButton(txt("ui.common.close"));
        close->setObjectName("vectorImportReportClose");
        connect(close, &QPushButton::clicked, report_, &QDialog::hide);
        auto* row = new QHBoxLayout;
        row->addStretch(1);
        row->addWidget(close);
        l->addLayout(row);
    }
    report_->findChild<QLabel*>("vectorImportReportText")->setText(text);
    report_->show();
    report_->raise();
}

void VectorImportPanel::hideEvent(QHideEvent* e) {
    editor_.setImportPreview({});
    QDialog::hideEvent(e);
}

}
