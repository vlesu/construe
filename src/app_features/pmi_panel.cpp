// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/pmi_panel.h"
#include "app_features/widgets.h"
#include "app_widgets/decimal_input.h"
#include "app_widgets/expr_input.h"

#include "api/core.h"
#include "app_widgets/messages.h"
#include "app_widgets/symbol_field_api.h"
#include "app_widgets/theme.h"
#include "pmi/pmi.h"

#include <QStandardItemModel>

#include <QFormLayout>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <tuple>

namespace construe::app {

namespace {

const char* kTitles[][2] = {{"roughness", "ui.common.roughness"},
                            {"fit", "ui.common.sizeTolerance"},
                            {"geometric", "ui.pmi.geometricTolerance"},
                            {"datum", "ui.common.datum"},
                            {"rest", "ui.pmi.roughnessOfOtherSurfaces"}};

QString titleOf(const std::string& type) {
    for (const auto& t : kTitles)
        if (type == t[0]) return QString::fromUtf8(txt(t[1]));
    return {};
}

void selectData(QComboBox* c, const QString& data) {
    const int i = c->findData(data);
    c->setCurrentIndex(i >= 0 ? i : 0);
}

}

AnnotationPanel::AnnotationPanel(QWidget* parent) : CommandPanel(parent) {
    setObjectName("annotationPanel");
    auto* col = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(QString(), PanelHeader::CommandButtons{"pmiOk", "pmiCancel"});
    setAcceptButton(head->okButton());
    title_ = head->title();
    col->addWidget(head->widget());
    auto* top = new QFormLayout;
    top_ = top;
    face_ = makeSelectionFieldWidget("pmiFace", txt("ui.pmi.clickAFaceInThe"), this);
    face_->setRequired(true);
    face_->addTo(top, txt("ui.common.face"));
    face_->onRemoved(this, [this](int) {
        def_.erase("face");
        def_.erase("at");
        syncFace({});
        emit changed();
    });
    col->addLayout(top);
    local_ = new QCheckBox(txt("ui.drawingDim.setInDrawing"));
    local_->setObjectName("pmiLocal");
    local_->hide();
    col->addWidget(local_);
    connect(local_, &QCheckBox::toggled, this, [this] {
        syncLocal();
        emit changed();
    });
    roughness_ = new QWidget;
    auto* rf = new QFormLayout(roughness_);
    rf->setContentsMargins(0, 0, 0, 0);
    sign_ = new QComboBox;
    sign_->setObjectName("pmiSign");
    sign_->addItem(txt("ui.pmi.machiningMethodNotSpecified"), "any");
    sign_->addItem(txt("ui.pmi.materialRemovalRequired"), "removal");
    sign_->addItem(txt("ui.pmi.materialRemovalProhibited"), "noRemoval");
    rf->addRow(txt("ui.pmi.symbol"), sign_);
    parameter_ = new QComboBox;
    parameter_->setObjectName("pmiParameter");
    parameter_->addItem("—", "");
    for (const char* p : {"Ra", "Rz", "Rmax"}) parameter_->addItem(p, p);
    rf->addRow(txt("ui.pmi.parameter"), parameter_);
    value_ = new QComboBox;
    value_->setObjectName("pmiValue");
    value_->setEditable(true);
    for (const char* v : {"0.025", "0.05", "0.1", "0.2", "0.4", "0.8", "1.6", "3.2", "6.3", "12.5", "25", "50", "100"}) value_->addItem(withUiSeparator(v));
    installDecimalInput(value_, DecimalMode::Number);
    rf->addRow(txt("ui.pmi.valueM"), value_);
    basis_ = new QComboBox;
    basis_->setObjectName("pmiBasis");
    basis_->setEditable(true);
    basis_->addItem("");
    for (const char* v : {"0.08", "0.25", "0.8", "2.5", "8", "25"}) basis_->addItem(withUiSeparator(v));
    installDecimalInput(basis_, DecimalMode::Number);
    rf->addRow(txt("ui.pmi.basis"), basis_);
    roughRows_ = new QWidget;
    auto* rr = new QFormLayout(roughRows_);
    rr->setContentsMargins(0, 0, 0, 0);
    roughMin_ = new QCheckBox(txt("ui.pmi.roughMin"));
    roughMin_->setObjectName("pmiRoughMin");
    rr->addRow(QString(), roughMin_);
    auto mkRough = [&](ExprField*& f, const char* name, const char* label) {
        f = makeExprField();
        f->widget()->setObjectName(name);
        f->setNumberOnly();
        rr->addRow(txt(label), f->widget());
        connect(f->widget(), &QLineEdit::editingFinished, this, [this] { emit changed(); });
    };
    mkRough(valueMin_, "pmiValueMin", "ui.pmi.valueMin");
    mkRough(devUpper_, "pmiDevUpper", "ui.pmi.devUpper");
    mkRough(devLower_, "pmiDevLower", "ui.pmi.devLower");
    moreParameter_ = new QComboBox;
    moreParameter_->setObjectName("pmiMoreParameter");
    moreParameter_->addItem("—", "");
    for (const char* p : {"Sm", "S", "tp"}) moreParameter_->addItem(p, p);
    rr->addRow(txt("ui.pmi.moreParameter"), moreParameter_);
    mkRough(moreValue_, "pmiMoreValue", "ui.pmi.moreValue");
    mkRough(moreLevel_, "pmiMoreLevel", "ui.pmi.moreLevel");
    connect(roughMin_, &QCheckBox::toggled, this, [this] { emit changed(); });
    connect(moreParameter_, &QComboBox::activated, this, [this] {
        moreLevel_->widget()->setEnabled(moreParameter_->currentData().toString() == "tp");
        emit changed();
    });
    rf->addRow(roughRows_);
    method_ = app_widgets::createSymbolLineEdit()->widget();
    method_->setObjectName("pmiMethod");
    rf->addRow(txt("ui.pmi.machiningMethod"), method_);
    lay_ = new QComboBox;
    lay_->setObjectName("pmiLay");
    lay_->addItem("—", "");
    for (const auto& [k, t] : std::vector<std::pair<const char*, const char*>>{{"parallel", txt("ui.pmi.parallel")}, {"perpendicular", txt("ui.pmi.perpendicular")},
                                                                               {"crossed", txt("ui.pmi.crossed")}, {"multi", txt("ui.pmi.multiDirectional")},
                                                                               {"circular", txt("ui.pmi.circular")}, {"radial", txt("ui.pmi.radial")},
                                                                               {"particulate", txt("ui.pmi.particulate")}})
        lay_->addItem(QString::fromStdString(pmi::laySymbol(k)) + "  " + QString::fromUtf8(t), k);
    rf->addRow(txt("ui.pmi.layDirection"), lay_);
    roughLetter_ = new QLineEdit;
    roughLetter_->setObjectName("pmiRoughLetter");
    roughLetter_->setMaxLength(1);
    rf->addRow(txt("ui.pmi.simplifiedLetter"), roughLetter_);
    allAround_ = new QCheckBox(txt("ui.pmi.allAround"));
    allAround_->setObjectName("pmiAllAround");
    rf->addRow(allAround_);
    col->addWidget(roughness_);
    tol_ = app_widgets::createToleranceEditor();
    col->addWidget(tol_->widget());
    geometric_ = new QWidget;
    auto* gf = new QFormLayout(geometric_);
    gf->setContentsMargins(0, 0, 0, 0);
    characteristic_ = new QComboBox;
    characteristic_->setObjectName("pmiCharacteristic");
    for (const auto& c : pmi::characteristics()) characteristic_->addItem(QString::fromStdString(pmi::characteristicName(c)), QString::fromStdString(c));
    gf->addRow(txt("ui.pmi.toleranceType"), characteristic_);
    tolValue_ = makeExprField();
    tolValue_->widget()->setObjectName("pmiTolValue");
    tolValue_->setNumberOnly();
    tolValue_->widget()->setText("0,05");
    gf->addRow(txt("ui.pmi.valueMm"), tolValue_->widget());
    diameter_ = new QCheckBox(txt("ui.pmi.diameterTolerance"));
    diameter_->setObjectName("pmiDiameter");
    gf->addRow(diameter_);
    zone_ = new QComboBox;
    zone_->setObjectName("pmiZone");
    zone_->addItem("—", "");
    for (const char* z : {"radius", "T", "T/2", "sphereDiameter", "sphereRadius"})
        zone_->addItem(txt((std::string("ui.pmi.zone.") + (std::string(z) == "T/2" ? "halfT" : z)).c_str()), QString(z));
    gf->addRow(txt("ui.pmi.zone"), zone_);
    auto mkNum = [&](ExprField*& f, const char* name, const char* label) {
        f = makeExprField();
        f->widget()->setObjectName(name);
        f->setNumberOnly();
        gf->addRow(txt(label), f->widget());
        connect(f->widget(), &QLineEdit::editingFinished, this, [this] { emit changed(); });
    };
    mkNum(perLength_, "pmiPerLength", "ui.pmi.perLength");
    mkNum(perWidth_, "pmiPerWidth", "ui.pmi.perWidth");
    mkNum(perValue_, "pmiPerValue", "ui.pmi.perValue");
    connect(zone_, &QComboBox::activated, this, [this] {
        if (!zone_->currentData().toString().isEmpty()) diameter_->setChecked(false);
        emit changed();
    });
    connect(diameter_, &QCheckBox::toggled, this, [this](bool on) {
        if (on) selectData(zone_, QString());
    });
    material_ = new QComboBox;
    material_->setObjectName("pmiMaterial");
    material_->addItem("—", "");
    material_->addItem(txt("ui.pmi.maximumMaterial"), "M");
    material_->addItem(txt("ui.pmi.leastMaterial"), "L");
    gf->addRow(txt("ui.pmi.materialCondition"), material_);
    auto* drow = new QWidget;
    auto* dl = new QHBoxLayout(drow);
    dl->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < 3; ++i) {
        auto* c = new QComboBox;
        c->setObjectName(QString("pmiDatum%1").arg(i + 1));
        datums_.push_back(c);
        dl->addWidget(c);
        connect(c, &QComboBox::activated, this, [this] { emit changed(); });
    }
    gf->addRow(txt("ui.pmi.datums"), drow);
    mkNum(projected_, "pmiProjected", "ui.pmi.projected");
    for (auto [e, name, label] : {std::tuple{&textAbove_, "pmiTextAbove", "ui.pmi.textAbove"}, {&textBelow_, "pmiTextBelow", "ui.pmi.textBelow"}}) {
        *e = app_widgets::createSymbolLineEdit()->widget();
        (*e)->setObjectName(name);
        gf->addRow(txt(label), *e);
    }
    col->addWidget(geometric_);
    datum_ = new QWidget;
    auto* bf = new QFormLayout(datum_);
    bf->setContentsMargins(0, 0, 0, 0);
    letter_ = new QLineEdit;
    letter_->setObjectName("pmiLetter");
    letter_->setMaxLength(2);
    bf->addRow(txt("ui.pmi.letter"), letter_);
    centers_ = new QCheckBox(txt("ui.pmi.centersAxis"));
    centers_->setObjectName("pmiCenters");
    bf->addRow(centers_);
    area_ = new QCheckBox(txt("ui.pmi.datumArea"));
    area_->setObjectName("pmiArea");
    bf->addRow(area_);
    col->addWidget(datum_);
    status_ = app_widgets::createPanelMessage("pmiStatus");
    col->addWidget(status_->widget());
    col->addStretch(1);
    connect(characteristic_, &QComboBox::activated, this, [this] {
        syncCharacteristic();
        emit changed();
    });
    for (QComboBox* c : {sign_, parameter_, lay_, material_}) connect(c, &QComboBox::activated, this, [this] { emit changed(); });
    connect(parameter_, &QComboBox::activated, this, [this] { syncRest(); });
    connect(sign_, &QComboBox::activated, this, [this] { syncRest(); });
    tol_->onChanged(this, [this] { emit changed(); });
    head->onAccepted(this, [this] { accepted(); });
    head->onCancelled(this, [this] { cancelled(); });
    head->acceptOnEnter(this);
}

void AnnotationPanel::syncRest() {
    const bool set = !restMode() || !sign_->currentData().toString().isEmpty();
    parameter_->setEnabled(set);
    value_->setEnabled(set);
    basis_->setEnabled(set && !parameter_->currentData().toString().isEmpty());
    method_->setEnabled(set);
    lay_->setEnabled(set);
}

void AnnotationPanel::syncCharacteristic() {
    const std::string c = characteristic_->currentData().toString().toStdString();
    diameter_->setEnabled(pmi::allowsDiameter(c));
    material_->setEnabled(pmi::allowsMaterial(c));
    auto* model = qobject_cast<QStandardItemModel*>(zone_->model());
    for (int i = 1; model && i < zone_->count(); ++i)
        if (auto* it = model->item(i)) it->setEnabled(pmi::allowsZone(c, zone_->itemData(i).toString().toStdString()));
    if (zone_->currentIndex() > 0 && !pmi::allowsZone(c, zone_->currentData().toString().toStdString())) zone_->setCurrentIndex(0);
    for (auto* d : datums_) d->setEnabled(pmi::allowsDatums(c));
}

void AnnotationPanel::start(const std::string& type, const std::optional<std::string>& editing, const Json& def,
                            const std::vector<std::string>& letters, const QString& subject) {
    type_ = type;
    editing_ = editing;
    def_ = def;
    title_->setText(titleOf(type));
    syncFace(subject);
    const bool rest = type == "rest";
    face_->setFieldVisible(!rest);
    const int notSet = sign_->findData("");
    if (rest && notSet < 0) sign_->insertItem(0, QString::fromUtf8(txt("ui.pmi.notSet")), "");
    if (!rest && notSet >= 0) sign_->removeItem(notSet);
    roughness_->setVisible(type == "roughness" || rest);
    roughRows_->setVisible(type == "roughness");
    tol_->widget()->setVisible(type == "fit");
    geometric_->setVisible(type == "geometric");
    datum_->setVisible(type == "datum");
    status_->clearMessage();
    setDrawingLocal(false, true, true);
    if (type == "roughness") {
        selectData(sign_, QString::fromStdString(def.value("sign", std::string("removal"))));
        selectData(parameter_, QString::fromStdString(def.value("parameter", std::string(editing ? "" : "Ra"))));
        value_->setCurrentText(def.contains("value") ? QString::fromStdString(pmi::formatNumber(def["value"].get<double>(), pmi::ROUGHNESS_DECIMALS)) : "1,6");
        method_->setText(QString::fromStdString(def.value("method", std::string())));
        selectData(lay_, QString::fromStdString(def.value("lay", std::string())));
        auto num = [&](ExprField* f, const Json& j, const char* key, double sign = 1) {
            f->widget()->setText(j.is_object() && j.contains(key) && j[key].is_number()
                           ? QString::fromStdString(pmi::formatNumber(sign * j[key].get<double>(), pmi::ROUGHNESS_DECIMALS))
                           : QString());
        };
        roughMin_->setChecked(def.value("limit", std::string()) == "min");
        num(valueMin_, def, "valueMin");
        num(devUpper_, def, "devUpper");
        num(devLower_, def, "devLower", -1);
        const Json more0 = def.contains("more") && def["more"].is_array() && !def["more"].empty() ? def["more"][0] : Json();
        selectData(moreParameter_, QString::fromStdString(more0.is_object() ? more0.value("parameter", std::string()) : std::string()));
        num(moreValue_, more0, "value");
        num(moreLevel_, more0, "level");
        moreLevel_->widget()->setEnabled(moreParameter_->currentData().toString() == "tp");
    }
    if (type == "roughness" || rest)
        basis_->setCurrentText(def.is_object() && def.contains("basis") && def["basis"].is_number()
                                   ? QString::fromStdString(pmi::formatNumber(def["basis"].get<double>(), pmi::ROUGHNESS_DECIMALS))
                                   : QString());
    if (rest) {
        const bool set = def.is_object() && def.contains("sign");
        selectData(sign_, QString::fromStdString(set ? def["sign"].get<std::string>() : std::string("removal")));
        selectData(parameter_, QString::fromStdString(set ? def.value("parameter", std::string()) : std::string("Ra")));
        value_->setCurrentText(set && def.contains("value") ? QString::fromStdString(pmi::formatNumber(def["value"].get<double>(), pmi::ROUGHNESS_DECIMALS))
                                                            : "6,3");
        method_->setText(QString::fromStdString(set ? def.value("method", std::string()) : std::string()));
        selectData(lay_, QString::fromStdString(set ? def.value("lay", std::string()) : std::string()));
    }
    syncRest();
    if (type == "geometric") {
        selectData(characteristic_, QString::fromStdString(def.value("characteristic", std::string("flatness"))));
        tolValue_->widget()->setText(def.contains("value") ? QString::fromStdString(pmi::formatNumber(def["value"].get<double>(), pmi::DEV_DECIMALS)) : "0,05");
        diameter_->setChecked(def.value("diameter", false));
        selectData(zone_, QString::fromStdString(def.value("zone", std::string())));
        auto num = [&](ExprField* f, const char* key) {
            f->widget()->setText(def.contains(key) ? QString::fromStdString(pmi::formatNumber(def[key].get<double>(), pmi::DEV_DECIMALS)) : QString());
        };
        num(perLength_, "perLength");
        num(perWidth_, "perWidth");
        num(perValue_, "perValue");
        projected_->widget()->setText(def.contains("projected") ? QString::fromStdString(pmi::formatNumber(def["projected"].get<double>(), pmi::SIZE_DECIMALS)) : QString());
        textAbove_->setText(QString::fromStdString(def.value("textAbove", std::string())));
        textBelow_->setText(QString::fromStdString(def.value("textBelow", std::string())));
        selectData(material_, QString::fromStdString(def.value("material", std::string())));
        for (size_t i = 0; i < datums_.size(); ++i) {
            QComboBox* c = datums_[i];
            c->clear();
            c->addItem("", "");
            for (const auto& l : letters) c->addItem(QString::fromStdString(l), QString::fromStdString(l));
            const std::string cur = def.contains("datums") && i < def["datums"].size() ? def["datums"][i].get<std::string>() : std::string();
            if (!cur.empty() && c->findData(QString::fromStdString(cur)) < 0) c->addItem(QString::fromStdString(cur), QString::fromStdString(cur));
            selectData(c, QString::fromStdString(cur));
        }
        syncCharacteristic();
    }
    if (type == "datum") {
        letter_->setText(QString::fromStdString(def.value("letter", std::string())));
        centers_->setChecked(def.value("centers", false));
        area_->setChecked(def.value("area", false));
    }
    if (type == "roughness") {
        roughLetter_->setText(QString::fromStdString(def.value("letter", std::string())));
        allAround_->setChecked(def.value("allAround", false));
    }
}

std::vector<PickTarget::Kind> AnnotationPanel::fieldKinds() const {
    if (!takesFace()) return {};
    return {PickTarget::Kind::Face};
}

QString AnnotationPanel::prompt() const { return text("ui.wait.annotation"); }

std::vector<std::string> AnnotationPanel::selectedRefs() const {
    std::vector<std::string> out;
    if (def_.is_object() && def_.contains("face") && def_["face"].is_string()) out.push_back(def_["face"].get<std::string>());
    if (def_.is_object() && def_.contains("faces"))
        for (const auto& f : def_["faces"]) out.push_back(f.get<std::string>());
    return out;
}

void AnnotationPanel::syncFace(const QString& subject) {
    std::vector<SelectionItem> items;
    if (def_.is_object() && def_.contains("face") && def_["face"].is_string()) {
        const std::string face = def_["face"];
        items.push_back({faceLabeler_ ? faceLabeler_(face) : QString::fromStdString(face), {{PickTarget::Kind::Face, {}, face}}, {}});
        if (def_.contains("faces"))
            for (const auto& fj : def_["faces"]) {
                const std::string f = fj.get<std::string>();
                items.push_back({faceLabeler_ ? faceLabeler_(f) : QString::fromStdString(f), {{PickTarget::Kind::Face, {}, f}}, {}});
            }
    }
    face_->setSelection(std::move(items), def_.is_object() && def_.contains("face") ? QString() : subject);
}

bool AnnotationPanel::toggleMoreFace(const std::string& face) {
    if ((type_ != "roughness" && type_ != "geometric") || !def_.contains("face") || def_["face"] == face) return false;
    Json more = def_.contains("faces") ? def_["faces"] : Json::array();
    const auto it = std::find(more.begin(), more.end(), Json(face));
    if (it != more.end()) more.erase(it);
    else more.push_back(face);
    if (more.empty()) def_.erase("faces");
    else def_["faces"] = more;
    syncFace({});
    emit changed();
    return true;
}

void AnnotationPanel::setFace(const std::string& face, const std::optional<std::array<double, 3>>& at) {
    def_.erase("dimension");
    if (def_.contains("faces")) {
        auto& more = def_["faces"];
        more.erase(std::remove(more.begin(), more.end(), Json(face)), more.end());
        if (more.empty()) def_.erase("faces");
    }
    def_["face"] = face;
    if (at) def_["at"] = Json::array({(*at)[0], (*at)[1], (*at)[2]});
    else def_.erase("at");
    syncFace({});
    emit changed();
}

bool AnnotationPanel::basisInto(Json& r, QString* error) const {
    if (basis_->currentText().trimmed().isEmpty()) return true;
    const auto b = parseDecimal(basis_->currentText());
    if (!b || *b <= 0) {
        if (error) *error = text("ui.pmi.badNumber", {{"name", txt("ui.pmi.basis")}});
        return false;
    }
    r["basis"] = *b;
    return true;
}

bool AnnotationPanel::roughRowsInto(Json& d, QString* error) const {
    auto num = [&](ExprField* f, const char* label) -> std::optional<std::optional<double>> {
        if (f->widget()->text().trimmed().isEmpty()) return std::optional<double>();
        const auto n = f->number();
        if (!n || *n <= 0) {
            if (error) *error = text("ui.pmi.badNumber", {{"name", txt(label)}});
            return std::nullopt;
        }
        return n;
    };
    const auto vmin = num(valueMin_, "ui.pmi.valueMin"), up = num(devUpper_, "ui.pmi.devUpper"), lo = num(devLower_, "ui.pmi.devLower");
    if (!vmin || !up || !lo) return false;
    if (roughMin_->isChecked()) d["limit"] = "min";
    if (*vmin) d["valueMin"] = **vmin;
    if (*up) d["devUpper"] = **up;
    if (*lo) d["devLower"] = -**lo;
    Json more = Json::array();
    if (const QString mp = moreParameter_->currentData().toString(); !mp.isEmpty()) {
        const auto mv = num(moreValue_, "ui.pmi.moreValue"), ml = num(moreLevel_, "ui.pmi.moreLevel");
        if (!mv || !ml) return false;
        if (!*mv) {
            if (error) *error = text("ui.pmi.badNumber", {{"name", txt("ui.pmi.moreValue")}});
            return false;
        }
        Json m = {{"parameter", mp.toStdString()}, {"value", **mv}};
        if (mp == "tp" && *ml) m["level"] = **ml;
        more.push_back(m);
    }
    if (def_.contains("more") && def_["more"].is_array())
        for (size_t i = 1; i < def_["more"].size(); ++i) more.push_back(def_["more"][i]);
    if (!more.empty()) d["more"] = more;
    if (const std::string bad = pmi::roughnessFieldsViolation(d); !bad.empty()) {
        if (error) *error = text("ui.pmi.roughRowsBad", {{"name", QString::fromStdString(bad)}});
        return false;
    }
    return true;
}

std::optional<Json> AnnotationPanel::definition(QString* error) const {
    if (restMode()) {
        const QString sign = sign_->currentData().toString();
        if (sign.isEmpty()) return Json(nullptr);
        Json r = {{"sign", sign.toStdString()}};
        if (const QString p = parameter_->currentData().toString(); !p.isEmpty()) {
            const auto v = parseDecimal(value_->currentText());
            if (!v || *v <= 0) {
                if (error) *error = text("ui.pmi.badNumber", {{"name", txt("ui.common.value")}});
                return std::nullopt;
            }
            r["parameter"] = p.toStdString();
            r["value"] = *v;
            if (!basisInto(r, error)) return std::nullopt;
        }
        if (!method_->text().trimmed().isEmpty()) r["method"] = method_->text().trimmed().toStdString();
        if (!lay_->currentData().toString().isEmpty()) r["lay"] = lay_->currentData().toString().toStdString();
        return r;
    }
    Json d = Json::object();
    d["type"] = type_;
    if (def_.contains("dimension")) d["dimension"] = def_["dimension"];
    if (def_.contains("face")) d["face"] = def_["face"];
    if (def_.contains("face") && def_.contains("at")) d["at"] = def_["at"];
    if (type_ == "roughness") {
        if (def_.contains("face") && def_.contains("faces")) d["faces"] = def_["faces"];
        d["sign"] = sign_->currentData().toString().toStdString();
        const QString p = parameter_->currentData().toString();
        if (!p.isEmpty()) {
            const auto v = parseDecimal(value_->currentText());
            if (!v || *v <= 0) {
                if (error) *error = text("ui.pmi.badNumber", {{"name", txt("ui.common.value")}});
                return std::nullopt;
            }
            d["parameter"] = p.toStdString();
            d["value"] = *v;
            if (!basisInto(d, error)) return std::nullopt;
            if (!roughRowsInto(d, error)) return std::nullopt;
        }
        if (!method_->text().trimmed().isEmpty()) d["method"] = method_->text().trimmed().toStdString();
        if (!lay_->currentData().toString().isEmpty()) d["lay"] = lay_->currentData().toString().toStdString();
        if (const QString l = roughLetter_->text().trimmed(); !l.isEmpty()) d["letter"] = l.toLower().toStdString();
        if (def_.contains("boundary")) d["boundary"] = def_["boundary"];
        if (allAround_->isChecked()) d["allAround"] = true;
    } else if (type_ == "fit") {
        auto t = tol_->tolerance(error);
        if (!t) return std::nullopt;
        for (auto it = t->begin(); it != t->end(); ++it) d[it.key()] = it.value();
    } else if (type_ == "geometric") {
        const std::string c = characteristic_->currentData().toString().toStdString();
        d["characteristic"] = c;
        const auto v = tolValue_->number();
        if (!v || *v <= 0) {
            if (error) *error = text("ui.pmi.badNumber", {{"name", txt("ui.common.value")}});
            return std::nullopt;
        }
        d["value"] = *v;
        if (pmi::allowsDiameter(c) && diameter_->isChecked()) d["diameter"] = true;
        if (const std::string z = zone_->currentData().toString().toStdString(); !z.empty() && !d.contains("diameter") && pmi::allowsZone(c, z))
            d["zone"] = z;
        for (auto [f, key] : {std::pair{perLength_, "perLength"}, {perWidth_, "perWidth"}, {perValue_, "perValue"}}) {
            if (f->widget()->text().trimmed().isEmpty()) continue;
            const auto n = f->number();
            if (!n || *n <= 0) {
                if (error) *error = text("ui.pmi.badNumber", {{"name", txt(key == std::string("perLength") ? "ui.pmi.perLength" : key == std::string("perWidth") ? "ui.pmi.perWidth" : "ui.pmi.perValue")}});
                return std::nullopt;
            }
            d[key] = *n;
        }
        if (!d.contains("perLength")) d.erase("perWidth"), d.erase("perValue");
        if (pmi::allowsMaterial(c) && !material_->currentData().toString().isEmpty()) d["material"] = material_->currentData().toString().toStdString();
        if (pmi::allowsDatums(c)) {
            Json ds = Json::array();
            for (auto* cb : datums_)
                if (!cb->currentData().toString().isEmpty()) ds.push_back(cb->currentData().toString().toStdString());
            if (!ds.empty()) d["datums"] = ds;
        }
        if (!projected_->widget()->text().trimmed().isEmpty()) {
            const auto n = projected_->number();
            if (!n || *n <= 0) {
                if (error) *error = text("ui.pmi.badNumber", {{"name", txt("ui.pmi.projected")}});
                return std::nullopt;
            }
            d["projected"] = *n;
        }
        if (const QString t = textAbove_->text().trimmed(); !t.isEmpty()) d["textAbove"] = t.toStdString();
        if (const QString t = textBelow_->text().trimmed(); !t.isEmpty()) d["textBelow"] = t.toStdString();
        for (const char* key : {"joinedTo", "faces", "arrowTo"})
            if (def_.contains(key)) d[key] = def_[key];
        if (d.contains("arrowTo")) d.erase("datums");
    } else if (type_ == "datum") {
        d["letter"] = letter_->text().trimmed().toUpper().toStdString();
        if (centers_->isChecked()) d["centers"] = true;
        if (area_->isChecked()) d["area"] = true;
    }
    return d;
}

void AnnotationPanel::setStatus(const QString& error) { status_->setMessage(error); }

void AnnotationPanel::setDrawingLocal(bool shown, bool checked, bool enabled) {
    const QSignalBlocker b(local_);
    local_->setVisible(shown);
    local_->setChecked(checked);
    local_->setEnabled(enabled);
    syncLocal();
}

void AnnotationPanel::syncLocal() {
    const bool editable = local_->isHidden() || local_->isChecked();
    for (QWidget* w : {roughness_, geometric_, datum_}) w->setEnabled(editable);
}

}
