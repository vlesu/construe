// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet_metal.h"
#include "kernel/tessellation.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "app_features/shell_sheets_dialog.h"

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
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace construe::app {

namespace {
QString num(double v) { return QString::number(v, 'g', 12); }
QLineEdit* field(const char* name, double v) {
    auto* e = new QLineEdit(num(v));
    e->setObjectName(name);
    return e;
}
}

ShellSheetsDialog::ShellSheetsDialog(api::Session& session, QWidget* parent) : QDialog(parent), s_(session) {
    setObjectName("shellSheetsDialog");
    setWindowTitle(txt("ui.shellSheets.title"));
    setModal(false);
    auto* lay = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    radius_ = new QLineEdit;
    radius_->setObjectName("radiusField");
    radius_->setPlaceholderText(txt("ui.shellSheets.radiusAuto"));
    form->addRow(txt("ui.shellSheets.radius"), radius_);
    method_ = new QComboBox;
    method_->setObjectName("methodBox");
    method_->addItem(txt("ui.shellSheets.tabSlot"), "tabSlot");
    method_->addItem(txt("ui.shellSheets.butt"), "butt");
    method_->addItem(txt("ui.shellSheets.weld"), "weld");
    method_->addItem(txt("ui.shellSheets.flange"), "flange");
    form->addRow(txt("ui.shellSheets.method"), method_);
    allJoints_ = new QCheckBox(txt("ui.shellSheets.allJoints"));
    allJoints_->setObjectName("allJointsBox");
    form->addRow(QString(), allJoints_);
    sheetA_ = new QLineEdit;
    sheetA_->setObjectName("sheetSizeAField");
    sheetB_ = new QLineEdit;
    sheetB_->setObjectName("sheetSizeBField");
    for (QLineEdit* e : {sheetA_, sheetB_}) e->setPlaceholderText(txt("ui.shellSheets.sheetSizeNone"));
    auto* sheetRow = new QHBoxLayout;
    sheetRow->addWidget(sheetA_);
    sheetRow->addWidget(new QLabel(QStringLiteral("×")));
    sheetRow->addWidget(sheetB_);
    form->addRow(txt("ui.shellSheets.sheetSize"), sheetRow);
    tabLength_ = field("tabLengthField", sheet::SHEET_TAB_LENGTH);
    form->addRow(txt("ui.shellSheets.tabLength"), tabLength_);
    tabCount_ = new QSpinBox;
    tabCount_->setObjectName("tabCountField");
    tabCount_->setRange(0, 999);
    tabCount_->setSpecialValueText(txt("ui.shellSheets.byPitch"));
    form->addRow(txt("ui.shellSheets.tabCount"), tabCount_);
    pitch_ = field("tabPitchField", sheet::SHEET_TAB_PITCH);
    form->addRow(txt("ui.shellSheets.tabPitch"), pitch_);
    clearance_ = field("clearanceField", sheet::SHEET_TAB_CLEARANCE);
    form->addRow(txt("ui.shellSheets.clearance"), clearance_);
    overhang_ = field("overhangField", 0);
    form->addRow(txt("ui.shellSheets.overhang"), overhang_);
    relief_ = new QComboBox;
    relief_->setObjectName("reliefBox");
    relief_->addItem(txt("ui.shellSheets.reliefNone"), "none");
    relief_->addItem(txt("ui.shellSheets.reliefDogbone"), "dogbone");
    form->addRow(txt("ui.shellSheets.relief"), relief_);
    reliefDiameter_ = new QLineEdit;
    reliefDiameter_->setObjectName("reliefDiameterField");
    reliefDiameter_->setPlaceholderText(txt("ui.shellSheets.reliefDiameterAuto"));
    form->addRow(txt("ui.shellSheets.reliefDiameter"), reliefDiameter_);
    flangeWidth_ = field("flangeWidthField", sheet::SHEET_BOLT_FLANGE_WIDTH);
    form->addRow(txt("ui.shellSheets.flangeWidth"), flangeWidth_);
    flangeSide_ = new QComboBox;
    flangeSide_->setObjectName("flangeSideBox");
    flangeSide_->addItem(txt("ui.shellSheets.flangeInside"), "inside");
    flangeSide_->addItem(txt("ui.shellSheets.flangeOutside"), "outside");
    form->addRow(txt("ui.shellSheets.flangeSide"), flangeSide_);
    flangeThread_ = field("flangeThreadField", sheet::SHEET_BOLT_D);
    form->addRow(txt("ui.shellSheets.flangeThread"), flangeThread_);
    flangePitch_ = field("flangePitchField", sheet::SHEET_BOLT_PITCH);
    form->addRow(txt("ui.shellSheets.flangePitch"), flangePitch_);
    flangeGap_ = field("flangeGapField", sheet::SHEET_BOLT_CORNER_GAP);
    form->addRow(txt("ui.shellSheets.flangeGap"), flangeGap_);
    lay->addLayout(form);
    joints_ = new QTableWidget(0, 4);
    joints_->setObjectName("jointsTable");
    joints_->setHorizontalHeaderLabels({txt("ui.shellSheets.joint"), txt("ui.shellSheets.kind"), txt("ui.shellSheets.method"),
                                        txt("ui.shellSheets.top")});
    joints_->horizontalHeader()->setStretchLastSection(true);
    joints_->verticalHeader()->hide();
    joints_->setMinimumHeight(200);
    lay->addWidget(joints_);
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
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    lay->addLayout(buttons);
    connect(ok, &QPushButton::clicked, this, &ShellSheetsDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &ShellSheetsDialog::reject);
    for (QLineEdit* e : {radius_, sheetA_, sheetB_, tabLength_, pitch_, clearance_, overhang_, reliefDiameter_, flangeWidth_, flangeThread_, flangePitch_, flangeGap_})
        connect(e, &QLineEdit::editingFinished, this, &ShellSheetsDialog::recompute);
    connect(tabCount_, &QSpinBox::valueChanged, this, &ShellSheetsDialog::recompute);
    connect(method_, &QComboBox::currentIndexChanged, this, &ShellSheetsDialog::recompute);
    connect(relief_, &QComboBox::currentIndexChanged, this, &ShellSheetsDialog::recompute);
    connect(flangeSide_, &QComboBox::currentIndexChanged, this, &ShellSheetsDialog::recompute);
    connect(allJoints_, &QCheckBox::toggled, this, &ShellSheetsDialog::recompute);
}

void ShellSheetsDialog::open(const std::string& source, const std::string& assembly) {
    source_ = source, assembly_ = assembly;
    overrides_ = Json::object();
    Json p = Json::object();
    if (!assembly.empty()) {
        const auto d = api::core(s_).document().document;
        const int i = d->elementIndex(assembly);
        if (i >= 0 && d->elements()[size_t(i)].generated()) p = d->elements()[size_t(i)].generated()->value("params", Json::object());
    }
    filling_ = true;
    radius_->setText(p.contains("radius") ? num(p["radius"].get<double>()) : QString());
    method_->setCurrentIndex(std::max(0, method_->findData(QString::fromStdString(p.value("method", std::string("tabSlot"))))));
    allJoints_->setChecked(p.value("allJoints", false));
    const bool sized = p.contains("sheetSize") && p["sheetSize"].is_array() && p["sheetSize"].size() == 2;
    sheetA_->setText(sized ? num(p["sheetSize"][0].get<double>()) : QString());
    sheetB_->setText(sized ? num(p["sheetSize"][1].get<double>()) : QString());
    const Json t = p.value("tab", Json::object());
    tabLength_->setText(num(t.value("length", sheet::SHEET_TAB_LENGTH)));
    tabCount_->setValue(t.value("count", 0));
    pitch_->setText(num(t.value("pitch", sheet::SHEET_TAB_PITCH)));
    clearance_->setText(num(t.value("clearance", sheet::SHEET_TAB_CLEARANCE)));
    overhang_->setText(num(t.value("overhang", 0.0)));
    relief_->setCurrentIndex(t.value("relief", "none") == "dogbone" ? 1 : 0);
    reliefDiameter_->setText(t.contains("reliefDiameter") ? num(t["reliefDiameter"].get<double>()) : QString());
    const Json f = p.value("flange", Json::object());
    flangeWidth_->setText(num(f.value("width", sheet::SHEET_BOLT_FLANGE_WIDTH)));
    flangeSide_->setCurrentIndex(f.value("side", "inside") == "outside" ? 1 : 0);
    flangeThread_->setText(num(f.value("d", sheet::SHEET_BOLT_D)));
    flangePitch_->setText(num(f.value("pitch", sheet::SHEET_BOLT_PITCH)));
    flangeGap_->setText(num(f.value("gap", sheet::SHEET_BOLT_CORNER_GAP)));
    if (p.contains("joints")) overrides_ = p["joints"];
    filling_ = false;
    recompute();
    show();
    raise();
}

Json ShellSheetsDialog::params() const {
    Json p = Json::object();
    auto number = [](const QLineEdit* e) { return parseDecimal(e->text()); };
    if (auto r = number(radius_)) p["radius"] = *r;
    p["method"] = method_->currentData().toString().toStdString();
    if (allJoints_->isChecked()) p["allJoints"] = true;
    if (auto a = number(sheetA_), b = number(sheetB_); a && b && *a > 0 && *b > 0) p["sheetSize"] = Json::array({*a, *b});
    Json t = Json::object();
    if (auto v = number(tabLength_)) t["length"] = *v;
    if (tabCount_->value() > 0) t["count"] = tabCount_->value();
    if (auto v = number(pitch_)) t["pitch"] = *v;
    if (auto v = number(clearance_)) t["clearance"] = *v;
    if (auto v = number(overhang_)) t["overhang"] = *v;
    t["relief"] = relief_->currentData().toString().toStdString();
    if (auto v = number(reliefDiameter_)) t["reliefDiameter"] = *v;
    p["tab"] = t;
    bool flange = p["method"] == "flange";
    for (const auto& [key, ov] : overrides_.items()) flange = flange || ov.value("method", "") == "flange";
    if (flange) {
        Json f = Json::object();
        if (auto v = number(flangeWidth_)) f["width"] = *v;
        f["side"] = flangeSide_->currentData().toString().toStdString();
        if (auto v = number(flangeThread_)) f["d"] = *v;
        if (auto v = number(flangePitch_)) f["pitch"] = *v;
        if (auto v = number(flangeGap_)) f["gap"] = *v;
        p["flange"] = f;
    }
    if (!overrides_.empty()) p["joints"] = overrides_;
    return p;
}

QComboBox* ShellSheetsDialog::jointKindBox(int r) const { return qobject_cast<QComboBox*>(joints_->cellWidget(r, 1)); }
QComboBox* ShellSheetsDialog::jointMethodBox(int r) const { return qobject_cast<QComboBox*>(joints_->cellWidget(r, 2)); }
QComboBox* ShellSheetsDialog::jointTopBox(int r) const { return qobject_cast<QComboBox*>(joints_->cellWidget(r, 3)); }

void ShellSheetsDialog::recompute() {
    if (filling_ || source_.empty()) return;
    auto l = api_sheet::of(s_).shellSheetsLayout(source_, params(), assembly_);
    if (!l) {
        layout_ = Json();
        joints_->setRowCount(0);
        summary_->setText(errorText(l.error()));
        return;
    }
    layout_ = *l;
    fillTable();
    QString warn;
    for (const auto& w : layout_["warnings"]) warn += "\n" + text("ui.shellSheets.warning." + w["code"].get<std::string>(),
                                                                     {{"name", QString::fromStdString(w.value("name", ""))}});
    summary_->setText(text("ui.shellSheets.summary", {{"parts", QString::number(layout_["parts"].size())},
                                                       {"walls", QString::number(layout_["walls"].size())},
                                                       {"joints", QString::number(layout_["joints"].size())}}) + warn);
}

void ShellSheetsDialog::fillTable() {
    filling_ = true;
    const Json& js = layout_["joints"];
    const Json& ws = layout_["walls"];
    auto wallName = [](int i) { return text("ui.shellSheets.wall", {{"n", QString::number(i + 1)}}); };
    joints_->setRowCount(int(js.size()));
    auto combo = [this](int r, int col, const QString& name, const char* field) {
        auto* c = qobject_cast<QComboBox*>(joints_->cellWidget(r, col));
        if (c) return c;
        c = new QComboBox;
        c->setObjectName(name);
        joints_->setCellWidget(r, col, c);
        connect(c, &QComboBox::currentIndexChanged, this, [this, c, field] {
            if (filling_) return;
            overrides_[c->property("jointKey").toString().toStdString()][field] = c->currentData().toString().toStdString();
            QMetaObject::invokeMethod(this, &ShellSheetsDialog::recompute, Qt::QueuedConnection);
        });
        return c;
    };
    for (int r = 0; r < int(js.size()); ++r) {
        const Json& j = js[size_t(r)];
        const QString key = QString::fromStdString(j["key"].get<std::string>());
        const int a = j["walls"][0], b = j["walls"][1];
        auto* item = new QTableWidgetItem(wallName(a) + " — " + wallName(b));
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        joints_->setItem(r, 0, item);
        auto* kind = combo(r, 1, QString("jointKind%1").arg(r), "kind");
        auto* method = combo(r, 2, QString("jointMethod%1").arg(r), "method");
        auto* top = combo(r, 3, QString("jointTop%1").arg(r), "top");
        for (QComboBox* c : {kind, method, top}) c->setProperty("jointKey", key), c->clear();
        kind->addItem(txt("ui.shellSheets.bend"), "bend");
        kind->addItem(txt("ui.shellSheets.jointKind"), "joint");
        kind->setCurrentIndex(j["kind"] == "bend" ? 0 : 1);
        method->addItem(txt("ui.shellSheets.tabSlot"), "tabSlot");
        method->addItem(txt("ui.shellSheets.butt"), "butt");
        method->addItem(txt("ui.shellSheets.weld"), "weld");
        method->addItem(txt("ui.shellSheets.flange"), "flange");
        method->setCurrentIndex(std::max(0, method->findData(QString::fromStdString(j["method"].get<std::string>()))));
        method->setEnabled(j["kind"] == "joint");
        top->addItem(wallName(a), QString::fromStdString(ws[size_t(a)]["key"].get<std::string>()));
        top->addItem(wallName(b), QString::fromStdString(ws[size_t(b)]["key"].get<std::string>()));
        top->setCurrentIndex(j["top"].is_string() && j["top"] == ws[size_t(b)]["key"] ? 1 : 0);
        top->setEnabled(j["kind"] == "joint");
    }
    joints_->resizeColumnsToContents();
    filling_ = false;
}

void ShellSheetsDialog::accept() {
    auto r = api_sheet::of(s_).shellSheets(source_, params(), assembly_);
    if (!r) {
        emit commandFailed(r.error());
        return;
    }
    hide();
    emit done(QString::fromStdString(*r));
}

}
