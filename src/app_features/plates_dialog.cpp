// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet_metal.h"
#include "kernel/tessellation.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "app_features/plates_dialog.h"

#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace construe::app {

namespace {
constexpr double PLATES_DIALOG_THICKNESS = 10;
constexpr double PLATES_DIALOG_PITCH = 50;
constexpr double PLATES_DIALOG_GAP = 0;
QString num(double v) { return QString::number(v, 'g', 12); }
}

PlatesDialog::PlatesDialog(api::Session& session, QWidget* parent) : QDialog(parent), s_(session) {
    setObjectName("platesDialog");
    setWindowTitle(txt("ui.plates.title"));
    setModal(false);
    auto* lay = new QVBoxLayout(this);
    auto* form = form_ = new QFormLayout;
    thickness_ = new QLineEdit(num(PLATES_DIALOG_THICKNESS));
    thickness_->setObjectName("thicknessField");
    form->addRow(txt("ui.plates.thickness"), thickness_);
    plane_ = new QComboBox;
    plane_->setObjectName("planeBox");
    form->addRow(txt("ui.plates.plane"), plane_);
    start_ = new QComboBox;
    start_->setObjectName("startBox");
    start_->addItem(txt("ui.plates.startPlane"), "plane");
    start_->addItem(txt("ui.plates.startCenter"), "center");
    form->addRow(txt("ui.plates.start"), start_);
    contour_ = new QComboBox;
    contour_->setObjectName("contourBox");
    contour_->addItem(txt("ui.plates.contourMiddle"), "middle");
    contour_->addItem(txt("ui.plates.contourLargest"), "largest");
    contour_->addItem(txt("ui.plates.contourSmallest"), "smallest");
    contour_->setToolTip(txt("ui.plates.contourTip"));
    form->addRow(txt("ui.plates.contour"), contour_);
    externalCuts_ = new QCheckBox(txt("ui.plates.externalCuts"));
    externalCuts_->setObjectName("externalCutsBox");
    externalCuts_->setToolTip(txt("ui.plates.externalCutsTip"));
    externalCuts_->setChecked(true);
    form->addRow(externalCuts_);
    waffle_ = new QCheckBox(txt("ui.plates.waffle"));
    waffle_->setObjectName("waffleBox");
    waffle_->setToolTip(txt("ui.plates.waffleTip"));
    form->addRow(waffle_);
    pitch_ = new QLineEdit(num(PLATES_DIALOG_PITCH));
    pitch_->setObjectName("pitchField");
    form->addRow(txt("ui.plates.pitch"), pitch_);
    gap_ = new QLineEdit(num(PLATES_DIALOG_GAP));
    gap_->setObjectName("gapField");
    form->addRow(txt("ui.plates.gap"), gap_);
    lay->addLayout(form);
    summary_ = new QLabel;
    summary_->setObjectName("summaryLabel");
    summary_->setWordWrap(true);
    lay->addWidget(summary_);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    auto* ok = new QPushButton(txt("ui.shellSheets.ok"));
    ok->setObjectName("okButton");
    auto* cancel = new QPushButton(txt("ui.common.cancel"));
    cancel->setObjectName("cancelButton");
    ok->setAutoDefault(false), cancel->setAutoDefault(false);
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    lay->addLayout(buttons);
    connect(ok, &QPushButton::clicked, this, &PlatesDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &PlatesDialog::reject);
    connect(thickness_, &QLineEdit::editingFinished, this, &PlatesDialog::recompute);
    connect(plane_, &QComboBox::currentIndexChanged, this, &PlatesDialog::recompute);
    connect(start_, &QComboBox::currentIndexChanged, this, &PlatesDialog::recompute);
    connect(contour_, &QComboBox::currentIndexChanged, this, &PlatesDialog::recompute);
    connect(externalCuts_, &QCheckBox::toggled, this, &PlatesDialog::recompute);
    connect(waffle_, &QCheckBox::toggled, this, [this] {
        showWaffleRows();
        recompute();
    });
    connect(pitch_, &QLineEdit::editingFinished, this, &PlatesDialog::recompute);
    connect(gap_, &QLineEdit::editingFinished, this, &PlatesDialog::recompute);
    showWaffleRows();
}

void PlatesDialog::showWaffleRows() {
    const bool w = waffle_->isChecked();
    form_->setRowVisible(pitch_, w);
    form_->setRowVisible(gap_, w);
    form_->setRowVisible(externalCuts_, !w);
}

void PlatesDialog::open(const std::string& source, const std::string& assembly) {
    source_ = source, assembly_ = assembly;
    Json p = Json::object();
    const auto d = api::core(s_).document().document;
    if (!assembly.empty()) {
        const int i = d->elementIndex(assembly);
        if (i >= 0 && d->elements()[size_t(i)].generated()) p = d->elements()[size_t(i)].generated()->value("params", Json::object());
    }
    filling_ = true;
    plane_->clear();
    for (const auto& [datum, key] : {std::pair{"plane:top", "ui.plates.planeTop"}, std::pair{"plane:front", "ui.plates.planeFront"},
                                     std::pair{"plane:right", "ui.plates.planeRight"}})
        plane_->addItem(txt(key), QString::fromStdString(Json{{"datum", datum}}.dump()));
    if (const int si = d->elementIndex(source); si >= 0)
        for (const auto& f : d->elements()[size_t(si)].features())
            if (f && f->type() == doc::FeatureType::Plane)
                plane_->addItem(QString::fromStdString(f->name()), QString::fromStdString(Json{{"feature", f->id()}}.dump()));
    if (p.contains("plane")) {
        const QString want = QString::fromStdString(p["plane"].dump());
        int at = plane_->findData(want);
        if (at < 0) plane_->addItem(want, want), at = plane_->count() - 1;
        plane_->setCurrentIndex(at);
    }
    thickness_->setText(num(p.value("thickness", PLATES_DIALOG_THICKNESS)));
    start_->setCurrentIndex(p.value("start", std::string("plane")) == "center" ? 1 : 0);
    contour_->setCurrentIndex(std::max(0, contour_->findData(QString::fromStdString(p.value("contour", std::string("middle"))))));
    externalCuts_->setChecked(p.value("externalCuts", true));
    const bool w = p.contains("waffle") && p["waffle"].is_object();
    waffle_->setChecked(w);
    pitch_->setText(num(w ? p["waffle"].value("pitch", PLATES_DIALOG_PITCH) : PLATES_DIALOG_PITCH));
    gap_->setText(num(w ? p["waffle"].value("gap", PLATES_DIALOG_GAP) : PLATES_DIALOG_GAP));
    showWaffleRows();
    filling_ = false;
    recompute();
    show();
    raise();
}

Json PlatesDialog::params() const {
    Json p = Json::object();
    if (auto t = parseDecimal(thickness_->text())) p["thickness"] = *t;
    p["plane"] = Json::parse(plane_->currentData().toString().toStdString());
    if (start_->currentData().toString() == "center") p["start"] = "center";
    if (contour_->currentData().toString() != "middle") p["contour"] = contour_->currentData().toString().toStdString();
    if (waffle_->isChecked()) {
        Json w = Json::object();
        if (auto v = parseDecimal(pitch_->text())) w["pitch"] = *v;
        if (auto v = parseDecimal(gap_->text()); v && *v != 0) w["gap"] = *v;
        p["waffle"] = w;
    } else if (!externalCuts_->isChecked()) {
        p["externalCuts"] = false;
    }
    return p;
}

void PlatesDialog::recompute() {
    if (filling_ || source_.empty()) return;
    auto l = api_sheet::of(s_).platesLayout(source_, params());
    if (!l) {
        summary_->setText(errorText(l.error()));
        return;
    }
    QString warn;
    for (const auto& w : (*l)["warnings"])
        warn += "\n" + text("ui.plates.warning." + w["code"].get<std::string>(), {{"layer", QString::number(w.value("layer", 0))}});
    QString head;
    if (waffle_->isChecked()) {
        int nSlots = 0;
        for (const auto& p : (*l)["parts"]) nSlots += p.value("slots", 0);
        head = text("ui.plates.summaryWaffle", {{"parts", QString::number((*l)["parts"].size())}, {"slots", QString::number(nSlots)}});
    } else {
        head = text("ui.plates.summary", {{"layers", QString::number((*l)["layers"].get<int>())}, {"parts", QString::number((*l)["parts"].size())}});
        if (const size_t n = (*l)["cuts"].size()) head += "\n" + text("ui.plates.summaryCuts", {{"cuts", QString::number(n)}});
    }
    summary_->setText(head + warn);
}

void PlatesDialog::accept() {
    auto r = api_sheet::of(s_).platesByPlane(source_, params(), assembly_);
    if (!r) {
        emit commandFailed(r.error());
        return;
    }
    hide();
    emit done(QString::fromStdString(*r));
}

}
