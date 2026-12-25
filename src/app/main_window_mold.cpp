// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"

#include "api/core.h"
#include "api_assembly/assembly_state.h"
#include "api_assembly/assembly_types.h"
#include "api_drawing/drawings.h"
#include "api_features/features.h"
#include "app_view/scene.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_header_api.h"
#include "doc/model.h"

#include <QFormLayout>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <cmath>
#include <cstdlib>

namespace construe::app {

namespace {

struct DraftClass {
    const char* cls;
    const char* key;
    QColor color;
};
const DraftClass DRAFT_CLASSES[] = {{"positive", "ui.mold.classPositive", QColor(0x4C, 0xAF, 0x50)},
                                    {"negative", "ui.mold.classNegative", QColor(0xE5, 0x39, 0x35)},
                                    {"needsDraft", "ui.mold.classNeedsDraft", QColor(0xFD, 0xD8, 0x35)},
                                    {"vertical", "ui.mold.classVertical", QColor(0x42, 0x8F, 0xD6)},
                                    {"crossing", "ui.mold.classCrossing", QColor(0xAB, 0x47, 0xBC)}};
const QColor DRAFT_UNDERCUT_COLOR(0xFF, 0x8F, 0x00);

double variableNumber(const doc::Document& d, const std::string& name) {
    for (const auto& v : d.variables())
        if (v.name == name) return std::strtod(v.expr.c_str(), nullptr);
    return 0;
}

}

RibbonElement MainWindow::ribbonElement() const {
    if (mode_ == Mode::Mold) return RibbonElement::Mold;
    if (mode_ == Mode::FeatureEdit && panel_)
        for (const auto& [kind, p] : moldPanels_)
            if (p == panel_) return RibbonElement::Mold;
    const auto held = api::core(model_->session()).document().document;
    const auto& el = held->active();
    return el.isAssembly() ? RibbonElement::Assembly : el.isDrawing() ? RibbonElement::Drawing : el.isMachining() ? RibbonElement::Machining : RibbonElement::Part;
}

void MainWindow::buildMoldPanels() {
    for (doc::FeatureType k : {doc::FeatureType::PartingLine, doc::FeatureType::Mold, doc::FeatureType::MoldSide, doc::FeatureType::MoldInsert,
                               doc::FeatureType::MoldFeed}) {
        MoldPanel* p = app_features::createMoldPanel(*model_, k);
        props_->addWidget(p->commandPanel());
        moldPanels_[k] = p;
    }
    draftPanel_ = new QWidget;
    draftPanel_->setObjectName("draftAnalysisPanel");
    {
        auto* col = new QVBoxLayout(draftPanel_);
        auto* head = app_widgets::createPanelHeader(txt("ui.mold.draftAnalysis"), "draftAnalysisClose");
        head->onCloseRequested(this, [this] {
            if (mode_ == Mode::Mold) confirmAccept();
        });
        col->addWidget(head->widget());
        auto* form = new QFormLayout;
        auto* dirRow = new QHBoxLayout;
        draftDir_ = new QComboBox;
        draftDir_->setObjectName("draftDirection");
        for (const char* a : {"X", "Y", "Z"}) draftDir_->addItem(a, QString(a).toLower());
        draftDir_->setCurrentIndex(1);
        draftReverse_ = new QCheckBox(txt("ui.mold.reverse"));
        draftReverse_->setObjectName("draftReverse");
        dirRow->addWidget(draftDir_, 1);
        dirRow->addWidget(draftReverse_);
        form->addRow(txt("ui.mold.direction"), dirRow);
        draftAngle_ = new QLineEdit("1");
        draftAngle_->setObjectName("draftMinAngle");
        form->addRow(txt("ui.mold.minAngleDeg"), draftAngle_);
        col->addLayout(form);
        draftLegend_ = new QListWidget;
        draftLegend_->setObjectName("draftLegend");
        draftLegend_->setMaximumHeight(130);
        col->addWidget(new QLabel(txt("ui.mold.legend")));
        col->addWidget(draftLegend_);
        draftUndercuts_ = new QListWidget;
        draftUndercuts_->setObjectName("draftUndercuts");
        col->addWidget(new QLabel(txt("ui.mold.undercuts")));
        col->addWidget(draftUndercuts_, 1);
        connect(draftDir_, qOverload<int>(&QComboBox::activated), this, [this] { runDraftAnalysis(); });
        connect(draftReverse_, &QCheckBox::toggled, this, [this] { runDraftAnalysis(); });
        connect(draftAngle_, &QLineEdit::editingFinished, this, [this] { runDraftAnalysis(); });
    }
    props_->addWidget(draftPanel_);
    openingPanel_ = new QWidget;
    openingPanel_->setObjectName("moldOpeningPanel");
    {
        auto* col = new QVBoxLayout(openingPanel_);
        auto* head = app_widgets::createPanelHeader(txt("ui.mold.opening"), "moldOpeningClose");
        head->onCloseRequested(this, [this] {
            if (mode_ == Mode::Mold) confirmAccept();
        });
        col->addWidget(head->widget());
        auto* row = new QHBoxLayout;
        auto button = [&](const char* name, const char* key, std::function<void()> fn) {
            auto* b = new QPushButton(txt(key));
            b->setObjectName(name);
            connect(b, &QPushButton::clicked, this, std::move(fn));
            row->addWidget(b);
        };
        button("moldClosed", "ui.mold.closed", [this] { applyMoldPosition(0, 0); });
        button("moldOpened", "ui.mold.opened", [this] { applyMoldPosition(moldOpenStroke_, 0); });
        button("moldEjected", "ui.mold.ejected", [this] { applyMoldPosition(moldOpenStroke_, moldEjectStroke_); });
        col->addLayout(row);
        openingSlider_ = new QSlider(Qt::Horizontal);
        openingSlider_->setObjectName("moldOpeningSlider");
        openingSlider_->setRange(0, 100);
        col->addWidget(openingSlider_);
        openingValue_ = new QLabel;
        openingValue_->setObjectName("moldOpeningValue");
        col->addWidget(openingValue_);
        connect(openingSlider_, &QSlider::sliderReleased, this, [this] {
            const double t = openingSlider_->value() / 100.0;
            applyMoldPosition(moldOpenStroke_ * std::min(1.0, 2 * t), moldEjectStroke_ * std::max(0.0, 2 * t - 1));
        });
        auto* check = new QPushButton(txt("ui.mold.check"));
        check->setObjectName("moldRunCheck");
        connect(check, &QPushButton::clicked, this, [this] { runMoldCheck(); });
        col->addWidget(check);
        moldCheckList_ = new QListWidget;
        moldCheckList_->setObjectName("moldCheckList");
        col->addWidget(moldCheckList_, 1);
        connect(moldCheckList_, &QListWidget::currentRowChanged, this, [this](int r) { moldViolationChosen(r); });
    }
    props_->addWidget(openingPanel_);
}

void MainWindow::cmdMoldFeature(doc::FeatureType kind) {
    const auto it = moldPanels_.find(kind);
    if (it == moldPanels_.end() || assemblyActive()) return;
    startFeature(it->second);
}

void MainWindow::cmdDraftAnalysis() {
    if (mode_ != Mode::Part || assemblyActive() || drawingActive()) return;
    draftColors_.clear();
    setMode(Mode::Mold);
    runDraftAnalysis();
}

void MainWindow::runDraftAnalysis() {
    if (mode_ != Mode::Mold || assemblyActive()) return;
    Vec3 dir = Vec3::Zero();
    dir[draftDir_->currentIndex()] = draftReverse_->isChecked() ? -1 : 1;
    const double angle = draftAngle_->text().replace(',', '.').toDouble();
    draftLegend_->clear();
    draftUndercuts_->clear();
    draftColors_.clear();
    auto r = api_features::of(model_->session()).draftAnalysis(dir, angle, api::StateRef::final());
    if (!r) {
        feedback_->fail(r.error());
        rebuildScene();
        return;
    }
    for (const DraftClass& c : DRAFT_CLASSES) {
        const int n = r->counts.count(c.cls) ? r->counts.at(c.cls) : 0;
        auto* item = new QListWidgetItem(QString(txt(c.key)) + ": " + QString::number(n));
        item->setData(Qt::UserRole, QString(c.cls));
        item->setData(Qt::DecorationRole, c.color);
        draftLegend_->addItem(item);
    }
    {
        auto* item = new QListWidgetItem(QString(txt("ui.mold.classUndercut")) + ": " + QString::number(r->undercuts.size()));
        item->setData(Qt::UserRole, QString("undercut"));
        item->setData(Qt::DecorationRole, DRAFT_UNDERCUT_COLOR);
        draftLegend_->addItem(item);
    }
    for (const auto& f : r->faces) {
        for (const DraftClass& c : DRAFT_CLASSES)
            if (f.cls == c.cls) draftColors_[f.name] = c.color;
        if (f.undercut) draftColors_[f.name] = DRAFT_UNDERCUT_COLOR;
    }
    for (const auto& u : r->undercuts) draftUndercuts_->addItem(QString::fromStdString(u));
    rebuildScene();
}

void MainWindow::cmdAssembleMold() {
    if (mode_ != Mode::Part || assemblyActive() || drawingActive()) return;
    const std::string part = api::core(model_->session()).activeElement();
    auto r = api_assembly::of(model_->session()).assembleMold(part);
    if (!r) return feedback_->fail(r.error());
    for (const auto& w : r->warnings) showToast(errorText(Error(w)), ToastKind::Warning);
}

void MainWindow::cmdMoldOpening() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    const auto d = api::core(model_->session()).document().document;
    moldOpenStroke_ = variableNumber(*d, "openStroke");
    moldEjectStroke_ = variableNumber(*d, "ejectStroke");
    if (moldOpenStroke_ <= 0) return feedback_->fail(Error("API_MOLD_NOT_MOLD").with("id", d->activeElement()));
    moldViolations_.clear();
    moldChecked_ = false;
    moldCheckList_->clear();
    const double open = variableNumber(*d, "open"), eject = variableNumber(*d, "eject");
    openingSlider_->setValue(int(std::lround(50 * (open / moldOpenStroke_ + (moldEjectStroke_ > 0 ? eject / moldEjectStroke_ : 0)))));
    showMoldPosition(open, eject);
    setMode(Mode::Mold);
}

void MainWindow::applyMoldPosition(double open, double eject) {
    if (mode_ != Mode::Mold || !assemblyActive()) return;
    if (auto s = api_assembly::of(model_->session()).setMoldPosition(open, eject); !s) return feedback_->fail(s.error());
    openingSlider_->setValue(int(std::lround(50 * (open / std::max(moldOpenStroke_, 1e-9) + (moldEjectStroke_ > 0 ? eject / moldEjectStroke_ : 0)))));
    showMoldPosition(open, eject);
}

void MainWindow::showMoldPosition(double open, double eject) {
    moldOpen_ = open;
    moldEject_ = eject;
    openingValue_->setText(text("ui.mold.positionNow", {{"open", plainNumber(open)}, {"eject", plainNumber(eject)}}));
}

void MainWindow::cmdMoldCheck() {
    if (mode_ == Mode::Part) cmdMoldOpening();
    if (mode_ == Mode::Mold && assemblyActive()) runMoldCheck();
}

void MainWindow::runMoldCheck() {
    if (mode_ != Mode::Mold || !assemblyActive()) return;
    auto r = api_assembly::of(model_->session()).checkMold();
    moldCheckList_->clear();
    moldViolations_.clear();
    moldChecked_ = false;
    if (!r) return feedback_->fail(r.error());
    moldViolations_ = r->violations;
    moldChecked_ = true;
    showMoldCheck();
}

void MainWindow::showMoldCheck() {
    moldCheckList_->clear();
    if (!moldChecked_) return;
    for (const auto& v : moldViolations_) {
        QStringList parts;
        for (const auto& p : v.parts) parts << QString::fromStdString(p);
        moldCheckList_->addItem(text("ui.mold.violation", {{"position", txt(("ui.mold.position." + v.position).c_str())},
                                                           {"kind", txt(("ui.mold.kind." + v.kind).c_str())},
                                                           {"parts", parts.join(", ")},
                                                           {"value", plainNumber(v.value)},
                                                           {"required", plainNumber(v.required)}}));
    }
    if (moldViolations_.empty()) moldCheckList_->addItem(txt("ui.mold.checkOk"));
}

void MainWindow::retranslateMold() {
    if (mode_ != Mode::Mold) return;
    if (!assemblyActive()) return runDraftAnalysis();
    showMoldPosition(moldOpen_, moldEject_);
    const int row = moldCheckList_->currentRow();
    {
        const QSignalBlocker block(moldCheckList_);
        showMoldCheck();
        moldCheckList_->setCurrentRow(row);
    }
}

void MainWindow::moldViolationChosen(int row) {
    highlight_.clear();
    if (row >= 0 && row < int(moldViolations_.size()))
        for (const auto& p : moldViolations_[size_t(row)].parts) highlight_.insert(p);
    rebuildScene();
}

void MainWindow::cmdMoldDrawing() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    if (auto r = api_drawing::Drawings(model_->session()).addMoldDrawing(); !r) feedback_->fail(r.error());
}

}
