// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel.h"
#include "app_widgets/choice_box.h"

#include "app_features/panel_model.h"
#include "app_widgets/messages.h"

#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <cmath>

namespace construe::app {

namespace {

struct FieldSpec {
    const char* key;
    const char* object;
    const char* label;
    bool integer;
};
const FieldSpec FIELDS[] = {
    {"tab.count", "tabSlotCount", "ui.tabSlot.count", true},
    {"tab.length", "tabSlotLength", "ui.tabSlot.length", false},
    {"tab.pitch", "tabSlotPitch", "ui.tabSlot.pitch", false},
    {"tab.offset", "tabSlotOffset", "ui.tabSlot.offset", false},
    {"tab.height", "tabSlotHeight", "ui.tabSlot.height", false},
    {"tab.clearance", "tabSlotClearance", "ui.tabSlot.clearance", false},
    {"thicknessClearance", "tabSlotThicknessClearance", "ui.tabSlot.thicknessClearance", false},
    {"gap", "tabSlotGap", "ui.tabSlot.gap", false},
};

const Json* valueAt(const Json& def, const std::string& key) {
    if (key.rfind("tab.", 0) == 0) {
        if (!def.contains("tab")) return nullptr;
        const std::string k = key.substr(4);
        return def["tab"].contains(k) ? &def["tab"][k] : nullptr;
    }
    return def.contains(key) ? &def[key] : nullptr;
}

}

TabSlotPanel::TabSlotPanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("name.feature.tabSlot"), parent, Profiles::Hidden) {
    setObjectName("tabSlotPanel");
    for (const auto& fs : FIELDS) {
        auto* f = fs.integer ? newNumberField() : newPlainDimensionField(fs.key);
        f->setNumberOnly(true);
        f->setAllowEmpty(true);
        f->widget()->setObjectName(fs.object);
        fields_[fs.key] = f;
        if (fs.integer) bindParam(f->widget(), {fs.key});
        form_->addRow(txt(fs.label), dimRow(f->widget()));
        connect(f->widget(), &QLineEdit::textEdited, this, &TabSlotPanel::changed);
    }
    relief_ = new ChoiceBox({{"none", txt("ui.tabSlot.reliefNone"), "tabSlotReliefNone"},
                             {"dogbone", txt("ui.tabSlot.reliefDogbone"), "tabSlotReliefDogbone"}});
    relief_->setObjectName("tabSlotRelief");
    form_->addRow(txt("ui.tabSlot.relief"), relief_);
    connect(relief_, &ChoiceBox::chosen, this, [this] { changed(); });
    addSectionOf("tabSlotClearances", "ui.panelSection.clearancesRelief",
                 {fields_["tab.clearance"]->widget(), fields_["thicknessClearance"]->widget(), fields_["gap"]->widget(), relief_});
}

void TabSlotPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    sketch_.clear();
    regions_.reset();
    parts_ = Json::array();
    zone_ = 1;
    fields_["tab.count"]->widget()->setPlaceholderText(txt("ui.tabSlot.byPitch"));
    fields_["tab.length"]->widget()->setPlaceholderText(plainNumber(sheet::SHEET_TAB_LENGTH));
    fields_["tab.pitch"]->widget()->setPlaceholderText(plainNumber(sheet::SHEET_TAB_PITCH));
    fields_["tab.offset"]->widget()->setPlaceholderText(plainNumber(sheet::SHEET_TAB_LENGTH));
    fields_["tab.height"]->widget()->setPlaceholderText("0");
    fields_["tab.clearance"]->widget()->setPlaceholderText(plainNumber(sheet::SHEET_TAB_CLEARANCE));
    fields_["thicknessClearance"]->widget()->setPlaceholderText(plainNumber(sheet::SHEET_TAB_CLEARANCE));
    fields_["gap"]->widget()->setPlaceholderText("0");
    for (auto& [k, f] : fields_) f->widget()->clear();
    relief_->setCurrent("none");
    changed();
}

void TabSlotPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::TabSlot) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    parts_ = def["parts"];
    zone_ = def.value("zone", 1);
    for (const auto& fs : FIELDS)
        if (const Json* v = valueAt(def, fs.key)) fields_[fs.key]->widget()->setText(plainNumber(v->get<double>()));
    if (def.contains("tab") && def["tab"].contains("relief")) relief_->setCurrent(QString::fromStdString(def["tab"]["relief"].get<std::string>()));
    changed();
}

bool TabSlotPanel::canAccept() const {
    if (parts_.size() != 2) return false;
    for (const auto& [k, f] : fields_)
        if (!f->widget()->text().trimmed().isEmpty() && !f->number()) return false;
    return true;
}

Json TabSlotPanel::definition() const {
    Json def = {{"type", "tabSlot"}, {"parts", parts_}};
    if (zone_ != 1) def["zone"] = zone_;
    Json tab = Json::object();
    for (const auto& fs : FIELDS) {
        const auto n = fields_.at(fs.key)->number();
        if (!n) continue;
        const std::string key = fs.key;
        const Json v = fs.integer ? Json(int(std::lround(*n))) : Json(*n);
        if (key.rfind("tab.", 0) == 0) tab[key.substr(4)] = v;
        else def[key] = v;
    }
    if (relief_->current() == "dogbone") tab["relief"] = "dogbone";
    if (!tab.empty()) def["tab"] = tab;
    return def;
}

}
