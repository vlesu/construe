// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/panel_header_api.h"
#include "app_widgets/messages.h"
#include "app_service/settings_panel.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <map>
#include <utility>

namespace construe::app {

SettingsPanel::SettingsPanel(QWidget* parent) : QWidget(parent) {
    setObjectName("settingsPanel");
    auto* sv = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(txt("ui.docSettings.documentSettings"), app_widgets::PanelHeader::CommandButtons{"settingsOk", "settingsCancel"});
    sv->addWidget(head->widget());
    auto* form = new QFormLayout;
    length_ = new QComboBox;
    length_->setObjectName("settingsLength");
    for (const DocumentUnit& u : documentLengthUnits()) length_->addItem(QString::fromUtf8(txt(u.list)), QString(u.id));
    form->addRow(txt("ui.docSettings.lengthUnits"), length_);
    angle_ = new QComboBox;
    angle_->setObjectName("settingsAngle");
    for (const DocumentUnit& u : documentAngleUnits()) angle_->addItem(QString::fromUtf8(txt(u.list)), QString(u.id));
    form->addRow(txt("ui.docSettings.angleUnits"), angle_);
    grid_ = new QLineEdit;
    grid_->setObjectName("settingsGrid");
    form->addRow(txt("ui.docSettings.sketchGridStep"), grid_);
    sv->addLayout(form);
    sv->addStretch(1);
    head->onAccepted(this, [this] { emit accepted(); });
    head->onCancelled(this, [this] { emit cancelled(); });
}

namespace {
double mmPerUnit(const std::string& unit) {
    for (const DocumentUnit& u : documentLengthUnits())
        if (unit == u.id) return u.mm;
    return 1.0;
}
}

void SettingsPanel::load(const std::string& lengthUnit, const std::string& angleUnit, double gridStepMm) {
    length_->setCurrentIndex(std::max(0, length_->findData(QString::fromStdString(lengthUnit))));
    angle_->setCurrentIndex(std::max(0, angle_->findData(QString::fromStdString(angleUnit))));
    grid_->setText(plainNumber(gridStepMm / mmPerUnit(lengthUnit)));
}

std::optional<double> SettingsPanel::gridStepMm() const {
    QString t = grid_->text().trimmed();
    t.replace(',', '.');
    bool ok = false;
    const double v = t.toDouble(&ok);
    if (!ok || !(v > 0)) return std::nullopt;
    return v * mmPerUnit(lengthUnit());
}

std::string SettingsPanel::lengthUnit() const { return length_->currentData().toString().toStdString(); }
std::string SettingsPanel::angleUnit() const { return angle_->currentData().toString().toStdString(); }

const std::vector<DocumentUnit>& documentLengthUnits() {
    static const std::vector<DocumentUnit> t = {
        {"mm", "ui.common.mm2", "ui.common.mm2", "", 1.0},          {"cm", "ui.common.cm", "ui.common.cm", "", 10.0},
        {"m", "ui.common.m", "ui.common.m", "", 1000.0},            {"in", "ui.docSettings.in", "ui.docSettings.in", "", 25.4},
        {"ft", "ui.docSettings.ft", "ui.docSettings.ft", "", 304.8}};
    return t;
}

const std::vector<DocumentUnit>& documentAngleUnits() {
    static const std::vector<DocumentUnit> t = {{"deg", "ui.docSettings.degrees", "", "°"},
                                                {"rad", "ui.docSettings.radians", "ui.docSettings.rad", ""}};
    return t;
}

namespace {
QString unitStatus(const std::vector<DocumentUnit>& table, const std::string& id, bool fallbackFirst) {
    const DocumentUnit* u = nullptr;
    for (const DocumentUnit& x : table)
        if (id == x.id) u = &x;
    if (!u && !fallbackFirst) return QString::fromStdString(id);
    if (!u) u = &table.front();
    return *u->status ? QString::fromUtf8(txt(u->status)) : QString::fromUtf8(u->symbol);
}
}

QString unitsStatusText(const std::string& lengthUnit, const std::string& angleUnit) {
    return unitStatus(documentLengthUnits(), lengthUnit, false) + ", " + unitStatus(documentAngleUnits(), angleUnit, true);
}

}
