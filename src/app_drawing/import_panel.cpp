// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/import_panel.h"
#include "app_widgets/app_settings_api.h"
#include "app_widgets/panel_header_api.h"
#include "app_widgets/choice_box.h"

#include "app_widgets/messages.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include <cmath>

namespace construe::app {

ImportPanel::ImportPanel(QWidget* parent) : QWidget(parent) {
    setObjectName("importPanel");
    auto* ev = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(txt("ui.common.import"), app_widgets::PanelHeader::CommandButtons{"importOk", "importCancel"});
    ev->addWidget(head->widget());
    file_ = new QLabel;
    file_->setObjectName("importFile");
    file_->setWordWrap(true);
    ev->addWidget(file_);
    auto* how = new ChoiceBox({{"body", txt("ui.import.importAsBody"), "importAsBody"}, {"recognize", txt("ui.common.recognizeDesign"), "importRecognize"}});
    how->setObjectName("importAs");
    how_ = how;
    ev->addWidget(how);
    auto* form = new QFormLayout;
    auto fill = [](QComboBox* c, const QStringList& values) {
        for (const auto& v : values) c->addItem(v == "0" ? QString(txt("ui.common.off")) : v + txt("ui.common.mm"), v);
    };
    heal_ = new QComboBox;
    heal_->setObjectName("importHeal");
    fill(heal_, HEAL_TOLERANCES);
    healLabel_ = new QLabel(txt("ui.import.shapeHealingTolerance"));
    form->addRow(healLabel_, heal_);
    round_ = new QComboBox;
    round_->setObjectName("importRound");
    fill(round_, ROUND_TOLERANCES);
    form->addRow(txt("ui.import.dimensionRounding"), round_);
    ev->addLayout(form);
    ev->addStretch(1);
    connect(how_, &QComboBox::currentIndexChanged, this, &ImportPanel::update);
    head->onAccepted(this, [this] { emit accepted(); });
    head->onCancelled(this, [this] { emit cancelled(); });
    update();
}

void ImportPanel::select(QComboBox* c, double mm) {
    int best = 0;
    for (int i = 0; i < c->count(); ++i)
        if (std::abs(c->itemData(i).toString().toDouble() - mm) < std::abs(c->itemData(best).toString().toDouble() - mm)) best = i;
    c->setCurrentIndex(best);
}

void ImportPanel::reset(const QString& file, bool mesh, double healTolerance, double roundTolerance) {
    mesh_ = mesh;
    file_->setText(file);
    how_->setCurrentIndex(0);
    select(heal_, healTolerance);
    select(round_, roundTolerance);
    update();
}

void ImportPanel::update() {
    heal_->setEnabled(!mesh_);
    healLabel_->setEnabled(!mesh_);
    round_->setEnabled(recognize());
}

}
