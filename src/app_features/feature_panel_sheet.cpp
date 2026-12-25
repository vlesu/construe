// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet_metal.h"
#include "kernel/tessellation.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "app_features/widgets.h"
#include "app_features/dim_manipulator.h"
#include "app_features/feature_panel_sheet.h"

#include "app_features/panel_model.h"
#include "app_widgets/flip_button.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "api_library/catalogs.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api/core.h"
#include "base_util/number_format.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cctype>
#include <functional>
#include <numbers>
#include <tuple>
#include <utility>

namespace construe::app {

namespace {

constexpr double SHEET_PANEL_THICKNESS = 2, SHEET_PANEL_RADIUS = 2, SHEET_PANEL_WIDTH = 20, SHEET_PANEL_FLANGE_LENGTH = 20;

QString mmText(PanelModel& m, double mm) { return plainNumber(mm / expr::lengthFactor(api_variables::of(m.session()).units().length)); }

constexpr double SHEET_PANEL_LARGE_RADIUS_FACTOR = 10;

constexpr double SHEET_PANEL_TEARDROP_ANGLE = 225, SHEET_PANEL_ROLL_ANGLE = 270, SHEET_PANEL_JOG_HEIGHT = 10;
constexpr double SHEET_PANEL_FORM_DIAMETER = 10, SHEET_PANEL_FORM_HEIGHT = 2, SHEET_PANEL_FORM_LENGTH = 30, SHEET_PANEL_FORM_WIDTH = 10;

QString degText(const std::string& unit, double deg) { return unit == "rad" ? plainNumber(deg * std::numbers::pi / 180) : plainNumber(deg); }

}

bool SheetPanel::pick(const PickTarget& t) {
    if (t.kind == PickTarget::Kind::SketchEntity) return picksRegions() && pickProfileSketch(t);
    if (t.kind != PickTarget::Kind::Region) return false;
    toggleRegion(t.body, t.name);
    return true;
}

ExprField* SheetPanel::exprRow(const QString& label, const char* name, const char* param, QWidget* extra) {
    auto* row = new QHBoxLayout;
    auto* f = *param ? newPlainDimensionField(param) : newNumberField();
    f->widget()->setObjectName(name);
    row->addWidget(dimRow(f->widget()), 1);
    if (extra) row->addWidget(extra);
    (rowsTo_ ? rowsTo_ : static_cast<QFormLayout*>(form_))->addRow(label, row);
    connect(f->widget(), &QLineEdit::textEdited, this, &SheetPanel::changed);
    return f;
}

QToolButton* SheetPanel::flip(const char* name, const QString& tip) {
    auto* b = new FlipButton(name, tip);
    connect(b, &QToolButton::toggled, this, &SheetPanel::changed);
    return b;
}

void SheetPanel::addSettingsSection(const std::string& prefix, bool part, bool withRelief, const QString& title) {
    partBlocks_ = part;
    settings_ = form_->addSection(QString::fromStdString(prefix + "Reliefs"), title);
    auto cap = [](const char* key) {
        std::string k = key;
        if (k == "neighbourTrim") k = "trim";
        k[0] = char(std::toupper(static_cast<unsigned char>(k[0])));
        return k;
    };
    struct PartSpec {
        const char* flag;
        const char* value;
        bool flagDefault;
        const char* label;
        const char* placeholder;
    };
    struct BlockSpec {
        const char* key;
        const char* title;
        const char* onLabel;
        bool onDefault;
        std::vector<PartSpec> parts;
        const char* hint;
    };
    std::vector<BlockSpec> specs;
    if (withRelief)
        specs.push_back({"relief", "ui.feature.reliefBlock", "ui.feature.reliefOn", true,
                         {{nullptr, "width", false, "ui.feature.reliefWidthW", "ui.feature.thickness2"},
                          {"straight", "depth", true, "ui.feature.reliefStraight", "ui.feature.reliefDepthDefault"},
                          {"bottom", "bottomRadius", false, "ui.feature.reliefBottom", "ui.feature.halfWidth"},
                          {"edge", "edgeRadius", false, "ui.feature.reliefEdgeRound", "ui.feature.halfThickness"}},
                         "ui.feature.reliefHint"});
    specs.push_back({"edgeRelief", "ui.feature.edgeReliefBlock", "ui.feature.edgeReliefOn", false,
                     {{nullptr, "width", false, "ui.feature.reliefWidthW", "ui.feature.halfThickness"},
                      {"overrun", "gap", true, "ui.feature.edgeReliefOverrun", "ui.feature.thickness2"},
                      {"inner", "innerRadius", false, "ui.feature.edgeReliefInner", "ui.feature.halfWidth"},
                      {"edge", "edgeRadius", false, "ui.feature.reliefEdgeRound", "ui.feature.halfThickness"}},
                     "ui.feature.edgeReliefHint"});
    specs.push_back({"neighbourTrim", "ui.feature.trimBlock", "ui.feature.trimOn", false,
                     {{nullptr, "gap", false, "ui.feature.trimGap", "ui.feature.trimGapDefault"}}, "ui.feature.trimTip"});
    specs.push_back({"perforation", "ui.feature.perfBlock", "ui.feature.perfOn", false,
                     {{nullptr, "slot", false, "ui.feature.perfSlotL", "ui.feature.perfSlotDefault"},
                      {nullptr, "bridge", false, "ui.feature.perfBridgeL", "ui.feature.thickness2"}},
                     "ui.feature.perfHint"});
    for (const auto& sp : specs) {
        auto* blockBox = new QWidget;
        auto* form = new QFormLayout(blockBox);
        form->setContentsMargins(0, 0, 0, 0);
        form->setVerticalSpacing(PANEL_ROW_SPACING_PX);
        settings_->form()->addRow(blockBox);
        rowsTo_ = form;
        const std::string name = prefix + cap(sp.key);
        Block b;
        b.key = sp.key;
        b.onDefault = sp.onDefault;
        auto* title = new QLabel(txt(sp.title));
        QFont tf = title->font();
        tf.setBold(true);
        title->setFont(tf);
        form->addRow(title);
        if (!part) {
            b.asSheet = new QCheckBox(txt("ui.feature.asSheet"));
            b.asSheet->setObjectName(QString::fromStdString(name + "AsSheet"));
            b.asSheet->setChecked(true);
            form->addRow(b.asSheet);
            connect(b.asSheet, &QCheckBox::toggled, this, &SheetPanel::changed);
        }
        b.on = new QCheckBox(txt(sp.onLabel));
        b.on->setObjectName(QString::fromStdString(name));
        b.on->setChecked(sp.onDefault);
        if (std::string(sp.key) == "neighbourTrim") b.on->setToolTip(txt("ui.feature.trimTip"));
        form->addRow(b.on);
        connect(b.on, &QCheckBox::toggled, this, &SheetPanel::changed);
        for (const auto& ps : sp.parts) {
            BlockPart bp;
            bp.flag = ps.flag, bp.value = ps.value, bp.flagDefault = ps.flagDefault;
            std::string v = ps.value;
            v[0] = char(std::toupper(static_cast<unsigned char>(v[0])));
            const std::string param = std::string(sp.key) + "." + ps.value;
            if (ps.flag) {
                std::string fl = ps.flag;
                fl[0] = char(std::toupper(static_cast<unsigned char>(fl[0])));
                bp.box = new QCheckBox(txt(ps.label));
                bp.box->setObjectName(QString::fromStdString(name + fl));
                bp.box->setChecked(ps.flagDefault);
                connect(bp.box, &QCheckBox::toggled, this, &SheetPanel::changed);
                bp.field = newPlainDimensionField(param);
                bp.field->widget()->setObjectName(QString::fromStdString(name + v));
                auto* row = new QHBoxLayout;
                row->addWidget(dimRow(bp.field->widget()), 1);
                form->addRow(bp.box, row);
                connect(bp.field->widget(), &QLineEdit::textEdited, this, &SheetPanel::changed);
            } else {
                bp.field = exprRow(txt(ps.label), (name + v).c_str(), param.c_str());
            }
            bp.field->setAllowEmpty(true);
            bp.field->widget()->setPlaceholderText(part ? txt(ps.placeholder) : txt("ui.feature.asSheet"));
            b.parts.push_back(bp);
        }
        if (sp.hint && std::string(sp.key) != "neighbourTrim") {
            auto* hint = new QLabel(txt(sp.hint));
            hint->setWordWrap(true);
            hint->setEnabled(false);
            form->addRow(hint);
        }
        if (std::string(sp.key) == "perforation") addBendSettings(prefix, form, !part);
        blocks_.push_back(std::move(b));
    }
    rowsTo_ = nullptr;
}

Json SheetPanel::sheetBlock(const char* key) const {
    const auto d = model_.doc();
    for (const auto& fp : d->active().features())
        if (fp && fp->type() == doc::FeatureType::SheetMetal) {
            const Json& def = fp->pattern()->def();
            if (def.contains(key) && def[key].is_object()) return def[key];
        }
    return nullptr;
}

void SheetPanel::loadBlock(Block& b, const Json& j, const Json& base, bool present) {
    const std::string lu = lengthUnit();
    b.on->setChecked(present ? j.value("enabled", true) : b.onDefault);
    for (auto& p : b.parts) {
        if (p.box) p.box->setChecked(j.contains(p.flag) && j[p.flag].is_boolean() ? j[p.flag].get<bool>()
                                     : base.contains(p.flag) && base[p.flag].is_boolean() ? base[p.flag].get<bool>()
                                                                                          : p.flagDefault);
        p.field->widget()->clear();
        if (j.contains(p.value) && j[p.value].is_string()) p.field->widget()->setText(displayExpr(j[p.value].get<std::string>(), lu));
    }
}

void SheetPanel::resetBlocks() {
    resetBendSettings();
    for (auto& b : blocks_) {
        if (b.asSheet) b.asSheet->setChecked(true);
        if (partBlocks_) {
            loadBlock(b, Json::object(), Json::object(), false);
        } else {
            const Json sb = sheetBlock(b.key);
            const bool present = sb.is_object() || std::string(b.key) == "relief";
            loadBlock(b, sb.is_object() ? sb : Json::object(), Json::object(), present);
        }
    }
}

void SheetPanel::loadBlocks(const Json& def) {
    resetBlocks();
    loadBendSettings(def);
    for (auto& b : blocks_) {
        if (!def.contains(b.key) || !def[b.key].is_object()) continue;
        if (b.asSheet) b.asSheet->setChecked(false);
        const Json base = partBlocks_ ? Json(nullptr) : sheetBlock(b.key);
        loadBlock(b, def[b.key], base.is_object() ? base : Json::object(), true);
    }
}

void SheetPanel::writeBlocks(Json& def) const {
    for (const auto& b : blocks_) {
        const std::string key = b.key;
        if (b.asSheet && b.asSheet->isChecked()) continue;
        Json j = Json::object();
        const bool full = !partBlocks_;
        if (full || !b.on->isChecked()) j["enabled"] = b.on->isChecked();
        for (const auto& p : b.parts) {
            if (p.box && (full || p.box->isChecked() != p.flagDefault)) j[p.flag] = p.box->isChecked();
            if (!p.field->widget()->text().trimmed().isEmpty()) j[p.value] = p.field->expression();
        }
        if (partBlocks_) {
            if (key == "relief" && b.on->isChecked() && j.empty()) continue;
            if ((key == "edgeRelief" || key == "perforation") && !b.on->isChecked()) continue;
        }
        def[key] = j;
    }
    writeBendSettings(def);
}

void SheetPanel::showBlocksState() {
    for (const auto& b : blocks_) {
        const bool own = !b.asSheet || !b.asSheet->isChecked();
        b.on->setEnabled(own);
        for (const auto& p : b.parts) {
            if (p.box) p.box->setEnabled(own && b.on->isChecked());
            const bool fieldOn = own && b.on->isChecked() && (!p.box || p.box->isChecked());
            p.field->widget()->setEnabled(fieldOn);
            if (auto* d = DimensionField::of(p.field->widget())) d->widget()->setEnabled(fieldOn);
            showExprState(p.field, expr::LENGTH);
        }
    }
    showBendSettingsState();
}

void SheetPanel::addBendRows(const std::string& prefix, ExprField* radius) {
    bendRadius_ = radius;
    largeRadius_ = new QLabel(txt("ui.feature.largeRadiusHint"));
    largeRadius_->setObjectName(QString::fromStdString(prefix + "LargeRadius"));
    largeRadius_->setWordWrap(true);
    form_->addRow(QString(), largeRadius_);
    steps_ = exprRow(txt("ui.feature.stepBending"), (prefix + "Steps").c_str(), "");
    bindParam(steps_->widget(), {"stepped.count"});
    steps_->setAllowEmpty(true);
    steps_->widget()->setPlaceholderText(txt("ui.feature.stepBendingNone"));
    pitch_ = exprRow(txt("ui.feature.stepPitch"), (prefix + "StepPitch").c_str(), "stepped.pitch");
    bindParam(pitch_->widget(), {"stepped.pitch"});
    pitch_->setAllowEmpty(true);
    pitch_->widget()->setPlaceholderText(txt("ui.feature.stepBendingNone"));
    form_->setRowVisibleOf(largeRadius_, false);
}

void SheetPanel::showBendRows(bool on) {
    if (!steps_) return;
    form_->setRowVisibleOf(steps_->widget(), on);
    form_->setRowVisibleOf(pitch_->widget(), on);
    if (!on) form_->setRowVisibleOf(largeRadius_, false);
}

void SheetPanel::resetBendRows() {
    if (steps_) steps_->widget()->clear();
    if (pitch_) pitch_->widget()->clear();
}

void SheetPanel::loadBendRows(const Json& def) {
    if (!steps_ || !def.contains("stepped") || !def["stepped"].is_object()) return;
    const Json& sd = def["stepped"];
    if (sd.contains("count")) steps_->widget()->setText(QString::fromStdString(sd["count"].get<std::string>()));
    if (sd.contains("pitch")) pitch_->widget()->setText(displayExpr(sd["pitch"].get<std::string>(), model_.doc()->lengthUnit()));
}

void SheetPanel::writeBendRows(Json& def) const {
    if (!steps_) return;
    if (!pitch_->widget()->text().trimmed().isEmpty()) def["stepped"] = {{"pitch", pitch_->expression()}};
    else if (!steps_->widget()->text().trimmed().isEmpty()) def["stepped"] = {{"count", steps_->expression()}};
}

void SheetPanel::showBendRowsState() {
    if (!steps_) return;
    showExprState(steps_, expr::Dim{0, 0});
    showExprState(pitch_, expr::LENGTH);
    const api::Session& s = model_.session();
    std::optional<double> T, R;
    const auto d0 = model_.doc();
    for (const auto& fp : d0->active().features())
        if (fp && fp->type() == doc::FeatureType::SheetMetal && !fp->suppressed()) {
            const Json& d = fp->pattern()->def();
            auto value = [&](const char* key) -> std::optional<double> {
                if (!d.contains(key) || !d[key].is_string()) return std::nullopt;
                auto v = api_variables::of(s).checkExpression(d[key].get<std::string>(), expr::LENGTH);
                return v.ok() ? std::optional<double>(v->value) : std::nullopt;
            };
            T = value("thickness"), R = value("radius");
        }
    if (bendRadius_ && !bendRadius_->widget()->text().trimmed().isEmpty()) {
        auto v = api_variables::of(s).checkExpression(bendRadius_->expression(), expr::LENGTH);
        R = v.ok() ? std::optional<double>(v->value) : std::nullopt;
    }
    form_->setRowVisibleOf(largeRadius_, T && R && *T > 0 && *R > SHEET_PANEL_LARGE_RADIUS_FACTOR * *T);
}

void SheetPanel::addBendSettings(const std::string& prefix, QFormLayout* form, bool featureBlock) {
    bendPrefix_ = prefix;
    bendFeatureBlock_ = featureBlock;
    bendGroup_ = new QWidget;
    bendGroup_->setObjectName(QString::fromStdString(prefix + "OwnBends"));
    auto* box = new QVBoxLayout(bendGroup_);
    box->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(txt("ui.feature.bendSettings"));
    QFont tf = title->font();
    tf.setBold(true);
    title->setFont(tf);
    box->addWidget(title);
    bendRowsBox_ = new QVBoxLayout;
    box->addLayout(bendRowsBox_);
    auto* add = new QToolButton;
    add->setObjectName(QString::fromStdString(prefix + "OwnBendAdd"));
    add->setText(txt("ui.feature.bendSettingAdd"));
    add->setToolButtonStyle(Qt::ToolButtonTextOnly);
    connect(add, &QToolButton::clicked, this, [this] {
        int next = 1;
        for (size_t i = 0; i < bendCount_; ++i) next = std::max(next, bendSettings_[i].bend->value() + 1);
        addBendSetting(next, Json::object());
        changed();
    });
    box->addWidget(add);
    auto* hint = new QLabel(txt("ui.feature.bendSettingsHint"));
    hint->setWordWrap(true);
    hint->setEnabled(false);
    box->addWidget(hint);
    form->addRow(bendGroup_);
}

void SheetPanel::addBendSetting(int bend, const Json& perforation) {
    const size_t i = bendCount_;
    if (i == bendSettings_.size()) {
        const std::string name = bendPrefix_ + "OwnBend" + std::to_string(i + 1);
        const std::string param = "bends." + std::to_string(i) + ".perforation.";
        BendSetting r;
        r.row = new QWidget;
        r.row->setObjectName(QString::fromStdString(name));
        auto* rows = new QFormLayout(r.row);
        rows->setContentsMargins(0, 0, 0, 0);
        auto* head = new QHBoxLayout;
        r.bend = new QSpinBox;
        r.bend->setObjectName(QString::fromStdString(name + "Number"));
        r.bend->setRange(1, 9999);
        bindParam(r.bend, {"bends." + std::to_string(i) + ".bend"});
        connect(r.bend, &QSpinBox::valueChanged, this, &SheetPanel::changed);
        head->addWidget(r.bend);
        r.on = new QCheckBox(txt("ui.feature.perfOn"));
        r.on->setObjectName(QString::fromStdString(name + "Perf"));
        connect(r.on, &QCheckBox::toggled, this, &SheetPanel::changed);
        head->addWidget(r.on, 1);
        auto* remove = new QToolButton;
        remove->setObjectName(QString::fromStdString(name + "Remove"));
        remove->setText(QStringLiteral("✕"));
        remove->setToolTip(txt("ui.feature.bendSettingRemove"));
        connect(remove, &QToolButton::clicked, this, [this, i] {
            Json keep = Json::array();
            const Json all = bendSettingsJson();
            for (size_t k = 0; k < all.size(); ++k)
                if (k != i) keep.push_back(all[k]);
            setBendSettings(keep);
            changed();
        });
        head->addWidget(remove);
        rows->addRow(txt("ui.feature.bendNumber"), head);
        const QString asDefault = bendFeatureBlock_ ? txt("ui.feature.asFeature") : txt("ui.feature.asSheet");
        for (auto [field, key, label, suffix] : {std::tuple{&r.slot, "slot", "ui.feature.perfSlotL", "Slot"},
                                                 std::tuple{&r.bridge, "bridge", "ui.feature.perfBridgeL", "Bridge"}}) {
            ExprField* f = newPlainDimensionField(param + key);
            f->widget()->setObjectName(QString::fromStdString(name + suffix));
            f->setAllowEmpty(true);
            f->widget()->setPlaceholderText(asDefault);
            connect(f->widget(), &QLineEdit::textEdited, this, &SheetPanel::changed);
            rows->addRow(txt(label), dimRow(f->widget()));
            *field = f;
        }
        bendRowsBox_->addWidget(r.row);
        bendSettings_.push_back(r);
    }
    const BendSetting& r = bendSettings_[i];
    const std::string lu = lengthUnit();
    const QSignalBlocker b1(r.bend), b2(r.on);
    r.bend->setValue(bend);
    r.on->setChecked(perforation.value("enabled", true) && !perforation.empty());
    for (auto [f, key] : {std::pair{r.slot, "slot"}, std::pair{r.bridge, "bridge"}}) {
        f->widget()->clear();
        if (perforation.contains(key) && perforation[key].is_string()) f->widget()->setText(displayExpr(perforation[key].get<std::string>(), lu));
    }
    r.row->show();
    ++bendCount_;
}

Json SheetPanel::bendSettingsJson() const {
    Json out = Json::array();
    for (size_t i = 0; i < bendCount_; ++i) {
        const BendSetting& r = bendSettings_[i];
        Json pf = {{"enabled", r.on->isChecked()}};
        if (!r.slot->widget()->text().trimmed().isEmpty()) pf["slot"] = r.slot->expression();
        if (!r.bridge->widget()->text().trimmed().isEmpty()) pf["bridge"] = r.bridge->expression();
        out.push_back({{"bend", r.bend->value()}, {"perforation", pf}});
    }
    return out;
}

void SheetPanel::setBendSettings(const Json& rows) {
    for (auto& r : bendSettings_) r.row->hide();
    bendCount_ = 0;
    if (!rows.is_array()) return;
    for (const auto& row : rows)
        if (row.is_object() && row.contains("bend") && row["bend"].is_number() && row.contains("perforation") &&
            row["perforation"].is_object())
            addBendSetting(int(std::lround(row["bend"].get<double>())), row["perforation"]);
}

void SheetPanel::resetBendSettings() {
    if (bendGroup_) setBendSettings(Json::array());
}

void SheetPanel::loadBendSettings(const Json& def) {
    if (bendGroup_) setBendSettings(def.contains("bends") ? def["bends"] : Json::array());
}

void SheetPanel::writeBendSettings(Json& def) const {
    if (bendGroup_ && bendCount_ > 0) def["bends"] = bendSettingsJson();
}

void SheetPanel::showBendSettingsState() {
    for (size_t i = 0; i < bendCount_; ++i)
        for (ExprField* f : {bendSettings_[i].slot, bendSettings_[i].bridge}) {
            const BendSetting& r = bendSettings_[i];
            f->widget()->setEnabled(r.on->isChecked());
            if (auto* d = DimensionField::of(f->widget())) d->widget()->setEnabled(r.on->isChecked());
            showExprState(f, expr::LENGTH);
        }
}

void SheetPanel::dropBendSetting(int bend) {
    if (!bendGroup_ || bendCount_ == 0) return;
    Json keep = Json::array();
    for (auto row : bendSettingsJson()) {
        const int n = row["bend"].get<int>();
        if (n == bend) continue;
        if (n > bend) row["bend"] = n - 1;
        keep.push_back(row);
    }
    setBendSettings(keep);
}

std::string SheetPanel::lengthUnit() const { return model_.doc()->lengthUnit(); }
std::string SheetPanel::angleUnit() const { return model_.doc()->angleUnit(); }

SheetMetalPanel::SheetMetalPanel(PanelModel& model, QWidget* parent) : SheetPanel(model, txt("ui.common.sheetMetalPart"), parent, Profiles::Hidden) {
    setObjectName("sheetMetalPanel");
    thickness_ = exprRow(txt("ui.feature.thickness"), "sheetThickness", "thickness");
    radius_ = exprRow(txt("ui.feature.bendRadius"), "sheetRadius", "radius");
    k_ = exprRow(txt("ui.feature.kFactor"), "sheetKFactor", "");
    bindParam(k_->widget(), {"kFactor"});
    k_->setAllowEmpty(true);
    auto* byMaterial = new QPushButton(txt("ui.feature.sheetByMaterial"));
    byMaterial->setObjectName("sheetByMaterial");
    byMaterial->setToolTip(txt("ui.feature.sheetByMaterialTip"));
    form_->addRow("", byMaterial);
    connect(byMaterial, &QPushButton::clicked, this, [this] {
        if (applyMaterialDefaults()) changed();
    });
    addSettingsSection("sheet", true, true, txt("ui.panelSection.reliefs"));
}

bool SheetMetalPanel::applyMaterialDefaults() {
    const auto d = model_.doc();
    const auto& mat = d->active().material();
    const std::string id = mat && mat->contains("id") && (*mat)["id"].is_string() ? (*mat)["id"].get<std::string>() : std::string();
    auto t = api_variables::of(model_.session()).checkExpression(thickness_->expression(), expr::LENGTH);
    if (!t || !(t->value > 0)) return false;
    const Json def = api_library::Catalogs::sheetBendDefaults(id, t->value);
    radius_->widget()->setText(mmText(model_, def["radius"].get<double>()));
    k_->widget()->setText(QString::fromStdString(canonicalNumber(def["kFactor"].get<double>())));
    return true;
}

void SheetMetalPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    recognize_ = false;
    thickness_->widget()->setPlaceholderText({});
    radius_->widget()->setPlaceholderText({});
    title_->setText(baseTitle_);
    banner_->hide();
    thickness_->widget()->setText(mmText(model_, SHEET_PANEL_THICKNESS));
    radius_->widget()->setText(mmText(model_, SHEET_PANEL_RADIUS));
    k_->widget()->setText("0.44");
    if (model_.doc()->active().material()) applyMaterialDefaults();
    resetBlocks();
    if (bendGroup_) bendGroup_->setVisible(false);
    changed();
}

void SheetMetalPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::SheetMetal) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    recognize_ = def.value("recognize", false);
    if (recognize_) thickness_->widget()->setPlaceholderText(txt("ui.feature.fromShape")), radius_->widget()->setPlaceholderText(txt("ui.feature.fromShape"));
    thickness_->widget()->setText(def.contains("thickness") ? displayExpr(def["thickness"].get<std::string>(), d->lengthUnit()) : QString());
    radius_->widget()->setText(def.contains("radius") ? displayExpr(def["radius"].get<std::string>(), d->lengthUnit()) : QString());
    k_->widget()->setText(QString::fromStdString(def.value("kFactor", std::string("0.44"))));
    loadBlocks(def);
    if (bendGroup_) bendGroup_->setVisible(recognize_ || def.contains("blank"));
    changed();
}

bool SheetMetalPanel::canAccept() const {
    return recognize_ || (!thickness_->widget()->text().trimmed().isEmpty() && !radius_->widget()->text().trimmed().isEmpty());
}

std::vector<ConfirmBlocker> SheetMetalPanel::blockers() const {
    std::vector<ConfirmBlocker> out;
    if (recognize_) return out;
    for (ExprField* f : {thickness_, radius_})
        if (f->widget()->text().trimmed().isEmpty()) out.push_back({f->widget(), inputFieldReason(f->widget())});
    return out;
}

void SheetMetalPanel::updateLabels() {
    for (auto* f : {thickness_, radius_}) {
        f->setAllowEmpty(recognize_);
        showExprState(f, expr::LENGTH);
    }
    showExprState(k_, expr::Dim{0, 0});
    showBlocksState();
}

Json SheetMetalPanel::definition() const {
    const std::string u = lengthUnit();
    Json def = {{"type", "sheetMetal"}};
    for (auto [f, key] : {std::pair{thickness_, "thickness"}, std::pair{radius_, "radius"}})
        if (!recognize_ || !f->widget()->text().trimmed().isEmpty()) def[key] = f->expression();
    if (recognize_) def["recognize"] = true;
    if (!k_->widget()->text().trimmed().isEmpty()) def["kFactor"] = k_->expression();
    writeBlocks(def);
    return def;
}

SheetWallPanel::SheetWallPanel(PanelModel& model, QWidget* parent) : SheetPanel(model, txt("ui.common.baseWall"), parent) {
    setObjectName("sheetWallPanel");
    reverse_ = flip("sheetWallReverse", txt("ui.feature.flipPlateThicknessProfileWidth"));
    width_ = exprRow(txt("ui.feature.widthOpenProfile"), "sheetWallWidth", "width", reverse_);
    width_->setAllowEmpty(true);
    side_ = new ChoiceBox({{"inside", txt("ui.feature.materialInside"), "sheetWallSide_inside"}, {"outside", txt("ui.feature.materialOutside"), "sheetWallSide_outside"}, {"mid", txt("ui.feature.centered"), "sheetWallSide_mid"}});
    side_->setObjectName("sheetWallSide");
    form_->addRow(txt("ui.feature.materialSide"), side_);
    connect(side_, &ChoiceBox::currentIndexChanged, this, &SheetWallPanel::changed);
    addBendSettings("sheetWall", form_, false);
    addBendRows("sheetWall", nullptr);
    addSectionOf("sheetWallOwnBends", "ui.panelSection.ownBends", {bendGroup_});
    addSectionOf("sheetWallSteps", "ui.panelSection.bendSteps", {steps_->widget(), pitch_->widget()});
}

void SheetWallPanel::startNew(const std::optional<std::string>& sketch) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    sketch_.clear();
    regions_.reset();
    width_->widget()->setText(mmText(model_, SHEET_PANEL_WIDTH));
    side_->setCurrentIndex(0);
    reverse_->setChecked(false);
    resetBendSettings();
    resetBendRows();
    if (sketch) setSketch(*sketch);
    changed();
}

void SheetWallPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::SheetWall) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    sketch_ = def["sketch"].get<std::string>();
    if (def["profiles"].is_array()) {
        regions_ = std::vector<std::string>{};
        for (const auto& r : def["profiles"]) regions_->push_back(r);
    }
    if (def.contains("width")) width_->widget()->setText(displayExpr(def["width"].get<std::string>(), d->lengthUnit()));
    side_->setCurrentIndex(std::max(0, side_->findData(QString::fromStdString(def.value("side", std::string("inside"))))));
    reverse_->setChecked(def.value("reverse", false));
    loadBendSettings(def);
    loadBendRows(def);
    changed();
}

bool SheetWallPanel::openProfile() const {
    if (auto st = api_sketch::of(model_.session()).sketchState(sketch_)) return st->result.profiles.regions.empty();
    return false;
}

void SheetWallPanel::updateLabels() {
    FeaturePanel::updateLabels();
    showExprState(width_, expr::LENGTH);
    const bool open = openProfile();
    bendGroup_->setVisible(open);
    showBendRows(open);
    showBendSettingsState();
    if (open) showBendRowsState();
}

Json SheetWallPanel::definition() const {
    Json def = {{"type", "sheetWall"}, {"sketch", sketch_}, {"profiles", profilesJson()}};
    if (openProfile()) {
        if (!width_->widget()->text().trimmed().isEmpty()) def["width"] = width_->expression();
        const std::string side = side_->currentData().toString().toStdString();
        if (side != "inside") def["side"] = side;
        writeBendSettings(def);
        writeBendRows(def);
    }
    if (reverse_->isChecked()) def["reverse"] = true;
    return def;
}

SheetFlangePanel::SheetFlangePanel(PanelModel& model, QWidget* parent) : SheetPanel(model, txt("ui.common.flange"), parent, Profiles::Hidden) {
    setObjectName("sheetFlangePanel");
    edgesLabel_ = addSelectionField("sheetFlangeEdges", txt("ui.common.edges"), txt("ui.feature.selectEdges"), [this](int i) {
        if (i < int(edges_.size())) edges_.erase(edges_.begin() + i), dropBendSetting(i + 1);
    });
    bindParam(edgesLabel_->widget(), {"edges"});
    edgesLabel_->setManyFormat(txt("ui.common.edgesN"));
    edgesLabel_->setRequired(true);
    edgeItems_ = edgesLabel_->items();
    hemType_ = new ChoiceBox({{"closed", txt("ui.feature.hemClosed"), "sheetHemType_closed"}, {"open", txt("ui.feature.hemOpen"), "sheetHemType_open"},
                              {"teardrop", txt("ui.feature.hemTeardrop"), "sheetHemType_teardrop"}, {"rolled", txt("ui.feature.hemRolled"), "sheetHemType_rolled"}});
    hemType_->setObjectName("sheetHemType");
    form_->addRow(txt("ui.feature.hemKind"), hemType_);
    connect(hemType_, &ChoiceBox::currentIndexChanged, this, [this] {
        const QString t = hemType_->current();
        if (t == "teardrop") angle_->widget()->setText(degText(angleUnit(), SHEET_PANEL_TEARDROP_ANGLE));
        if (t == "rolled") angle_->widget()->setText(degText(angleUnit(), SHEET_PANEL_ROLL_ANGLE));
        showHemRows();
        changed();
    });
    hemGap_ = exprRow(txt("ui.feature.hemGap"), "sheetHemGap", "hem.gap");
    hemGap_->setAllowEmpty(true);
    hemGap_->widget()->setPlaceholderText(txt("ui.feature.sheetThickness"));
    length_ = exprRow(txt("ui.feature.length"), "sheetFlangeLength", "length");
    reverse_ = flip("sheetFlangeReverse", txt("ui.feature.flipFlangeToTheOther"));
    angle_ = exprRow(txt("ui.common.angle"), "sheetFlangeAngle", "angle", reverse_);
    radius_ = exprRow(txt("ui.common.radius"), "sheetFlangeRadius", "radius");
    radius_->setAllowEmpty(true);
    radius_->widget()->setPlaceholderText(txt("ui.feature.sheetRadius"));
    radius2_ = exprRow(txt("ui.feature.endRadius"), "sheetFlangeRadius2", "radius2");
    radius2_->setAllowEmpty(true);
    radius2_->widget()->setPlaceholderText(txt("ui.feature.sameRadius"));
    position_ = new ChoiceBox({{"inside", txt("ui.feature.materialInside"), "sheetFlangePosition_inside"}, {"outside", txt("ui.feature.materialOutside"), "sheetFlangePosition_outside"}, {"edge", txt("ui.feature.bendLineOnEdge"), "sheetFlangePosition_edge"}});
    position_->setObjectName("sheetFlangePosition");
    form_->addRow(txt("ui.feature.position"), position_);
    connect(position_, &ChoiceBox::currentIndexChanged, this, &SheetFlangePanel::changed);
    offsetStart_ = exprRow(txt("ui.feature.startOffset"), "sheetFlangeOffsetStart", "offsets.start");
    offsetStart_->setAllowEmpty(true);
    offsetEnd_ = exprRow(txt("ui.feature.endOffset"), "sheetFlangeOffsetEnd", "offsets.end");
    offsetEnd_->setAllowEmpty(true);
    addBendRows("sheetFlange", radius_);
    addSectionOf("sheetFlangeShape", "ui.panelSection.bendShape", {radius2_->widget(), steps_->widget(), pitch_->widget()});
    addSectionOf("sheetFlangeOffsets", "ui.panelSection.offsets", {offsetStart_->widget(), offsetEnd_->widget()});
    addSettingsSection("sheetFlange", false, true, txt("ui.panelSection.reliefs"));
    showHemRows();
}

void SheetFlangePanel::setHemMode(bool on) {
    hem_ = on;
    showHemRows();
}

void SheetFlangePanel::showHemRows() {
    const QString t = hemType_->current();
    const bool bent = hem_ && (t == "teardrop" || t == "rolled");
    form_->setRowVisibleOf(hemType_, hem_);
    form_->setRowVisibleOf(hemGap_->widget(), hem_ && t == "open");
    form_->setRowVisibleOf(angle_->widget(), !hem_ || bent);
    form_->setRowVisibleOf(radius_->widget(), !hem_ || bent);
    form_->setRowVisibleOf(radius2_->widget(), !hem_);
    form_->setRowVisibleOf(length_->widget(), !(hem_ && t == "rolled"));
}

void SheetFlangePanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(hem_ ? txt("ui.common.hem") : baseTitle_);
    hemType_->setCurrentIndex(0);
    hemGap_->widget()->clear();
    banner_->hide();
    edges_.clear();
    length_->widget()->setText(mmText(model_, SHEET_PANEL_FLANGE_LENGTH));
    angle_->widget()->setText(angleUnit() == "rad" ? plainNumber(std::numbers::pi / 2) : QString("90"));
    radius_->widget()->clear();
    radius2_->widget()->clear();
    offsetStart_->widget()->clear();
    offsetEnd_->widget()->clear();
    position_->setCurrentIndex(0);
    reverse_->setChecked(false);
    resetBlocks();
    resetBendRows();
    changed();
}

void SheetFlangePanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::SheetFlange) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    setHemMode(def.contains("hem"));
    if (hem_) {
        hemType_->setCurrent(QString::fromStdString(def["hem"].value("type", std::string("closed"))));
        if (def["hem"].contains("gap")) hemGap_->widget()->setText(displayExpr(def["hem"]["gap"].get<std::string>(), d->lengthUnit()));
        showHemRows();
    }
    for (const auto& e : def["edges"]) edges_.push_back(e);
    length_->widget()->setText(displayExpr(def["length"].get<std::string>(), d->lengthUnit()));
    angle_->widget()->setText(displayExpr(def["angle"].get<std::string>(), d->angleUnit()));
    if (def.contains("radius")) radius_->widget()->setText(displayExpr(def["radius"].get<std::string>(), d->lengthUnit()));
    if (def.contains("radius2")) radius2_->widget()->setText(displayExpr(def["radius2"].get<std::string>(), d->lengthUnit()));
    if (def.contains("offsets")) {
        offsetStart_->widget()->setText(displayExpr(def["offsets"]["start"].get<std::string>(), d->lengthUnit()));
        offsetEnd_->widget()->setText(displayExpr(def["offsets"]["end"].get<std::string>(), d->lengthUnit()));
    }
    position_->setCurrentIndex(std::max(0, position_->findData(QString::fromStdString(def.value("position", std::string("inside"))))));
    reverse_->setChecked(def.value("reverse", false));
    loadBlocks(def);
    loadBendRows(def);
    changed();
}

bool SheetFlangePanel::canAccept() const {
    const bool rolled = hem_ && hemType_->current() == "rolled";
    return !edges_.empty() && (rolled || !length_->widget()->text().trimmed().isEmpty()) && !angle_->widget()->text().trimmed().isEmpty();
}

std::vector<ConfirmBlocker> SheetFlangePanel::blockers() const {
    std::vector<ConfirmBlocker> out;
    if (edges_.empty()) out.push_back({nullptr, whyNotAccept()});
    for (ExprField* f : {length_, angle_})
        if (f->widget()->text().trimmed().isEmpty()) out.push_back({f->widget(), inputFieldReason(f->widget())});
    return out;
}

bool SheetFlangePanel::pick(const PickTarget& t) {
    if (t.kind != PickTarget::Kind::Edge) return false;
    auto it = std::find(edges_.begin(), edges_.end(), t.name);
    if (it == edges_.end()) {
        edges_.push_back(t.name);
    } else {
        dropBendSetting(int(it - edges_.begin()) + 1);
        edges_.erase(it);
    }
    changed();
    return true;
}

std::vector<PickTarget> SheetFlangePanel::selectedTargets() const {
    std::vector<PickTarget> out;
    for (const auto& e : edges_) out.push_back({PickTarget::Kind::Edge, {}, e});
    return out;
}

void SheetFlangePanel::setEdges(const std::vector<std::string>& edges) {
    edges_ = edges;
    changed();
}

void SheetFlangePanel::updateLabels() {
    std::vector<SelectionItem> items;
    for (const auto& e : edges_) items.push_back({topoCaption(model_.session(), e, true, selectionState()), {{PickTarget::Kind::Edge, {}, e}}, {}});
    edgesLabel_->setSelection(std::move(items));
    showExprState(length_, expr::LENGTH);
    showExprState(angle_, expr::ANGLE);
    for (auto* f : {radius_, radius2_, offsetStart_, offsetEnd_, hemGap_}) showExprState(f, expr::LENGTH);
    showBlocksState();
    showBendRowsState();
}

Json SheetFlangePanel::definition() const {
    const std::string u = lengthUnit();
    Json def = {{"type", "sheetFlange"}, {"edges", edges_}, {"length", length_->expression()},
                     {"angle", angle_->expression()}};
    if (!radius_->widget()->text().trimmed().isEmpty()) def["radius"] = radius_->expression();
    if (!hem_ && !radius2_->widget()->text().trimmed().isEmpty()) def["radius2"] = radius2_->expression();
    const std::string pos = position_->currentData().toString().toStdString();
    if (pos != "inside") def["position"] = pos;
    if (reverse_->isChecked()) def["reverse"] = true;
    const bool s = !offsetStart_->widget()->text().trimmed().isEmpty(), e = !offsetEnd_->widget()->text().trimmed().isEmpty();
    if (s || e)
        def["offsets"] = {{"start", s ? offsetStart_->expression() : std::string("0")},
                          {"end", e ? offsetEnd_->expression() : std::string("0")}};
    if (hem_) {
        const std::string t = hemType_->current().toStdString();
        def["hem"] = {{"type", t}};
        if (t == "open" && !hemGap_->widget()->text().trimmed().isEmpty()) def["hem"]["gap"] = hemGap_->expression();
        if (t == "closed" || t == "open") {
            def["angle"] = "180 deg";
            def.erase("radius");
        }
        if (t == "rolled" && length_->widget()->text().trimmed().isEmpty()) def["length"] = "0 mm";
    }
    writeBlocks(def);
    writeBendRows(def);
    return def;
}

SheetCornerPanel::SheetCornerPanel(PanelModel& model, QWidget* parent)
    : SheetPanel(model, txt("ui.common.sheetCorner"), parent, Profiles::Hidden) {
    setObjectName("sheetCornerPanel");
    facesLabel_ = addSelectionField("sheetCornerFaces", txt("ui.feature.cornerFlanges"), txt("ui.feature.selectTwoFlanges"), [this](int i) {
        if (i < int(faces_.size())) faces_.erase(faces_.begin() + i);
    });
    bindParam(facesLabel_->widget(), {"faces"});
    facesLabel_->setManyFormat(txt("ui.common.facesN"));
    facesLabel_->setRequired(true);
    kind_ = new ChoiceBox({{"overlap", txt("ui.feature.cornerOverlap"), "sheetCornerKind_overlap"},
                           {"butt", txt("ui.feature.cornerButt"), "sheetCornerKind_butt"},
                           {"miter", txt("ui.feature.cornerMiter"), "sheetCornerKind_miter"}});
    kind_->setObjectName("sheetCornerKind");
    form_->addRow(txt("ui.feature.cornerKind"), kind_);
    connect(kind_, &ChoiceBox::currentIndexChanged, this, [this] {
        showKindRows();
        changed();
    });
    swap_ = flip("sheetCornerSwap", txt("ui.feature.cornerSwap"));
    form_->addRow(txt("ui.feature.cornerUpper"), swap_);
    gap_ = exprRow(txt("ui.feature.cornerGap"), "sheetCornerGap", "gap");
    gap_->setAllowEmpty(true);
    gap_->widget()->setPlaceholderText(txt("ui.feature.cornerGapDefault"));
    overlap_ = exprRow(txt("ui.feature.cornerOverlapShare"), "sheetCornerOverlapShare", "overlap");
    overlap_->setAllowEmpty(true);
    overlap_->widget()->setPlaceholderText(plainNumber(1.0));
    overlap_->widget()->setToolTip(txt("ui.feature.cornerOverlapShareHint"));
    relief_ = new QComboBox;
    relief_->setObjectName("sheetCornerRelief");
    relief_->addItem(txt("ui.feature.noRelief"), "none");
    relief_->addItem(txt("ui.feature.rounded"), "round");
    relief_->addItem(txt("ui.feature.cornerSquare"), "square");
    relief_->addItem(txt("ui.feature.cornerIntersection"), "intersection");
    form_->addRow(txt("ui.feature.relief"), relief_);
    connect(relief_, &QComboBox::currentIndexChanged, this, [this] {
        form_->setRowVisibleOf(reliefSize_->widget(), relief_->currentData().toString() != "none");
        changed();
    });
    reliefSize_ = exprRow(txt("ui.feature.cornerReliefSize"), "sheetCornerReliefSize", "relief.size");
    reliefSize_->setAllowEmpty(true);
    reliefSize_->widget()->setPlaceholderText(txt("ui.feature.cornerReliefDefault"));
    form_->setRowVisibleOf(reliefSize_->widget(), false);
    addSectionOf("sheetCornerOverlap", "ui.panelSection.overlap", {swap_, overlap_->widget()});
    addSectionOf("sheetCornerRelief", "ui.panelSection.relief", {relief_, reliefSize_->widget()});
}

void SheetCornerPanel::showKindRows() {
    const bool miter = kind_->current() == "miter";
    form_->setRowVisibleOf(swap_, !miter);
    form_->setRowVisibleOf(overlap_->widget(), !miter);
}

void SheetCornerPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    faces_.clear();
    kind_->setCurrentIndex(0);
    swap_->setChecked(false);
    gap_->widget()->clear();
    overlap_->widget()->clear();
    relief_->setCurrentIndex(0);
    reliefSize_->widget()->clear();
    showKindRows();
    changed();
}

void SheetCornerPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::SheetCorner) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    for (const auto& x : def["faces"]) faces_.push_back(x);
    kind_->setCurrent(QString::fromStdString(def.value("kind", std::string("overlap"))));
    showKindRows();
    swap_->setChecked(def.value("over", 0) == 1);
    if (def.contains("gap")) gap_->widget()->setText(displayExpr(def["gap"].get<std::string>(), d->lengthUnit()));
    if (def.contains("overlap")) overlap_->widget()->setText(displayExpr(def["overlap"].get<std::string>(), d->lengthUnit()));
    if (def.contains("relief")) {
        relief_->setCurrentIndex(std::max(0, relief_->findData(QString::fromStdString(def["relief"].value("type", std::string("none"))))));
        if (def["relief"].contains("size")) reliefSize_->widget()->setText(displayExpr(def["relief"]["size"].get<std::string>(), d->lengthUnit()));
    }
    changed();
}

bool SheetCornerPanel::canAccept() const { return faces_.size() == 2; }

std::vector<ConfirmBlocker> SheetCornerPanel::blockers() const {
    std::vector<ConfirmBlocker> out;
    if (faces_.size() != 2) out.push_back({nullptr, whyNotAccept()});
    return out;
}

bool SheetCornerPanel::pick(const PickTarget& t) {
    if (t.kind != PickTarget::Kind::Face) return false;
    auto it = std::find(faces_.begin(), faces_.end(), t.name);
    if (it != faces_.end()) faces_.erase(it);
    else if (faces_.size() < 2) faces_.push_back(t.name);
    else faces_.back() = t.name;
    changed();
    return true;
}

std::vector<PickTarget> SheetCornerPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    for (const auto& f : faces_) out.push_back({PickTarget::Kind::Face, {}, f});
    return out;
}

void SheetCornerPanel::setFaces(const std::vector<std::string>& faces) {
    faces_.clear();
    for (const auto& f : faces)
        if (faces_.size() < 2 && std::find(faces_.begin(), faces_.end(), f) == faces_.end()) faces_.push_back(f);
    changed();
}

void SheetCornerPanel::updateLabels() {
    std::vector<SelectionItem> items;
    for (const auto& f : faces_) items.push_back({topoCaption(model_.session(), f, false, selectionState()), {{PickTarget::Kind::Face, {}, f}}, {}});
    facesLabel_->setSelection(std::move(items));
    showExprState(gap_, expr::LENGTH);
    showExprState(overlap_, expr::Dim{0, 0});
    showExprState(reliefSize_, expr::LENGTH);
}

Json SheetCornerPanel::definition() const {
    Json def = {{"type", "sheetCorner"}, {"faces", faces_}};
    const std::string kind = kind_->current().toStdString();
    if (kind != "overlap") def["kind"] = kind;
    if (kind != "miter" && swap_->isChecked()) def["over"] = 1;
    if (!gap_->widget()->text().trimmed().isEmpty()) def["gap"] = gap_->expression();
    if (kind != "miter" && !overlap_->widget()->text().trimmed().isEmpty()) def["overlap"] = overlap_->expression();
    const std::string relief = relief_->currentData().toString().toStdString();
    if (relief != "none") {
        def["relief"] = {{"type", relief}};
        if (!reliefSize_->widget()->text().trimmed().isEmpty()) def["relief"]["size"] = reliefSize_->expression();
    }
    return def;
}

SheetBendPanel::SheetBendPanel(PanelModel& model, QWidget* parent) : SheetPanel(model, txt("ui.common.bendOnLine"), parent) {
    setObjectName("sheetBendPanel");
    form_->labelForField(profiles_->widget())->setProperty("text", txt("ui.feature.bendLine"));
    reverse_ = flip("sheetBendReverse", txt("ui.feature.flipBendAgainstTheSketch"));
    angle_ = exprRow(txt("ui.common.angle"), "sheetBendAngle", "angle", reverse_);
    radius_ = exprRow(txt("ui.common.radius"), "sheetBendRadius", "radius");
    radius_->setAllowEmpty(true);
    radius_->widget()->setPlaceholderText(txt("ui.feature.sheetRadius"));
    radius2_ = exprRow(txt("ui.feature.endRadius"), "sheetBendRadius2", "radius2");
    radius2_->setAllowEmpty(true);
    radius2_->widget()->setPlaceholderText(txt("ui.feature.sameRadius"));
    fixed_ = new ChoiceBox({{"left", txt("ui.feature.fixedSideLeft"), "sheetBendFixed_left", txt("ui.feature.fixedSideToTheLeft")},
                            {"right", txt("ui.feature.fixedSideRight"), "sheetBendFixed_right", txt("ui.feature.fixedSideToTheRight")}});
    fixed_->setObjectName("sheetBendFixed");
    form_->addRow(txt("ui.feature.fixedSide"), fixed_);
    connect(fixed_, &ChoiceBox::chosen, this, &SheetBendPanel::changed);
    jogHeight_ = exprRow(txt("ui.feature.jogHeight"), "sheetJogHeight", "jog.height");
    jogPosition_ = new ChoiceBox({{"mid", txt("ui.feature.jogMid"), "sheetJogPosition_mid"}, {"inside", txt("ui.feature.materialInside"), "sheetJogPosition_inside"},
                                  {"outside", txt("ui.feature.materialOutside"), "sheetJogPosition_outside"}});
    jogPosition_->setObjectName("sheetJogPosition");
    form_->addRow(txt("ui.feature.position"), jogPosition_);
    connect(jogPosition_, &ChoiceBox::currentIndexChanged, this, &SheetBendPanel::changed);
    addBendRows("sheetBend", radius_);
    addSectionOf("sheetBendShape", "ui.panelSection.bendShape", {radius2_->widget(), steps_->widget(), pitch_->widget()});
    addSettingsSection("sheetBend", false, false, txt("ui.panelSection.trimsPerforation"));
    setJogMode(false);
}

void SheetBendPanel::setJogMode(bool on) {
    jog_ = on;
    form_->setRowVisibleOf(radius2_->widget(), !on);
    form_->setRowVisibleOf(jogHeight_->widget(), on);
    form_->setRowVisibleOf(jogPosition_, on);
}

void SheetBendPanel::startNew(const std::optional<std::string>& sketch) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    sketch_.clear();
    regions_.reset();
    angle_->widget()->setText(angleUnit() == "rad" ? plainNumber(std::numbers::pi / 2) : QString("90"));
    radius_->widget()->clear();
    radius2_->widget()->clear();
    if (jog_) title_->setText(txt("ui.common.jog"));
    jogHeight_->widget()->setText(mmText(model_, SHEET_PANEL_JOG_HEIGHT));
    jogPosition_->setCurrentIndex(0);
    fixed_->setCurrent("left");
    reverse_->setChecked(false);
    resetBlocks();
    resetBendRows();
    if (sketch) setSketch(*sketch);
    changed();
}

void SheetBendPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::SheetBend) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    setJogMode(def.contains("jog"));
    if (jog_) {
        jogHeight_->widget()->setText(displayExpr(def["jog"]["height"].get<std::string>(), d->lengthUnit()));
        jogPosition_->setCurrent(QString::fromStdString(def["jog"].value("position", std::string("mid"))));
    }
    sketch_ = def["sketch"].get<std::string>();
    angle_->widget()->setText(displayExpr(def["angle"].get<std::string>(), d->angleUnit()));
    if (def.contains("radius")) radius_->widget()->setText(displayExpr(def["radius"].get<std::string>(), d->lengthUnit()));
    if (def.contains("radius2")) radius2_->widget()->setText(displayExpr(def["radius2"].get<std::string>(), d->lengthUnit()));
    fixed_->setCurrent(def.value("fixed", std::string("left")) == "right" ? "right" : "left");
    reverse_->setChecked(def.value("reverse", false));
    loadBlocks(def);
    loadBendRows(def);
    changed();
}

void SheetBendPanel::updateLabels() {
    FeaturePanel::updateLabels();
    if (!sketch_.empty()) {
        const auto f = model_.doc()->active().find(sketch_);
        auto items = profileLabels_;
        profiles_->setSelection(std::move(items), QString::fromStdString(f ? f->name() : sketch_));
    }
    showExprState(angle_, expr::ANGLE);
    showExprState(radius_, expr::LENGTH);
    showExprState(radius2_, expr::LENGTH);
    showExprState(jogHeight_, expr::LENGTH);
    showBlocksState();
    showBendRowsState();
}

Json SheetBendPanel::definition() const {
    Json def = {{"type", "sheetBend"}, {"sketch", sketch_}, {"angle", angle_->expression()}};
    if (!radius_->widget()->text().trimmed().isEmpty()) def["radius"] = radius_->expression();
    if (!jog_ && !radius2_->widget()->text().trimmed().isEmpty()) def["radius2"] = radius2_->expression();
    if (fixed_->current() == "right") def["fixed"] = "right";
    if (reverse_->isChecked()) def["reverse"] = true;
    if (jog_) {
        def["jog"] = {{"height", jogHeight_->expression()}};
        const std::string pos = jogPosition_->current().toStdString();
        if (pos != "mid") def["jog"]["position"] = pos;
    }
    writeBlocks(def);
    writeBendRows(def);
    return def;
}

SheetFormPanel::SheetFormPanel(PanelModel& model, QWidget* parent) : SheetPanel(model, txt("ui.common.sheetForm"), parent) {
    setObjectName("sheetFormPanel");
    form_->labelForField(profiles_->widget())->setProperty("text", txt("ui.feature.formPoints"));
    kind_ = new ChoiceBox({{"dimple", txt("ui.feature.formDimple"), "sheetFormKind_dimple"},
                           {"flangedHole", txt("ui.feature.formFlangedHole"), "sheetFormKind_flangedHole"},
                           {"bead", txt("ui.feature.formBead"), "sheetFormKind_bead"},
                           {"louver", txt("ui.feature.formLouver"), "sheetFormKind_louver"},
                           {"custom", txt("ui.feature.formCustom"), "sheetFormKind_custom"}});
    kind_->setObjectName("sheetFormKind");
    form_->addRow(txt("ui.feature.formTool"), kind_);
    connect(kind_, &ChoiceBox::currentIndexChanged, this, [this] {
        showKindRows();
        changed();
    });
    part_ = new QComboBox;
    part_->setObjectName("sheetFormPart");
    form_->addRow(txt("ui.feature.formPart"), part_);
    connect(part_, &QComboBox::activated, this, [this] {
        takePart();
        changed();
    });
    diameter_ = exprRow(txt("ui.common.diameter"), "sheetFormDiameter", "tool.diameter");
    topDiameter_ = exprRow(txt("ui.feature.formTopDiameter"), "sheetFormTopDiameter", "tool.topDiameter");
    topDiameter_->setAllowEmpty(true);
    topDiameter_->widget()->setPlaceholderText(txt("ui.feature.formTopDefault"));
    length_ = exprRow(txt("ui.feature.length"), "sheetFormLength", "tool.length");
    width_ = exprRow(txt("ui.feature.width"), "sheetFormWidth", "tool.width");
    height_ = exprRow(txt("ui.feature.formHeight"), "sheetFormHeight", "tool.height");
    reverse_ = flip("sheetFormReverse", txt("ui.feature.formReverse"));
    angle_ = exprRow(txt("ui.feature.formAngle"), "sheetFormAngle", "angle", reverse_);
    angle_->setAllowEmpty(true);
    angle_->widget()->setPlaceholderText("0");
    showKindRows();
}

void SheetFormPanel::showKindRows() {
    const QString k = kind_->current();
    const bool round = k == "dimple" || k == "flangedHole", longish = k == "bead" || k == "louver";
    form_->setRowVisibleOf(part_, k == "custom");
    form_->setRowVisibleOf(diameter_->widget(), round);
    form_->setRowVisibleOf(topDiameter_->widget(), k == "dimple");
    form_->setRowVisibleOf(length_->widget(), longish);
    form_->setRowVisibleOf(width_->widget(), longish);
    form_->setRowVisibleOf(height_->widget(), k != "custom");
    if (k == "custom" && part_->count() == 0) {
        const auto d = model_.doc();
        for (const auto& el : d->elements())
            if (el.kind() == "part" && el.id() != d->active().id()) part_->addItem(QString::fromStdString(el.name()), QString::fromStdString(el.id()));
        if (part_->count() > 0 && brep_.empty()) takePart();
    }
}

void SheetFormPanel::takePart() {
    partError_.clear();
    brep_.clear(), base_ = 0, open_.clear();
    if (part_->currentIndex() < 0) return;
    auto t = api_sheet::of(model_.session()).formTool(part_->currentData().toString().toStdString());
    if (!t) {
        partError_ = errorText(t.error());
        return;
    }
    brep_ = t->brep, base_ = t->base;
}

void SheetFormPanel::startNew(const std::optional<std::string>& sketch) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    sketch_.clear();
    regions_.reset();
    kind_->setCurrentIndex(0);
    part_->clear();
    brep_.clear(), base_ = 0, open_.clear(), partError_.clear();
    diameter_->widget()->setText(mmText(model_, SHEET_PANEL_FORM_DIAMETER));
    topDiameter_->widget()->clear();
    height_->widget()->setText(mmText(model_, SHEET_PANEL_FORM_HEIGHT));
    length_->widget()->setText(mmText(model_, SHEET_PANEL_FORM_LENGTH));
    width_->widget()->setText(mmText(model_, SHEET_PANEL_FORM_WIDTH));
    angle_->widget()->clear();
    reverse_->setChecked(false);
    showKindRows();
    if (sketch) setSketch(*sketch);
    changed();
}

void SheetFormPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::SheetForm) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    sketch_ = def["sketch"].get<std::string>();
    const Json& t = def["tool"];
    kind_->setCurrent(QString::fromStdString(t.value("kind", std::string("dimple"))));
    auto load = [&](ExprField* x, const char* key) {
        if (t.contains(key)) x->widget()->setText(displayExpr(t[key].get<std::string>(), d->lengthUnit()));
    };
    load(diameter_, "diameter"), load(topDiameter_, "topDiameter"), load(height_, "height"), load(length_, "length"), load(width_, "width");
    if (t.contains("brep")) {
        brep_ = t["brep"].get<std::string>(), base_ = t.value("base", 0);
        if (t.contains("open"))
            for (const auto& o : t["open"]) open_.push_back(o.get<int>());
    }
    if (def.contains("angle")) angle_->widget()->setText(displayExpr(def["angle"].get<std::string>(), d->angleUnit()));
    reverse_->setChecked(def.value("reverse", false));
    part_->clear();
    showKindRows();
    changed();
}

bool SheetFormPanel::canAccept() const {
    if (sketch_.empty()) return false;
    if (kind_->current() == "custom") return !brep_.empty() && base_ > 0;
    return true;
}

std::vector<ConfirmBlocker> SheetFormPanel::blockers() const {
    std::vector<ConfirmBlocker> out;
    if (sketch_.empty()) out.push_back({nullptr, whyNotAccept()});
    else if (kind_->current() == "custom" && brep_.empty())
        out.push_back({part_, partError_.isEmpty() ? txt("ui.feature.formChoosePart") : partError_});
    return out;
}

void SheetFormPanel::updateLabels() {
    FeaturePanel::updateLabels();
    if (!sketch_.empty()) {
        const auto f = model_.doc()->active().find(sketch_);
        auto items = profileLabels_;
        profiles_->setSelection(std::move(items), QString::fromStdString(f ? f->name() : sketch_));
    }
    for (auto* x : {diameter_, topDiameter_, height_, length_, width_}) showExprState(x, expr::LENGTH);
    showExprState(angle_, expr::ANGLE);
}

Json SheetFormPanel::definition() const {
    const std::string k = kind_->current().toStdString();
    Json tool = {{"kind", k}};
    auto put = [&](ExprField* x, const char* key) {
        if (!x->widget()->text().trimmed().isEmpty()) tool[key] = x->expression();
    };
    if (k == "dimple") put(diameter_, "diameter"), put(topDiameter_, "topDiameter"), put(height_, "height");
    else if (k == "flangedHole") put(diameter_, "diameter"), put(height_, "height");
    else if (k == "bead" || k == "louver") put(length_, "length"), put(width_, "width"), put(height_, "height");
    else {
        tool["brep"] = brep_;
        tool["base"] = base_;
        if (!open_.empty()) tool["open"] = open_;
    }
    Json def = {{"type", "sheetForm"}, {"sketch", sketch_}, {"tool", tool}};
    if (!angle_->widget()->text().trimmed().isEmpty()) def["angle"] = angle_->expression();
    if (reverse_->isChecked()) def["reverse"] = true;
    bool projections = true;
    if (editing_)
        if (const auto f = model_.doc()->active().find(*editing_); f && f->pattern()) projections = f->pattern()->def().value("projections", false);
    if (projections) def["projections"] = true;
    return def;
}

SheetCutPanel::SheetCutPanel(PanelModel& model, QWidget* parent) : SheetPanel(model, txt("ui.common.sheetCut"), parent) {
    setObjectName("sheetCutPanel");
    walls_ = new ChoiceBox({{"normal", txt("ui.feature.cutWallsNormal"), "sheetCutWalls_normal"},
                            {"tool", txt("ui.feature.cutWallsTool"), "sheetCutWalls_tool"}});
    walls_->setObjectName("sheetCutWalls");
    walls_->setToolTip(txt("ui.feature.cutWallsHint"));
    form_->addRow(txt("ui.feature.cutWalls"), walls_);
    connect(walls_, &ChoiceBox::currentIndexChanged, this, &SheetCutPanel::changed);
}

void SheetCutPanel::startNew(const std::optional<std::string>& sketch) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    sketch_.clear();
    regions_.reset();
    walls_->setCurrentIndex(0);
    if (sketch) setSketch(*sketch);
    changed();
}

void SheetCutPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::SheetCut) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    sketch_ = def["sketch"].get<std::string>();
    if (def["profiles"].is_array()) {
        regions_ = std::vector<std::string>{};
        for (const auto& r : def["profiles"]) regions_->push_back(r);
    }
    walls_->setCurrent(QString::fromStdString(def.value("walls", std::string("normal"))));
    changed();
}

Json SheetCutPanel::definition() const {
    Json def = {{"type", "sheetCut"}, {"sketch", sketch_}, {"profiles", profilesJson()}};
    if (walls_->current() == "tool") def["walls"] = "tool";
    return def;
}

std::optional<LengthManipulatorSource::Axis> SheetFlangePanel::manipulatorAxis() const {
    return dimManipulatorAxis(dimManipulatorArrow(model_.session(), definition(), editing_, "/length"));
}

std::optional<double> SheetFlangePanel::manipulatorValueMm() const { return dimManipulatorValue(model_.session(), length_, false); }

QString SheetFlangePanel::manipulatorText() const { return length_->widget()->text(); }

void SheetFlangePanel::setFromManipulator(double v0, bool, double along) {
    dimManipulatorSet(model_.session(), length_, false, v0, along);
    changed();
}

void SheetFlangePanel::restoreManipulator(const QString& text, bool) {
    length_->widget()->setText(text);
    changed();
}

}
