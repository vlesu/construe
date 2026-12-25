// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel.h"

#include "app_features/panel_model.h"
#include "app_widgets/messages.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "regen/part_model.h"
#include "sketch/data.h"

#include <QHBoxLayout>

#include <set>

namespace construe::app {

namespace {

std::vector<std::pair<std::string, std::string>> featuresOf(const doc::Element& e, doc::FeatureType t) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& f : e.features())
        if (f->type() == t) out.push_back({f->id(), f->name()});
    return out;
}

std::vector<std::pair<std::string, std::string>> sketchPoints(const doc::Element& e) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& f : e.features()) {
        const sketch::SketchData* sd = f->sketchData();
        if (!sd) continue;
        std::set<std::string> used;
        for (const auto& x : sd->entities)
            for (const std::string* p : {&x.p1, &x.p2, &x.center, &x.start, &x.end})
                if (!p->empty()) used.insert(*p);
        for (const auto& x : sd->entities)
            if (x.type == sketch::EntityType::Point && !used.count(x.id)) out.push_back({f->id() + "/" + x.id, f->name() + " / " + x.id});
    }
    return out;
}

void fillCombo(QComboBox* c, const std::vector<std::pair<std::string, std::string>>& items, bool none, const std::string& current) {
    c->blockSignals(true);
    c->clear();
    if (none) c->addItem(txt("ui.mold.none"), QString());
    for (const auto& [id, name] : items) c->addItem(QString::fromStdString(name), QString::fromStdString(id));
    const int i = c->findData(QString::fromStdString(current));
    c->setCurrentIndex(i >= 0 ? i : (c->count() > (none ? 1 : 0) && !none ? 0 : 0));
    c->blockSignals(false);
}

std::string comboId(const QComboBox* c) { return c->currentData().toString().toStdString(); }

}

MoldPanel::MoldPanel(PanelModel& model, doc::FeatureType kind, QWidget* parent)
    : FeaturePanel(model, txt(kind == doc::FeatureType::PartingLine ? "name.feature.partingLine"
                              : kind == doc::FeatureType::Mold       ? "name.feature.mold"
                              : kind == doc::FeatureType::MoldSide   ? "name.feature.moldSide"
                              : kind == doc::FeatureType::MoldInsert ? "name.feature.moldInsert"
                                                                     : "name.feature.moldFeed"),
                   parent, Profiles::Hidden),
      kind_(kind) {
    setObjectName(QString::fromStdString(std::string(doc::featureTypeName(kind)) + "Panel"));
    auto combo = [](const char* name) {
        auto* c = new QComboBox;
        c->setObjectName(name);
        return c;
    };
    const bool direction = kind == doc::FeatureType::PartingLine || kind == doc::FeatureType::Mold;
    if (direction) {
        auto* row = new QHBoxLayout;
        dir_ = new ChoiceBox({{"x", "X", "moldDirX"}, {"y", "Y", "moldDirY"}, {"z", "Z", "moldDirZ"}, {"edge", txt("ui.mold.byEdge"), "moldDirEdge"}});
        dir_->setObjectName("moldDirection");
        reverse_ = new QCheckBox(txt("ui.mold.reverse"));
        reverse_->setObjectName("moldReverse");
        row->addWidget(dir_, 1);
        row->addWidget(reverse_);
        form_->addRow(txt("ui.mold.direction"), row);
        minAngle_ = newDimensionField("minAngle", expr::ANGLE);
        minAngle_->widget()->setObjectName("moldMinAngle");
        minAngle_->setAllowEmpty(true);
        form_->addRow(txt("ui.mold.minAngle"), dimRow(minAngle_->widget()));
        bindParam(dir_, {"direction"});
        bindParam(reverse_, {"reverse"});
        connect(dir_, &ChoiceBox::chosen, this, [this] { changed(); });
        connect(reverse_, &QCheckBox::toggled, this, [this] { changed(); });
        connect(minAngle_->widget(), &QLineEdit::textEdited, this, &MoldPanel::changed);
    } else {
        mold_ = combo("moldMold");
        form_->addRow(txt("name.feature.mold"), mold_);
        bindParam(mold_, {"mold"});
        connect(mold_, qOverload<int>(&QComboBox::activated), this, [this] {
            if (faces_) fillFaces(Json::array());
            changed();
        });
    }
    auto length = [this](const char* param, const char* name, const char* label) {
        ExprField* f = newDimensionField(param, expr::LENGTH);
        f->widget()->setObjectName(name);
        f->setAllowEmpty(true);
        form_->addRow(txt(label), dimRow(f->widget()));
        connect(f->widget(), &QLineEdit::textEdited, this, &MoldPanel::changed);
        return f;
    };
    auto number = [this](const char* param, const char* name, const char* label) {
        ExprField* f = newNumberField();
        f->widget()->setObjectName(name);
        f->setAllowEmpty(true);
        form_->addRow(txt(label), f->widget());
        bindParam(f, {param});
        connect(f->widget(), &QLineEdit::textEdited, this, &MoldPanel::changed);
        return f;
    };
    if (kind == doc::FeatureType::Mold) {
        partingLine_ = combo("moldPartingLine");
        form_->addRow(txt("name.feature.partingLine"), partingLine_);
        bindParam(partingLine_, {"partingLine"});
        connect(partingLine_, qOverload<int>(&QComboBox::activated), this, [this] { changed(); });
        shrinkMode_ = new ChoiceBox({{"uniform", txt("ui.mold.shrinkUniform"), "moldShrinkUniform"}, {"axes", txt("ui.mold.shrinkAxes"), "moldShrinkAxes"}});
        shrinkMode_->setObjectName("moldShrinkMode");
        form_->addRow(txt("ui.mold.shrinkage"), shrinkMode_);
        bindParam(shrinkMode_, {"shrinkage.mode"});
        connect(shrinkMode_, &ChoiceBox::chosen, this, [this] { changed(); });
        shrink_ = number("shrinkage.value", "moldShrinkValue", "ui.mold.shrinkValue");
        shrinkX_ = number("shrinkage.sx", "moldShrinkX", "ui.mold.shrinkX");
        shrinkY_ = number("shrinkage.sy", "moldShrinkY", "ui.mold.shrinkY");
        shrinkZ_ = number("shrinkage.sz", "moldShrinkZ", "ui.mold.shrinkZ");
        center_ = new ChoiceBox({{"mass", txt("ui.mold.centerMass"), "moldCenterMass"}, {"origin", txt("ui.mold.centerOrigin"), "moldCenterOrigin"}});
        center_->setObjectName("moldShrinkCenter");
        form_->addRow(txt("ui.mold.shrinkCenter"), center_);
        bindParam(center_, {"shrinkage.center"});
        connect(center_, &ChoiceBox::chosen, this, [this] { changed(); });
        blockMode_ = new ChoiceBox({{"margin", txt("ui.mold.blockMargin"), "moldBlockMargin"}, {"size", txt("ui.mold.blockSize"), "moldBlockSize"}});
        blockMode_->setObjectName("moldBlockMode");
        form_->addRow(txt("ui.mold.block"), blockMode_);
        bindParam(blockMode_, {"block.mode"});
        connect(blockMode_, &ChoiceBox::chosen, this, [this] { changed(); });
        margin_ = length("block.margin", "moldMargin", "ui.mold.margin");
        sizeX_ = length("block.sizeX", "moldSizeX", "ui.mold.sizeX");
        sizeY_ = length("block.sizeY", "moldSizeY", "ui.mold.sizeY");
        sizeZ_ = length("block.sizeZ", "moldSizeZ", "ui.mold.sizeZ");
        radius_ = length("block.radius", "moldRadius", "ui.mold.blockRadius");
        surface_ = new ChoiceBox({{"auto", txt("ui.mold.surfaceAuto"), "moldSurfaceAuto"}, {"flat", txt("ui.mold.surfaceFlat"), "moldSurfaceFlat"}});
        surface_->setObjectName("moldSurface");
        form_->addRow(txt("ui.mold.surface"), surface_);
        bindParam(surface_, {"surface"});
        connect(surface_, &ChoiceBox::chosen, this, [this] { changed(); });
    } else if (kind == doc::FeatureType::MoldSide) {
        sideKind_ = new ChoiceBox({{"slider", txt("ui.mold.slider"), "moldSlider"}, {"lifter", txt("ui.mold.lifter"), "moldLifter"}});
        sideKind_->setObjectName("moldSideKind");
        form_->addRow(txt("ui.mold.sideKind"), sideKind_);
        bindParam(sideKind_, {"kind"});
        connect(sideKind_, &ChoiceBox::chosen, this, [this] { changed(); });
        faces_ = new QListWidget;
        faces_->setObjectName("moldFaces");
        faces_->setMaximumHeight(90);
        form_->addRow(txt("ui.mold.undercutFaces"), faces_);
        bindParam(faces_, {"faces"});
        connect(faces_, &QListWidget::itemChanged, this, [this] { changed(); });
        margin_ = length("margin", "moldMargin", "ui.mold.sideMargin");
        ejectStroke_ = length("ejectStroke", "moldEjectStroke", "ui.mold.ejectStroke");
    } else if (kind == doc::FeatureType::MoldInsert) {
        sketchBox_ = combo("moldSketch");
        form_->addRow(txt("ui.mold.contour"), sketchBox_);
        bindParam(sketchBox_, {"sketch"});
        connect(sketchBox_, qOverload<int>(&QComboBox::activated), this, [this] { changed(); });
        half_ = new ChoiceBox({{"core", txt("ui.mold.core"), "moldHalfCore"}, {"cavity", txt("ui.mold.cavity"), "moldHalfCavity"}});
        half_->setObjectName("moldHalf");
        form_->addRow(txt("ui.mold.half"), half_);
        bindParam(half_, {"half"});
        connect(half_, &ChoiceBox::chosen, this, [this] { changed(); });
        depth_ = length("depth", "moldDepth", "ui.mold.depth");
        radius_ = length("radius", "moldRadius", "ui.mold.insertRadius");
    } else if (kind == doc::FeatureType::MoldFeed) {
        sketchBox_ = combo("moldRunnerSketch");
        form_->addRow(txt("ui.mold.runner"), sketchBox_);
        bindParam(sketchBox_, {"runners.0.sketch"});
        connect(sketchBox_, qOverload<int>(&QComboBox::activated), this, [this] { changed(); });
        runnerKind_ = new ChoiceBox({{"round", txt("ui.mold.runnerRound"), "moldRunnerRound"},
                                     {"trapezoid", txt("ui.mold.runnerTrapezoid"), "moldRunnerTrapezoid"},
                                     {"halfRound", txt("ui.mold.runnerHalfRound"), "moldRunnerHalfRound"}});
        runnerKind_->setObjectName("moldRunnerKind");
        form_->addRow(txt("ui.mold.runnerKind"), runnerKind_);
        bindParam(runnerKind_, {"runners.0.kind"});
        connect(runnerKind_, &ChoiceBox::chosen, this, [this] { changed(); });
        runnerD_ = length("runners.0.D", "moldRunnerD", "ui.mold.runnerD");
        gateKind_ = new ChoiceBox({{"side", txt("ui.mold.gateSide"), "moldGateSide"}, {"tunnel", txt("ui.mold.gateTunnel"), "moldGateTunnel"},
                                   {"pin", txt("ui.mold.gatePin"), "moldGatePin"}});
        gateKind_->setObjectName("moldGateKind");
        form_->addRow(txt("ui.mold.gateKind"), gateKind_);
        bindParam(gateKind_, {"gates.0.kind"});
        connect(gateKind_, &ChoiceBox::chosen, this, [this] { changed(); });
        gatePoint_ = combo("moldGatePoint");
        form_->addRow(txt("ui.mold.gatePoint"), gatePoint_);
        bindParam(gatePoint_, {"gates.0.at"});
        connect(gatePoint_, qOverload<int>(&QComboBox::activated), this, [this] { changed(); });
        slugPoint_ = combo("moldColdSlug");
        form_->addRow(txt("ui.mold.coldSlug"), slugPoint_);
        bindParam(slugPoint_, {"coldSlug.at"});
        connect(slugPoint_, qOverload<int>(&QComboBox::activated), this, [this] { changed(); });
    }
}

void MoldPanel::fillLists(const Json& def) {
    const auto d = model_.doc();
    const doc::Element& e = d->active();
    if (mold_) fillCombo(mold_, featuresOf(e, doc::FeatureType::Mold), false, def.value("mold", std::string()));
    if (faces_) fillFaces(def.value("faces", Json::array()));
    if (partingLine_) fillCombo(partingLine_, featuresOf(e, doc::FeatureType::PartingLine), true, def.value("partingLine", std::string()));
    std::vector<std::pair<std::string, std::string>> sketches;
    for (const auto& f : e.features())
        if (f->sketchData()) sketches.push_back({f->id(), f->name()});
    if (sketchBox_) {
        const std::string cur = kind_ == doc::FeatureType::MoldFeed && def.contains("runners") && !def["runners"].empty()
                                    ? def["runners"][0].value("sketch", std::string())
                                    : def.value("sketch", std::string());
        fillCombo(sketchBox_, sketches, kind_ == doc::FeatureType::MoldFeed, cur);
    }
    auto pointOf = [](const Json& at) { return at.is_object() ? at.value("sketch", std::string()) + "/" + at.value("entity", std::string()) : std::string(); };
    if (gatePoint_)
        fillCombo(gatePoint_, sketchPoints(e), true, def.contains("gates") && !def["gates"].empty() ? pointOf(def["gates"][0]["at"]) : std::string());
    if (slugPoint_) fillCombo(slugPoint_, sketchPoints(e), true, def.contains("coldSlug") ? pointOf(def["coldSlug"]["at"]) : std::string());
}

void MoldPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    sketch_.clear();
    regions_.reset();
    edge_.clear();
    for (ExprField* f : {minAngle_, shrink_, shrinkX_, shrinkY_, shrinkZ_, margin_, sizeX_, sizeY_, sizeZ_, radius_, ejectStroke_, depth_, runnerD_})
        if (f) f->widget()->clear();
    if (dir_) dir_->setCurrent("y"), reverse_->setChecked(false);
    if (shrinkMode_) shrinkMode_->setCurrent("uniform"), center_->setCurrent("mass"), blockMode_->setCurrent("margin"), surface_->setCurrent("auto");
    if (margin_ && kind_ == doc::FeatureType::Mold) margin_->widget()->setText("20");
    if (sideKind_) sideKind_->setCurrent("slider"), faces_->clear();
    if (half_) half_->setCurrent("core");
    if (depth_) depth_->widget()->setText("10");
    if (runnerKind_) runnerKind_->setCurrent("round"), gateKind_->setCurrent("side");
    if (shrink_) {
        const auto d = model_.doc();
        QString hint;
        if (const auto& m = d->active().material(); m && m->contains("shrinkage"))
            hint = plainNumber(0.5 * ((*m)["shrinkage"].value("min", 0.0) + (*m)["shrinkage"].value("max", 0.0)));
        shrink_->widget()->setPlaceholderText(hint.isEmpty() ? QString("0") : hint);
    }
    fillLists(Json::object());
    changed();
}

void MoldPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != kind_ || !f->pattern()) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    auto put = [&](ExprField* field, const Json& o, const char* key, const std::string& unit) {
        if (field && o.is_object() && o.contains(key) && o[key].is_string()) field->widget()->setText(displayExpr(o[key].get<std::string>(), unit));
    };
    if (dir_) {
        const Json& dj = def.value("direction", Json::object());
        if (dj.contains("edge")) {
            edge_ = dj["edge"].get<std::string>();
            dir_->setCurrent("edge");
        } else {
            const std::string a = dj.value("datum", std::string("axis:y"));
            dir_->setCurrent(QString::fromStdString(a.size() > 5 ? a.substr(5) : "y"));
        }
        reverse_->setChecked(def.value("reverse", false));
        put(minAngle_, def, "minAngle", d->angleUnit());
    }
    if (shrinkMode_) {
        const Json& sh = def.value("shrinkage", Json::object());
        shrinkMode_->setCurrent(QString::fromStdString(sh.value("mode", std::string("uniform"))));
        center_->setCurrent(QString::fromStdString(sh.value("center", std::string("mass"))));
        for (auto [field, key] : {std::pair{shrink_, "value"}, {shrinkX_, "sx"}, {shrinkY_, "sy"}, {shrinkZ_, "sz"}})
            if (sh.contains(key)) field->widget()->setText(QString::fromStdString(sh[key].get<std::string>()));
        const Json& b = def.value("block", Json::object());
        blockMode_->setCurrent(QString::fromStdString(b.value("mode", std::string("margin"))));
        margin_->widget()->clear();
        for (auto [field, key] : {std::pair{margin_, "margin"}, {sizeX_, "sizeX"}, {sizeY_, "sizeY"}, {sizeZ_, "sizeZ"}, {radius_, "radius"}}) put(field, b, key, d->lengthUnit());
        surface_->setCurrent(QString::fromStdString(def.value("surface", std::string("auto"))));
    }
    if (sideKind_) {
        sideKind_->setCurrent(QString::fromStdString(def.value("kind", std::string("slider"))));
        put(margin_, def, "margin", d->lengthUnit());
        put(ejectStroke_, def, "ejectStroke", d->lengthUnit());
    }
    if (half_) {
        half_->setCurrent(QString::fromStdString(def.value("half", std::string("core"))));
        depth_->widget()->clear();
        put(depth_, def, "depth", d->lengthUnit());
        put(radius_, def, "radius", d->lengthUnit());
    }
    if (runnerKind_) {
        if (def.contains("runners") && !def["runners"].empty()) {
            runnerKind_->setCurrent(QString::fromStdString(def["runners"][0].value("kind", std::string("round"))));
            put(runnerD_, def["runners"][0], "D", d->lengthUnit());
        }
        if (def.contains("gates") && !def["gates"].empty()) gateKind_->setCurrent(QString::fromStdString(def["gates"][0].value("kind", std::string("side"))));
    }
    fillLists(def);
    changed();
}

void MoldPanel::fillFaces(const Json& chosen) {
    faces_->blockSignals(true);
    faces_->clear();
    auto add = [this](const std::string& n, bool on) {
        const QString q = QString::fromStdString(n);
        if (const auto found = faces_->findItems(q, Qt::MatchExactly); !found.isEmpty()) {
            if (on) found.front()->setCheckState(Qt::Checked);
            return;
        }
        auto* item = new QListWidgetItem(q);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        faces_->addItem(item);
    };
    if (const auto pr = model_.result(); pr && pr->final)
        if (const auto it = pr->final->molds.find(comboId(mold_)); it != pr->final->molds.end())
            for (const auto& n : it->second.value("undercuts", Json::array()))
                if (n.is_string()) add(n.get<std::string>(), false);
    for (const auto& n : chosen)
        if (n.is_string()) add(n.get<std::string>(), true);
    faces_->blockSignals(false);
}

bool MoldPanel::pick(const PickTarget& t) {
    if (dir_ && t.kind == PickTarget::Kind::Edge) {
        edge_ = t.name;
        dir_->setCurrent("edge");
        changed();
        return true;
    }
    if (faces_ && t.kind == PickTarget::Kind::Face) {
        const QString n = QString::fromStdString(t.name);
        const auto found = faces_->findItems(n, Qt::MatchExactly);
        if (found.isEmpty()) {
            auto* item = new QListWidgetItem(n);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Checked);
            faces_->addItem(item);
        } else {
            found.front()->setCheckState(found.front()->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
        }
        changed();
        return true;
    }
    return false;
}

std::vector<std::string> MoldPanel::faceList() const {
    std::vector<std::string> out;
    if (faces_)
        for (int i = 0; i < faces_->count(); ++i)
            if (faces_->item(i)->checkState() == Qt::Checked) out.push_back(faces_->item(i)->text().toStdString());
    return out;
}

bool MoldPanel::canAccept() const {
    switch (kind_) {
        case doc::FeatureType::PartingLine:
        case doc::FeatureType::Mold: return dir_->current() != "edge" || !edge_.empty();
        case doc::FeatureType::MoldSide: return !comboId(mold_).empty() && !faceList().empty();
        case doc::FeatureType::MoldInsert: return !comboId(mold_).empty() && !comboId(sketchBox_).empty() && !depth_->expression().empty();
        default:
            return !comboId(mold_).empty() && (!comboId(sketchBox_).empty() || !comboId(gatePoint_).empty() || !comboId(slugPoint_).empty());
    }
}

QString MoldPanel::needed() const {
    if (faces_ && faceList().empty()) return txt("ui.mold.needFaces");
    if (mold_ && comboId(mold_).empty()) return txt("ui.mold.needMold");
    return text("ui.wait.feature");
}

void MoldPanel::updateLabels() {
    FeaturePanel::updateLabels();
    if (minAngle_) showExprState(minAngle_, expr::ANGLE);
    const bool axes = shrinkMode_ && shrinkMode_->current() == "axes";
    const bool size = blockMode_ && blockMode_->current() == "size";
    auto rowVisible = [this](QWidget* w, bool on) {
        if (!w) return;
        if (QWidget* label = form_->labelForField(dimRow(w))) label->setVisible(on);
        else if (QWidget* l2 = form_->labelForField(w)) l2->setVisible(on);
        dimRow(w)->setVisible(on);
        w->setVisible(on);
    };
    if (shrinkMode_) {
        rowVisible(shrink_->widget(), !axes);
        for (ExprField* f : {shrinkX_, shrinkY_, shrinkZ_}) rowVisible(f->widget(), axes);
        rowVisible(margin_->widget(), !size);
        for (ExprField* f : {sizeX_, sizeY_, sizeZ_}) rowVisible(f->widget(), size);
    }
    if (sideKind_) rowVisible(ejectStroke_->widget(), sideKind_->current() == "lifter");
}

Json MoldPanel::definition() const {
    Json def = {{"type", std::string(doc::featureTypeName(kind_))}};
    auto set = [](Json& o, const char* key, const ExprField* f) {
        if (f && !f->expression().empty()) o[key] = f->expression();
    };
    if (dir_) {
        def["direction"] = dir_->current() == "edge" ? Json{{"edge", edge_}} : Json{{"datum", "axis:" + dir_->current().toStdString()}};
        if (reverse_->isChecked()) def["reverse"] = true;
        set(def, "minAngle", minAngle_);
    } else {
        def["mold"] = comboId(mold_);
    }
    if (kind_ == doc::FeatureType::Mold) {
        if (!comboId(partingLine_).empty()) def["partingLine"] = comboId(partingLine_);
        Json sh = {{"mode", shrinkMode_->current().toStdString()}};
        if (shrinkMode_->current() == "axes") {
            set(sh, "sx", shrinkX_), set(sh, "sy", shrinkY_), set(sh, "sz", shrinkZ_);
        } else {
            set(sh, "value", shrink_);
        }
        if (center_->current() != "mass") sh["center"] = center_->current().toStdString();
        if (sh.size() > 1 || shrinkMode_->current() == "axes") def["shrinkage"] = sh;
        Json b = {{"mode", blockMode_->current().toStdString()}};
        if (blockMode_->current() == "size") {
            set(b, "sizeX", sizeX_), set(b, "sizeY", sizeY_), set(b, "sizeZ", sizeZ_);
        } else {
            set(b, "margin", margin_);
        }
        set(b, "radius", radius_);
        def["block"] = b;
        if (surface_->current() != "auto") def["surface"] = surface_->current().toStdString();
    } else if (kind_ == doc::FeatureType::MoldSide) {
        def["faces"] = faceList();
        def["kind"] = sideKind_->current().toStdString();
        set(def, "margin", margin_);
        if (sideKind_->current() == "lifter") set(def, "ejectStroke", ejectStroke_);
    } else if (kind_ == doc::FeatureType::MoldInsert) {
        def["sketch"] = comboId(sketchBox_);
        def["half"] = half_->current().toStdString();
        set(def, "depth", depth_);
        set(def, "radius", radius_);
    } else if (kind_ == doc::FeatureType::MoldFeed) {
        auto pointJson = [](const std::string& p) {
            const auto s = p.find('/');
            return Json{{"sketch", p.substr(0, s)}, {"entity", p.substr(s + 1)}};
        };
        if (!comboId(sketchBox_).empty()) {
            Json r = {{"sketch", comboId(sketchBox_)}, {"kind", runnerKind_->current().toStdString()}};
            set(r, "D", runnerD_);
            def["runners"] = Json::array({r});
        }
        if (!comboId(gatePoint_).empty()) def["gates"] = Json::array({{{"kind", gateKind_->current().toStdString()}, {"at", pointJson(comboId(gatePoint_))}}});
        if (!comboId(slugPoint_).empty()) def["coldSlug"] = {{"at", pointJson(comboId(slugPoint_))}};
    }
    return def;
}

}
