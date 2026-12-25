// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/instance_pattern_panel.h"

#include "app_assembly/widgets.h"
#include "app_features/panel_model.h"
#include "app_widgets/flip_button.h"
#include "app_widgets/messages.h"
#include "expr/quantity.h"

#include <QFormLayout>
#include <QRegularExpression>
#include <QVBoxLayout>

#include <algorithm>

namespace construe::app {

namespace {
const std::pair<const char*, const char*> MODES[] = {{"linear", "ui.common.linear"}, {"circular", "ui.common.circular"}, {"feature", "ui.instancePattern.byPartPattern"},
                                                   {"mirror", "ui.instancePattern.mirror"}, {"sketch", "ui.instancePattern.bySketch"}};
}

InstancePatternPanel::InstancePatternPanel(PanelModel& model, QWidget* parent) : CommandPanel(parent), model_(model) {
    setObjectName("instancePatternPanel");
    fields_ = app_widgets::createSelectionFieldGroup(this);
    auto* col = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(txt("ui.instancePattern.instancePattern"), PanelHeader::CommandButtons{"ipOk", "ipCancel"});
    setAcceptButton(head->okButton());
    col->addWidget(head->widget());
    auto* body = new QWidget;
    body->setObjectName("panelBody");
    auto* bodyCol = new QVBoxLayout(body);
    bodyCol->setContentsMargins(0, 0, 0, 0);
    col->addWidget(new PanelScroll(body), 1);
    auto* form = form_ = new PanelForm;
    bodyCol->addLayout(form);
    mode_ = new QComboBox;
    mode_->setObjectName("ipMode");
    for (const auto& [id, label] : MODES) mode_->addItem(QString::fromUtf8(txt(label)), QString(id));
    form->addRow(txt("ui.common.type"), mode_);
    sourceBtn_ = app_widgets::createSelectionFieldWidget("ipSource", txt("ui.instancePattern.clickAPartInThe"), this);
    sourceBtn_->addTo(form, txt("ui.instancePattern.instance"));
    refBtn_ = app_widgets::createSelectionFieldWidget("ipRef", txt("ui.instancePattern.clickAnEdgeAxisOr"), this);
    refLabel_ = new QLabel(txt("ui.common.direction"));
    refBtn_->addTo(form, refLabel_);
    for (auto* f : {sourceBtn_, refBtn_}) f->setRequired(true), fields_->add(f);
    sourceBtn_->onRemoved(this, [this](int) {
        source_.clear();
        setActiveField(Field::Source);
        emit changed();
    });
    refBtn_->onRemoved(this, [this](int) {
        ref_.clear();
        feature_->clear();
        setActiveField(Field::Ref);
        emit changed();
    });
    feature_ = new QComboBox;
    feature_->setObjectName("ipFeature");
    featureLabel_ = new QLabel(txt("ui.instancePattern.partPattern"));
    form->addRow(featureLabel_, feature_);
    count_ = app_widgets::createExprField();
    count_->setChecker(&model_.session(), expr::DIMLESS);
    count_->widget()->setText("3");
    count_->widget()->setObjectName("ipCount");
    countLabel_ = new QLabel(txt("ui.common.count"));
    form->addRow(countLabel_, count_->widget());
    spacing_ = app_widgets::createExprField();
    spacing_->setChecker(&model_.session(), expr::LENGTH);
    spacing_->widget()->setText("50");
    spacing_->widget()->setObjectName("ipSpacing");
    spacingLabel_ = new QLabel(txt("ui.common.spacing"));
    form->addRow(spacingLabel_, spacing_->widget());
    angle_ = app_widgets::createExprField();
    angle_->setChecker(&model_.session(), expr::ANGLE);
    angle_->widget()->setText("360");
    angle_->widget()->setObjectName("ipAngle");
    angleLabel_ = new QLabel(txt("ui.common.angle"));
    form->addRow(angleLabel_, angle_->widget());
    reverse_ = new FlipButton("ipReverse", txt("ui.instancePattern.flipThePatternDirection"));
    reverseLabel_ = new QLabel(txt("ui.common.flip"));
    form->addRow(reverseLabel_, reverse_);
    mirroredPart_ = new QCheckBox(txt("ui.instancePattern.mirroredPart"));
    mirroredPart_->setObjectName("ipMirroredPart");
    mirroredPart_->setToolTip(txt("ui.instancePattern.mirroredPartHint"));
    form->addRow(QString(), mirroredPart_);
    sketch_ = new QComboBox;
    sketch_->setObjectName("ipSketch");
    sketchLabel_ = new QLabel(txt("ui.instancePattern.sketch"));
    form->addRow(sketchLabel_, sketch_);
    skip_ = new QLineEdit;
    skip_->setObjectName("ipSkip");
    skip_->setToolTip(txt("ui.instancePattern.skipHint"));
    form->addRow(txt("ui.instancePattern.skip"), skip_);
    form->moveToSection(form->addSection("ipSkip", txt("ui.panelSection.skipInstances")), {skip_});
    bodyCol->addStretch(1);
    connect(mode_, &QComboBox::activated, this, [this] {
        ref_.clear();
        feature_->clear();
        if (mode() == "sketch") fillSketches({});
        setActiveField(source_.empty() ? Field::Source : Field::Ref);
        emit changed();
    });
    fields_->onActiveChanged(this, [this](SelectionFieldWidget* f) {
        setActiveField(f == sourceBtn_ ? Field::Source : Field::Ref);
    });
    for (ExprField* e : {count_, spacing_, angle_}) connect(e->widget(), &QLineEdit::textEdited, this, [this] { emit changed(); });
    connect(reverse_, &QToolButton::toggled, this, [this] { emit changed(); });
    connect(mirroredPart_, &QCheckBox::toggled, this, [this] { emit changed(); });
    connect(feature_, &QComboBox::activated, this, [this] { emit changed(); });
    connect(sketch_, &QComboBox::activated, this, [this] {
        ref_ = sketch_->currentData().toString().toStdString();
        sync();
        emit changed();
    });
    connect(skip_, &QLineEdit::textEdited, this, [this] { emit changed(); });
    head->onAccepted(this, [this] { accepted(); });
    head->onCancelled(this, [this] { cancelled(); });
    head->acceptOnEnter(this);
}

void InstancePatternPanel::start(const std::optional<std::string>& editing, const Json& def) {
    form_->collapseSections();
    editing_ = editing;
    source_ = def.value("source", std::string());
    const std::string m = def.value("mode", std::string("linear"));
    {
        const QSignalBlocker b1(mode_), b2(reverse_), b3(mirroredPart_);
        mode_->setCurrentIndex(std::max(0, mode_->findData(QString::fromStdString(m))));
        ref_.clear();
        count_->widget()->setText(m == "circular" ? "4" : "3");
        spacing_->widget()->setText("50");
        angle_->widget()->setText("360");
        reverse_->setChecked(false);
        mirroredPart_->setChecked(m == "mirror" && def.value("part", std::string()) == "mirrored");
        if (m == "linear" && def.contains("directions") && !def["directions"].empty()) {
            const auto& d0 = def["directions"][0];
            ref_ = d0.value("ref", std::string());
            count_->widget()->setText(QString::fromStdString(d0.value("count", std::string("3"))));
            spacing_->widget()->setText(QString::fromStdString(d0.value("spacing", std::string("50"))));
            reverse_->setChecked(d0.value("reverse", false));
        } else if (m == "circular") {
            ref_ = def.value("axis", std::string());
            count_->widget()->setText(QString::fromStdString(def.value("count", std::string("4"))));
            angle_->widget()->setText(QString::fromStdString(def.value("angle", std::string("360"))));
            reverse_->setChecked(def.value("reverse", false));
        } else if (m == "feature" && def.contains("feature")) {
            ref_ = def["feature"].value("instance", std::string());
        } else if (m == "mirror") {
            ref_ = def.value("plane", std::string());
        } else if (m == "sketch") {
            ref_ = def.value("sketch", std::string());
        }
        QStringList skip;
        if (def.contains("skip") && def["skip"].is_array())
            for (const auto& x : def["skip"]) skip << QString::fromStdString(x.get<std::string>());
        skip_->setText(skip.join(", "));
    }
    fillSketches(m == "sketch" ? ref_ : std::string());
    fillFeatures(m == "feature" && def.contains("feature") ? def["feature"].value("feature", std::string()) : std::string());
    field_ = source_.empty() ? Field::Source : Field::Ref;
    sync();
    form_->captureSectionDefaults(!editing.has_value());
    form_->endOpening();
}

void InstancePatternPanel::setActiveField(Field f) {
    field_ = f;
    sync();
}

void InstancePatternPanel::setSource(const std::string& instance) {
    source_ = instance;
    if (field_ == Field::Source) field_ = Field::Ref;
    sync();
    emit changed();
}

void InstancePatternPanel::setRef(const std::string& ref) {
    ref_ = ref;
    if (mode() == "feature") fillFeatures({});
    sync();
    emit changed();
}

std::string InstancePatternPanel::mode() const { return mode_->currentData().toString().toStdString(); }

void InstancePatternPanel::fillFeatures(const std::string& selected) {
    const QSignalBlocker b(feature_);
    feature_->clear();
    if (mode() != "feature" || ref_.empty() || !features_) return;
    for (const auto& [id, name] : features_(ref_)) feature_->addItem(name, QString::fromStdString(id));
    if (!selected.empty()) feature_->setCurrentIndex(std::max(0, feature_->findData(QString::fromStdString(selected))));
}

void InstancePatternPanel::fillSketches(const std::string& selected) {
    const QSignalBlocker b(sketch_);
    sketch_->clear();
    if (mode() != "sketch" || !sketches_) return;
    for (const auto& [id, name] : sketches_()) sketch_->addItem(name, QString::fromStdString(id));
    const int i = selected.empty() ? 0 : sketch_->findData(QString::fromStdString(selected));
    if (sketch_->count() > 0) sketch_->setCurrentIndex(std::max(0, i));
    ref_ = sketch_->currentIndex() >= 0 ? sketch_->currentData().toString().toStdString() : std::string();
}

std::vector<PickTarget::Kind> InstancePatternPanel::fieldKinds() const {
    using K = PickTarget::Kind;
    if (activeField() == Field::Source || mode() == "feature" || mode() == "sketch") return {K::Face, K::Edge, K::Vertex};
    if (mode() == "mirror") return {K::Face, K::Plane, K::SketchEntity};
    return {K::Face, K::Edge, K::Vertex, K::Plane, K::Axis, K::Origin, K::SketchEntity};
}

QString InstancePatternPanel::prompt() const { return text("ui.wait.instancePattern"); }

QString InstancePatternPanel::whyNotAccept() const { return text("ui.instancePattern.incomplete"); }

std::vector<std::string> InstancePatternPanel::selectedRefs() const {
    if (ref_.empty()) return {};
    return {ref_};
}

void InstancePatternPanel::sync() {
    refreshAccept();
    const std::string m = mode();
    auto items = [&](const std::string& r) {
        return r.empty() ? std::vector<SelectionItem>{} : std::vector<SelectionItem>{{labeler_ ? labeler_(r) : QString::fromStdString(r), {}, r}};
    };
    refBtn_->setPrompt(m == "feature"  ? txt("ui.instancePattern.clickAPartWithA")
                       : m == "mirror" ? txt("ui.instancePattern.clickAPlane")
                                       : txt("ui.instancePattern.clickAnEdgeAxisOr"));
    sourceBtn_->setSelection(items(source_));
    sourceBtn_->widget()->setToolTip(QString::fromStdString(source_));
    refBtn_->setSelection(items(ref_));
    refBtn_->widget()->setToolTip(QString::fromStdString(ref_));
    const bool bySketch = m == "sketch";
    fields_->setActive(field_ == Field::Source || bySketch ? sourceBtn_ : refBtn_);
    refLabel_->setText(m == "linear"     ? txt("ui.common.direction")
                       : m == "circular" ? txt("ui.common.axis")
                       : m == "mirror"   ? txt("ui.instancePattern.mirrorPlane")
                                         : txt("ui.instancePattern.partWithPattern"));
    refBtn_->widget()->setVisible(!bySketch);
    refLabel_->setVisible(!bySketch);
    sketch_->setVisible(bySketch);
    sketchLabel_->setVisible(bySketch);
    const bool feat = m == "feature" || m == "mirror" || bySketch;
    feature_->setVisible(m == "feature");
    featureLabel_->setVisible(m == "feature");
    count_->widget()->setVisible(!feat);
    countLabel_->setVisible(!feat);
    spacing_->widget()->setVisible(m == "linear");
    spacingLabel_->setVisible(m == "linear");
    angle_->widget()->setVisible(m == "circular");
    angleLabel_->setVisible(m == "circular");
    reverse_->setVisible(!feat);
    reverseLabel_->setVisible(!feat);
    mirroredPart_->setVisible(m == "mirror");
}

bool InstancePatternPanel::ready() const {
    if (source_.empty() || ref_.empty()) return false;
    return mode() != "feature" || feature_->currentIndex() >= 0;
}

Json InstancePatternPanel::definition() const {
    const auto d = model_.doc();
    const std::string m = mode();
    Json def = {{"source", source_}, {"mode", m}};
    auto count = [&] {
        const std::string t = count_->expression();
        return t.empty() ? std::string("1") : t;
    };
    if (m == "linear") {
        Json dir = {{"ref", ref_}, {"count", count()}, {"spacing", spacing_->expression()}};
        if (reverse_->isChecked()) dir["reverse"] = true;
        def["directions"] = Json::array({dir});
    } else if (m == "circular") {
        def["axis"] = ref_;
        def["count"] = count();
        def["angle"] = angle_->expression();
        if (reverse_->isChecked()) def["reverse"] = true;
    } else if (m == "mirror") {
        def["plane"] = ref_;
        if (mirroredPart_->isChecked()) def["part"] = "mirrored";
    } else if (m == "sketch") {
        def["sketch"] = ref_;
    } else {
        def["feature"] = {{"instance", ref_}, {"feature", feature_->currentData().toString().toStdString()}};
    }
    Json skip = Json::array();
    for (const QString& x : skip_->text().split(QRegularExpression("[,;\\s]+"), Qt::SkipEmptyParts))
        if (std::find(skip.begin(), skip.end(), x.toStdString()) == skip.end()) skip.push_back(x.toStdString());
    if (!skip.empty()) def["skip"] = skip;
    return def;
}

}
