// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet_metal.h"
#include "kernel/tessellation.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "app_features/develop_dialog.h"

#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "base_error/error.h"
#include "base_geom/math.h"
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

#include <cmath>

namespace construe::app {

namespace {
constexpr double DEVELOP_DIALOG_THICKNESS = 1;
QString num(double v) { return QString::number(v, 'g', 12); }
}

DevelopDialog::DevelopDialog(api::Session& session, QWidget* parent) : QDialog(parent), s_(session) {
    setObjectName("developDialog");
    setWindowTitle(txt("ui.develop.title"));
    setModal(false);
    auto* lay = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    thickness_ = new QLineEdit(num(DEVELOP_DIALOG_THICKNESS));
    thickness_->setObjectName("thicknessField");
    form->addRow(txt("ui.develop.thickness"), thickness_);
    kFactor_ = new QLineEdit(num(sheet::SHEET_DEFAULT_K));
    kFactor_->setObjectName("kFactorField");
    form->addRow(txt("ui.develop.kFactor"), kFactor_);
    side_ = new QComboBox;
    side_->setObjectName("sideBox");
    side_->addItem(txt("ui.develop.sideInward"), "inward");
    side_->addItem(txt("ui.develop.sideOutward"), "outward");
    side_->addItem(txt("ui.develop.sideMiddle"), "middle");
    form->addRow(txt("ui.develop.side"), side_);
    open_ = new QComboBox;
    open_->setObjectName("openBox");
    form->addRow(txt("ui.develop.open"), open_);
    seam_ = new QLineEdit;
    seam_->setObjectName("seamField");
    seam_->setPlaceholderText(txt("ui.develop.seamDefault"));
    form->addRow(txt("ui.develop.seam"), seam_);
    seamPicked_ = new QCheckBox(txt("ui.develop.seamPicked"));
    seamPicked_->setObjectName("seamPickedBox");
    form->addRow(QString(), seamPicked_);
    auto field = [&](QLineEdit*& f, const char* name, const char* label, const char* hint) {
        f = new QLineEdit;
        f->setObjectName(name);
        f->setPlaceholderText(txt(hint));
        form->addRow(txt(label), f);
        connect(f, &QLineEdit::editingFinished, this, &DevelopDialog::recompute);
    };
    field(parts_, "partsField", "ui.develop.parts", "ui.develop.partsDefault");
    field(maxWidth_, "maxWidthField", "ui.develop.maxWidth", "ui.develop.none");
    field(allowance_, "allowanceField", "ui.develop.allowance", "ui.develop.none");
    field(gap_, "gapField", "ui.develop.gap", "ui.develop.none");
    marks_ = new QCheckBox(txt("ui.develop.marks"));
    marks_->setObjectName("marksBox");
    form->addRow(QString(), marks_);
    elbow_ = new QComboBox;
    elbow_->setObjectName("elbowBox");
    elbow_->addItem(txt("ui.develop.elbowSkip"), "skip");
    elbow_->addItem(txt("ui.develop.elbowReplace"), "elbow");
    form->addRow(txt("ui.develop.elbow"), elbow_);
    field(elbowLinks_, "elbowLinksField", "ui.develop.elbowLinks", "ui.develop.elbowLinksAuto");
    elbowSeam_ = new QComboBox;
    elbowSeam_->setObjectName("elbowSeamBox");
    elbowSeam_->addItem(txt("ui.develop.elbowSeamShort"), "short");
    elbowSeam_->addItem(txt("ui.develop.elbowSeamLong"), "long");
    elbowSeam_->addItem(txt("ui.develop.elbowSeamSide"), "side");
    form->addRow(txt("ui.develop.elbowSeam"), elbowSeam_);
    field(elbowOverlap_, "elbowOverlapField", "ui.develop.elbowOverlap", "ui.develop.none");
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
    connect(ok, &QPushButton::clicked, this, &DevelopDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &DevelopDialog::reject);
    for (auto* f : {thickness_, kFactor_, seam_}) connect(f, &QLineEdit::editingFinished, this, &DevelopDialog::recompute);
    connect(side_, &QComboBox::currentIndexChanged, this, &DevelopDialog::recompute);
    connect(open_, &QComboBox::currentIndexChanged, this, &DevelopDialog::recompute);
    for (auto* b : {elbow_, elbowSeam_}) connect(b, &QComboBox::currentIndexChanged, this, &DevelopDialog::recompute);
    for (auto* b : {seamPicked_, marks_}) connect(b, &QCheckBox::toggled, this, &DevelopDialog::recompute);
}

void DevelopDialog::open(const std::string& source, const std::string& assembly) {
    source_ = source, assembly_ = assembly;
    Json p = Json::object();
    const auto d = api::core(s_).document().document;
    if (!assembly.empty()) {
        const int i = d->elementIndex(assembly);
        if (i >= 0 && d->elements()[size_t(i)].generated()) p = d->elements()[size_t(i)].generated()->value("params", Json::object());
    }
    filling_ = true;
    thickness_->setText(num(p.value("thickness", DEVELOP_DIALOG_THICKNESS)));
    kFactor_->setText(num(p.value("kFactor", sheet::SHEET_DEFAULT_K)));
    const int si = side_->findData(QString::fromStdString(p.value("side", std::string("inward"))));
    side_->setCurrentIndex(si < 0 ? 0 : si);
    storedOpen_ = p.contains("open") && p["open"].is_array() && !p["open"].empty() ? p["open"] : Json();
    instances_.clear();
    fillOpenBox(d->active().id() == source);
    open_->setCurrentIndex(open_->findData(QString(!storedOpen_.is_null() ? "stored" : p.contains("open") ? "none" : "ends")));
    seam_->setText(p.contains("seam") && p["seam"].is_number() ? num(p["seam"].get<double>()) : QString());
    fillExtras(p);
    filling_ = false;
    recompute();
    show();
    raise();
}

void DevelopDialog::openForInstances(const std::vector<std::string>& instances) {
    source_.clear(), assembly_.clear();
    instances_ = instances;
    storedOpen_ = Json();
    filling_ = true;
    thickness_->setText(num(DEVELOP_DIALOG_THICKNESS));
    kFactor_->setText(num(sheet::SHEET_DEFAULT_K));
    side_->setCurrentIndex(0);
    fillOpenBox(false);
    open_->setCurrentIndex(0);
    seam_->clear();
    fillExtras(Json::object());
    filling_ = false;
    recompute();
    show();
    raise();
}

void DevelopDialog::fillOpenBox(bool picks) {
    picks_ = picks;
    open_->clear();
    open_->addItem(txt("ui.develop.openEnds"), "ends");
    open_->addItem(txt("ui.develop.openNone"), "none");
    if (!storedOpen_.is_null())
        open_->addItem(text("ui.develop.openStored", {{"count", QString::number(storedOpen_.size())}}), "stored");
    if (picks) open_->addItem(text("ui.develop.openPicked", {{"count", QString::number(picked_.size())}}), "picked");
}

void DevelopDialog::fillExtras(const Json& p) {
    auto numOr = [&](const Json& j, const char* key) { return j.contains(key) && j[key].is_number() ? num(j[key].get<double>()) : QString(); };
    parts_->setText(numOr(p, "parts"));
    maxWidth_->setText(numOr(p, "maxWidth"));
    allowance_->setText(numOr(p, "seamAllowance"));
    gap_->setText(numOr(p, "gap"));
    marks_->setChecked(p.value("marks", false));
    seamPicked_->setChecked(p.contains("seam") && p["seam"].is_string());
    if (p.contains("seam") && p["seam"].is_string()) pickedSeam_ = p["seam"].get<std::string>();
    const Json e = p.contains("elbow") ? p["elbow"] : Json(false);
    const bool on = e.is_object() || e == true;
    elbow_->setCurrentIndex(on ? 1 : 0);
    const Json eo = e.is_object() ? e : Json::object();
    elbowLinks_->setText(numOr(eo, "links"));
    elbowOverlap_->setText(numOr(eo, "overlap"));
    const int si = elbowSeam_->findData(QString::fromStdString(eo.value("seam", std::string("short"))));
    elbowSeam_->setCurrentIndex(si < 0 ? 0 : si);
}

void DevelopDialog::setPickedSeam(const std::string& name) {
    if (name == pickedSeam_) return;
    pickedSeam_ = name;
    if (seamPicked_->isChecked()) recompute();
}

void DevelopDialog::setPickedFaces(const std::vector<std::string>& faces) {
    if (faces == picked_) return;
    picked_ = faces;
    if (const int i = open_->findData(QString("picked")); i >= 0) {
        open_->setItemText(i, text("ui.develop.openPicked", {{"count", QString::number(picked_.size())}}));
        if (open_->currentIndex() == i) recompute();
    }
}

Json DevelopDialog::params() const {
    Json p = Json::object();
    if (auto t = parseDecimal(thickness_->text())) p["thickness"] = *t;
    if (auto k = parseDecimal(kFactor_->text()); k && *k != sheet::SHEET_DEFAULT_K) p["kFactor"] = *k;
    if (const QString side = side_->currentData().toString(); side != "inward") p["side"] = side.toStdString();
    const QString open = open_->currentData().toString();
    if (open == "none") p["open"] = Json::array();
    else if (open == "stored") p["open"] = storedOpen_;
    else if (open == "picked") p["open"] = picked_;
    if (seamPicked_->isChecked() && !pickedSeam_.empty()) p["seam"] = pickedSeam_;
    else if (!seam_->text().trimmed().isEmpty())
        if (auto v = parseDecimal(seam_->text())) p["seam"] = *v;
    if (auto v = parseDecimal(parts_->text()); v && *v > 1) p["parts"] = int(std::lround(*v));
    if (auto v = parseDecimal(maxWidth_->text()); v && *v > 0) p["maxWidth"] = *v;
    if (auto v = parseDecimal(allowance_->text()); v && *v > 0) p["seamAllowance"] = *v;
    if (auto v = parseDecimal(gap_->text()); v && *v > 0) p["gap"] = *v;
    if (marks_->isChecked()) p["marks"] = true;
    if (elbow_->currentData().toString() == "elbow") {
        Json e = Json::object();
        if (auto v = parseDecimal(elbowLinks_->text()); v && *v >= 2) e["links"] = int(std::lround(*v));
        if (const QString s = elbowSeam_->currentData().toString(); s != "short") e["seam"] = s.toStdString();
        if (auto v = parseDecimal(elbowOverlap_->text()); v && *v > 0) e["overlap"] = *v;
        p["elbow"] = e.empty() ? Json(true) : e;
    }
    return p;
}

void DevelopDialog::recompute() {
    if (filling_ || (source_.empty() && instances_.empty())) return;
    Json layouts = Json::array();
    if (!source_.empty()) {
        auto l = api_sheet::of(s_).developLayout(source_, params());
        if (!l) {
            summary_->setText(errorText(l.error()));
            return;
        }
        layouts.push_back(std::move(*l));
    } else {
        auto l = api_sheet::of(s_).developInstancesLayout(instances_, params());
        if (!l) {
            summary_->setText(errorText(l.error()));
            return;
        }
        layouts = std::move(*l);
    }
    size_t parts = 0, rolls = 0, open = 0;
    QStringList skipped;
    for (const auto& l : layouts) {
        parts += l["parts"].size(), open += l["open"].size();
        for (const auto& p : l["parts"]) rolls += p["kind"] == "roll" || p["kind"] == "ruled" ? 1 : 0;
        for (const auto& w : l["warnings"])
            skipped << text("ui.develop.skipped", {{"face", QString::fromStdString(w.value("face", std::string("?")))}});
    }
    QString head = text("ui.develop.summary", {{"parts", QString::number(parts)}, {"rolls", QString::number(rolls)}, {"open", QString::number(open)}});
    for (const auto& sk : skipped) head += "\n" + sk;
    summary_->setText(head);
}

void DevelopDialog::accept() {
    if (!instances_.empty()) {
        auto r = api_sheet::of(s_).developInstances(instances_, params());
        if (!r) {
            emit commandFailed(r.error());
            return;
        }
        hide();
        emit done(r->empty() ? QString() : QString::fromStdString(r->front()));
        return;
    }
    auto r = api_sheet::of(s_).developSheets(source_, params(), assembly_);
    if (!r) {
        emit commandFailed(r.error());
        return;
    }
    hide();
    emit done(QString::fromStdString(*r));
}

}
