// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/weld_panel.h"

#include "app_assembly/widgets.h"
#include "app_features/panel_model.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "pmi/pmi.h"
#include "pmi/weld.h"
#include "api_library/catalogs.h"
#include "api/core.h"
#include "api_sheet/sheet_metal.h"
#include "kernel/tessellation.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "expr/quantity.h"

#include <QFormLayout>
#include <QIntValidator>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace construe::app {

namespace {

QString jointName(const std::string& j) {
    if (j == "butt") return txt("ui.weld.butt");
    if (j == "corner") return txt("ui.weld.corner");
    if (j == "tee") return txt("ui.weld.tee");
    if (j == "lap") return txt("ui.weld.lap");
    return QString::fromStdString(j);
}

const Json* findStandard(const std::string& id) {
    for (const auto& s : api_sheet::SheetMetal::weldTypes()["standards"])
        if (s["id"] == id) return &s;
    return nullptr;
}

const Json* findType(const std::string& standard, const std::string& type) {
    const Json* s = findStandard(standard);
    if (!s) return nullptr;
    for (const auto& t : (*s)["types"])
        if (t["type"] == type) return &t;
    return nullptr;
}

}

WeldPanel::WeldPanel(PanelModel& model, QWidget* parent) : CommandPanel(parent), model_(model) {
    setObjectName("weldPanel");
    auto* col = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(txt("ui.common.weld"), PanelHeader::CommandButtons{"weldOk", "weldCancel"});
    setAcceptButton(head->okButton());
    col->addWidget(head->widget());
    auto* body = new QWidget;
    body->setObjectName("panelBody");
    auto* bodyCol = new QVBoxLayout(body);
    bodyCol->setContentsMargins(0, 0, 0, 0);
    col->addWidget(new PanelScroll(body), 1);
    auto* form = form_ = new PanelForm;
    bodyCol->addLayout(form);
    facesLabel_ = app_widgets::createSelectionFieldWidget("weldFaces", text("ui.weld.pickFaces"), this);
    facesLabel_->setManyFormat(txt("ui.common.facesN"));
    facesLabel_->setRequired(true);
    facesLabel_->addTo(form, txt("ui.common.faces"));
    faceItems_ = facesLabel_->items();
    facesLabel_->onRemoved(this, [this](int i) {
        if (i < int(faces_.size())) toggleFace(faces_[size_t(i)]);
    });
    edgesLabel_ = app_widgets::createSelectionFieldWidget("weldEdges", txt("ui.weld.pickEdges"), this);
    edgesLabel_->setManyFormat(txt("ui.common.edgesN"));
    edgesLabel_->addTo(form, txt("ui.common.edges"));
    edgeItems_ = edgesLabel_->items();
    pointsLabel_ = app_widgets::createSelectionFieldWidget("weldPoints", txt("ui.weld.pickPoints"), this);
    pointsLabel_->setManyFormat(txt("ui.common.pointsN"));
    pointsLabel_->setRequired(true);
    pointsLabel_->addTo(form, txt("ui.weld.points"));
    pointItems_ = pointsLabel_->items();
    pointsLabel_->onRemoved(this, [this](int i) {
        if (i < int(points_.size())) togglePoint(points_[size_t(i)]);
        else if (i < int(points_.size() + facePoints_.size())) removeFacePoint(size_t(i) - points_.size());
    });
    faceU_ = new QLineEdit;
    faceU_->setObjectName("weldFaceU");
    faceULabel_ = new QLabel(txt("ui.weld.faceU"));
    form->addRow(faceULabel_, faceU_);
    faceV_ = new QLineEdit;
    faceV_->setObjectName("weldFaceV");
    faceVLabel_ = new QLabel(txt("ui.weld.faceV"));
    form->addRow(faceVLabel_, faceV_);
    for (QLineEdit* e : {faceU_, faceV_})
        connect(e, &QLineEdit::textEdited, this, [this] {
            if (facePoints_.empty() || !facePoints_.back().contains("at")) return;
            const auto u = parseDecimal(faceU_->text()), v = parseDecimal(faceV_->text());
            if (!u || !v) return;
            facePoints_.back()["at"] = Json::array({*u, *v});
            sync();
            emit changed();
        });
    nodesLabel_ = new QLabel;
    nodesLabel_->setObjectName("weldNodes");
    nodesCaption_ = new QLabel(txt("ui.weld.nodes"));
    form->addRow(nodesCaption_, nodesLabel_);
    edgesLabel_->onRemoved(this, [this](int i) {
        if (i < int(edges_.size())) toggleEdge(edges_[size_t(i)]);
    });
    standard_ = new QComboBox;
    standard_->setObjectName("weldStandard");
    fillStandards();
    form->addRow(txt("ui.common.standard"), standard_);
    type_ = new QComboBox;
    type_->setObjectName("weldType");
    form->addRow(txt("ui.common.type"), type_);
    process_ = new QComboBox;
    process_->setObjectName("weldProcess");
    processLabel_ = new QLabel(txt("ui.weld.process"));
    form->addRow(processLabel_, process_);
    leg_ = app_widgets::createExprField();
    leg_->setChecker(&model_.session(), expr::LENGTH);
    leg_->widget()->setObjectName("weldLeg");
    legLabel_ = new QLabel(txt("ui.weld.leg"));
    form->addRow(legLabel_, leg_->widget());
    diameter_ = app_widgets::createExprField();
    diameter_->setChecker(&model_.session(), expr::LENGTH);
    diameter_->widget()->setObjectName("weldDiameter");
    diameterLabel_ = new QLabel(txt("ui.weld.diameter"));
    form->addRow(diameterLabel_, diameter_->widget());
    spotMode_ = new QComboBox;
    spotMode_->setObjectName("weldSpotMode");
    spotMode_->addItem(txt("ui.weld.spotSingle"), QString("single"));
    spotMode_->addItem(txt("ui.weld.spotLine"), QString("line"));
    spotModeLabel_ = new QLabel(txt("ui.weld.spotMode"));
    form->addRow(spotModeLabel_, spotMode_);
    spotPitch_ = app_widgets::createExprField();
    spotPitch_->setChecker(&model_.session(), expr::LENGTH);
    spotPitch_->widget()->setObjectName("weldSpotPitch");
    spotPitch_->widget()->setText("20");
    spotPitchLabel_ = new QLabel(txt("ui.weld.spotPitch"));
    form->addRow(spotPitchLabel_, spotPitch_->widget());
    spotPattern_ = new QComboBox;
    spotPattern_->setObjectName("weldSpotPattern");
    spotPattern_->addItem(txt("ui.weld.chain"), QString("chain"));
    spotPattern_->addItem(txt("ui.weld.staggered"), QString("staggered"));
    spotPatternLabel_ = new QLabel(txt("ui.weld.rowArrangement"));
    form->addRow(spotPatternLabel_, spotPattern_);
    group_ = new QComboBox;
    group_->setObjectName("weldGroup");
    group_->addItem(QString::fromUtf8("А"), QString::fromUtf8("А"));
    group_->addItem(QString::fromUtf8("Б"), QString::fromUtf8("Б"));
    groupLabel_ = new QLabel(txt("ui.weld.group"));
    form->addRow(groupLabel_, group_);
    side_ = new QComboBox;
    side_->setObjectName("weldSide");
    side_->addItem(txt("ui.weld.arrowSide"), QString());
    side_->addItem(txt("ui.weld.otherSide"), QString("back"));
    form->addRow(txt("ui.weld.side"), side_);
    {
        auto* row = new QHBoxLayout;
        roughness_ = new QComboBox;
        roughness_->setObjectName("weldRoughness");
        roughness_->addItem("\u2014", QString());
        for (const char* p : {"Ra", "Rz", "Rmax"}) roughness_->addItem(p, QString(p));
        roughnessValue_ = new QLineEdit;
        roughnessValue_->setObjectName("weldRoughnessValue");
        row->addWidget(roughness_);
        row->addWidget(roughnessValue_, 1);
        form->addRow(txt("ui.weld.roughness"), row);
    }
    {
        auto* form = form_;
        requirement_ = new QLineEdit;
        requirement_->setObjectName("weldRequirement");
        requirement_->setValidator(new QIntValidator(1, 999, requirement_));
        requirementLabel_ = new QLabel(txt("ui.weld.requirement"));
        form->addRow(requirementLabel_, requirement_);
        connect(requirement_, &QLineEdit::textChanged, this, [this] { sync(); });
    }
    allAround_ = new QCheckBox(txt("ui.weld.allAround"));
    allAround_->setObjectName("weldAllAround");
    openLine_ = new QCheckBox(txt("ui.weld.openLine"));
    openLine_->setObjectName("weldOpenLine");
    field_ = new QCheckBox(txt("ui.weld.fieldWeld"));
    field_->setObjectName("weldField");
    removeReinforcement_ = new QCheckBox(txt("ui.weld.removeReinforcement"));
    removeReinforcement_->setObjectName("weldRemoveReinforcement");
    smooth_ = new QCheckBox(txt("ui.weld.smoothTransition"));
    smooth_->setObjectName("weldSmooth");
    intermittent_ = new QCheckBox(txt("ui.weld.intermittent"));
    intermittent_->setObjectName("weldIntermittent");
    for (QCheckBox* c : {allAround_, openLine_, field_, removeReinforcement_, smooth_, intermittent_}) form->addRow(c);
    auto* form2 = form;
    length_ = app_widgets::createExprField();
    length_->setChecker(&model_.session(), expr::LENGTH);
    length_->widget()->setText("50");
    length_->widget()->setObjectName("weldLength");
    lengthLabel_ = new QLabel(txt("ui.weld.segmentLength"));
    form2->addRow(lengthLabel_, length_->widget());
    pitch_ = app_widgets::createExprField();
    pitch_->setChecker(&model_.session(), expr::LENGTH);
    pitch_->widget()->setText("100");
    pitch_->widget()->setObjectName("weldPitch");
    pitchLabel_ = new QLabel(txt("ui.common.pitch"));
    form2->addRow(pitchLabel_, pitch_->widget());
    pattern_ = new QComboBox;
    pattern_->setObjectName("weldPattern");
    pattern_->addItem(txt("ui.weld.chain"), QString("chain"));
    pattern_->addItem(txt("ui.weld.staggered"), QString("staggered"));
    patternLabel_ = new QLabel(txt("ui.weld.arrangement"));
    form2->addRow(patternLabel_, pattern_);
    reverse_ = new QCheckBox(txt("ui.weld.reverse"));
    reverse_->setObjectName("weldReverse");
    form->addRow(reverse_);
    auto* form4 = form;
    reverseLeg_ = app_widgets::createExprField();
    reverseLeg_->setChecker(&model_.session(), expr::LENGTH);
    reverseLeg_->widget()->setObjectName("weldReverseLeg");
    reverseLegLabel_ = new QLabel(txt("ui.weld.reverseLeg"));
    form4->addRow(reverseLegLabel_, reverseLeg_->widget());
    reverseRemoveReinforcement_ = new QCheckBox(txt("ui.weld.removeReinforcement"));
    reverseRemoveReinforcement_->setObjectName("weldReverseRemoveReinforcement");
    reverseSmooth_ = new QCheckBox(txt("ui.weld.smoothTransition"));
    reverseSmooth_->setObjectName("weldReverseSmooth");
    form->addRow(reverseRemoveReinforcement_);
    form->addRow(reverseSmooth_);
    label_ = new QLabel;
    label_->setObjectName("weldLabel");
    label_->setWordWrap(true);
    form->addRow(txt("ui.common.designation"), label_);
    form->moveToSection(form->addSection("weldLine", txt("ui.panelSection.weldLine")),
                        {edgesLabel_->widget(), edgesLabel_->items()->widget(), allAround_, openLine_, intermittent_,
                         length_->widget(), pitch_->widget(), pattern_});
    form->moveToSection(form->addSection("weldExecution", txt("ui.panelSection.weldExecution")),
                        {process_, group_, side_, field_, removeReinforcement_, smooth_, roughness_, requirement_});
    form->moveToSection(form->addSection("weldReverse", txt("ui.panelSection.weldReverse")),
                        {reverse_, reverseLeg_->widget(), reverseRemoveReinforcement_, reverseSmooth_});
    form->moveToSection(form->addSection("weldSpots", txt("ui.panelSection.weldSpots")), {spotMode_, spotPitch_->widget(), spotPattern_});
    auto* facePoint = form->addSection("weldFacePoint", txt("ui.panelSection.weldFacePoint"));
    form->moveToSection(facePoint, {faceU_, faceV_});
    facePoint->setOpensWhenShown(true);
    bodyCol->addStretch(1);
    auto changedNow = [this] {
        sync();
        emit changed();
    };
    connect(standard_, &QComboBox::activated, this, [this, changedNow] {
        fillTypes();
        changedNow();
    });
    for (QComboBox* c : {type_, process_, side_, pattern_, roughness_, spotMode_, spotPattern_, group_}) connect(c, &QComboBox::activated, this, changedNow);
    connect(roughnessValue_, &QLineEdit::textEdited, this, changedNow);
    for (ExprField* e : {leg_, length_, pitch_, reverseLeg_, diameter_, spotPitch_}) connect(e->widget(), &QLineEdit::textEdited, this, changedNow);
    for (QCheckBox* c : {allAround_, openLine_, field_, removeReinforcement_, smooth_, intermittent_, reverse_, reverseRemoveReinforcement_, reverseSmooth_})
        connect(c, &QCheckBox::toggled, this, changedNow);
    connect(allAround_, &QCheckBox::toggled, this, [this](bool on) {
        if (on) openLine_->setChecked(false);
    });
    connect(openLine_, &QCheckBox::toggled, this, [this](bool on) {
        if (on) allAround_->setChecked(false);
    });
    connect(reverse_, &QCheckBox::toggled, this, [this](bool on) {
        if (on && reverseLeg_->widget()->text().trimmed().isEmpty()) reverseLeg_->widget()->setText(leg_->widget()->text());
    });
    head->onAccepted(this, [this] { accepted(); });
    head->onCancelled(this, [this] { cancelled(); });
    head->acceptOnEnter(this);
}

QString WeldPanel::tableText(const Json& text) const {
    return QString::fromStdString(api_library::of(model_.session()).libraryText(text.get<std::string>()));
}

void WeldPanel::fillStandards() {
    const QString keep = standard_->currentData().toString();
    const QSignalBlocker b(standard_);
    standard_->clear();
    for (const auto& s : api_sheet::SheetMetal::weldTypes()["standards"]) {
        QString name = QString::fromStdString(api_library::of(model_.session()).libraryStandardText(s["designation"].get<std::string>()));
        if (const std::string j = s.value("joining", std::string()); !j.empty()) name += QString::fromUtf8(" — ") + QString::fromUtf8(txt(("ui.weld.joining." + j).c_str()));
        standard_->addItem(name, QString::fromStdString(s["id"].get<std::string>()));
    }
    standard_->setCurrentIndex(std::max(0, standard_->findData(keep)));
}

void WeldPanel::retranslate() {
    fillStandards();
    fillTypes();
    label_->setText(labelText());
}

void WeldPanel::fillTypes() {
    const QString keepType = type_->currentData().toString(), keepProcess = process_->currentData().toString();
    const QSignalBlocker b1(type_), b2(process_);
    type_->clear();
    process_->clear();
    const Json* s = findStandard(standard_->currentData().toString().toStdString());
    if (!s) return;
    for (const auto& t : (*s)["types"]) {
        const QString code = QString::fromStdString(t["type"].get<std::string>());
        type_->addItem(code + QString::fromUtf8(" — ") + jointName(t["joint"].get<std::string>()) + ", " +
                           tableText(t["description"]),
                       code);
    }
    process_->addItem(QString::fromUtf8("—"), QString());
    for (const auto& p : (*s)["processes"]) {
        const QString code = QString::fromStdString(p["code"].get<std::string>());
        process_->addItem(code + QString::fromUtf8(" — ") + tableText(p["name"]), code);
    }
    type_->setCurrentIndex(std::max(0, type_->findData(keepType)));
    process_->setCurrentIndex(std::max(0, process_->findData(keepProcess)));
}

void WeldPanel::startFrame(const std::string& frame, int nodes) {
    start(std::nullopt, Json::object());
    frame_ = frame;
    frameNodes_.clear();
    frameNodeCount_ = nodes;
    sync();
}

void WeldPanel::toggleFrameNode(size_t node) {
    const auto it = std::find(frameNodes_.begin(), frameNodes_.end(), node);
    if (it != frameNodes_.end()) frameNodes_.erase(it);
    else frameNodes_.push_back(node);
    sync();
    emit changed();
}

void WeldPanel::start(const std::optional<std::string>& editing, const Json& weld) {
    editing_ = editing;
    form_->collapseSections();
    frame_.reset();
    frameNodes_.clear();
    faces_.clear();
    edges_.clear();
    points_.clear();
    facePoints_.clear();
    if (weld.contains("points"))
        for (const auto& e : weld["points"]) points_.push_back(e.get<std::string>());
    if (weld.contains("facePoints") && weld["facePoints"].is_array())
        for (const auto& e : weld["facePoints"]) facePoints_.push_back(e);
    if (weld.contains("faces"))
        for (const auto& e : weld["faces"]) faces_.push_back(e.get<std::string>());
    if (weld.contains("edges"))
        for (const auto& e : weld["edges"]) edges_.push_back(e.get<std::string>());
    {
        const QSignalBlocker b1(standard_), b2(type_), b3(process_), b4(side_), b5(pattern_);
        const QSignalBlocker c1(allAround_), c2(field_), c3(removeReinforcement_), c4(smooth_), c5(intermittent_);
        const QSignalBlocker r1(reverse_), r2(reverseRemoveReinforcement_), r3(reverseSmooth_), o1(openLine_);
        const std::string standard = weld.value("standard", std::string());
        fillStandards();
        standard_->setCurrentIndex(std::max(0, standard_->findData(QString::fromStdString(standard))));
        type_->clear();
        fillTypes();
        if (weld.contains("type")) {
            type_->setCurrentIndex(std::max(0, type_->findData(QString::fromStdString(weld["type"].get<std::string>()))));
        } else {
            const Json* s = findStandard(standard_->currentData().toString().toStdString());
            int idx = 0;
            if (s)
                for (size_t i = 0; i < (*s)["types"].size(); ++i)
                    if ((*s)["types"][i]["joint"] == "tee") {
                        idx = int(i);
                        break;
                    }
            type_->setCurrentIndex(idx);
        }
        process_->setCurrentIndex(std::max(0, process_->findData(QString::fromStdString(weld.value("process", std::string())))));
        leg_->widget()->setText(QString::fromStdString(weld.value("leg", std::string(editing ? "" : "5"))));
        diameter_->widget()->setText(QString::fromStdString(weld.value("diameter", std::string("5"))));
        const QSignalBlocker s1(spotMode_), s2(spotPattern_), s3(group_);
        const bool spacing = weld.contains("spacing") && weld["spacing"].is_object();
        spotMode_->setCurrentIndex(spacing ? 1 : 0);
        spotPitch_->widget()->setText(spacing ? QString::fromStdString(weld["spacing"].value("pitch", std::string("20"))) : QString("20"));
        spotPattern_->setCurrentIndex(spacing && weld["spacing"].value("pattern", std::string()) == "staggered" ? 1 : 0);
        group_->setCurrentIndex(weld.value("group", std::string()) == "Б" ? 1 : 0);
        side_->setCurrentIndex(weld.value("side", std::string()) == "back" ? 1 : 0);
        allAround_->setChecked(weld.value("allAround", false));
        requirement_->setText(weld.contains("requirement") ? QString::number(weld.value("requirement", 0)) : QString());
        openLine_->setChecked(weld.value("openLine", false));
        field_->setChecked(weld.value("field", false));
        removeReinforcement_->setChecked(weld.value("removeReinforcement", false));
        smooth_->setChecked(weld.value("smooth", false));
        const bool im = weld.contains("intermittent");
        intermittent_->setChecked(im);
        length_->widget()->setText(im ? QString::fromStdString(weld["intermittent"]["length"].get<std::string>()) : QString("50"));
        pitch_->widget()->setText(im ? QString::fromStdString(weld["intermittent"]["pitch"].get<std::string>()) : QString("100"));
        pattern_->setCurrentIndex(im && weld["intermittent"]["pattern"] == "staggered" ? 1 : 0);
        const Json rev = weld.contains("reverse") && weld["reverse"].is_object() ? weld["reverse"] : Json::object();
        reverse_->setChecked(!rev.empty());
        reverseLeg_->widget()->setText(QString::fromStdString(rev.value("leg", std::string())));
        reverseRemoveReinforcement_->setChecked(rev.value("removeReinforcement", false));
        reverseSmooth_->setChecked(rev.value("smooth", false));
        const Json rough = weld.contains("roughness") && weld["roughness"].is_object() ? weld["roughness"] : Json::object();
        const QSignalBlocker g1(roughness_);
        roughness_->setCurrentIndex(std::max(0, roughness_->findData(QString::fromStdString(rough.value("parameter", std::string())))));
        roughnessValue_->setText(rough.contains("value") && rough["value"].is_number()
                                     ? QString::fromStdString(pmi::formatNumber(rough["value"].get<double>(), pmi::ROUGHNESS_DECIMALS))
                                     : QString());
    }
    if (leg_->widget()->text().isEmpty() && !editing) leg_->widget()->setText("5");
    sync();
    form_->captureSectionDefaults(!editing.has_value());
    form_->endOpening();
}

void WeldPanel::toggleFace(const std::string& ref) {
    edges_.clear();
    auto it = std::find(faces_.begin(), faces_.end(), ref);
    if (it != faces_.end()) faces_.erase(it);
    else faces_.push_back(ref);
    sync();
    emit changed();
}

void WeldPanel::toggleEdge(const std::string& ref) {
    faces_.clear();
    auto it = std::find(edges_.begin(), edges_.end(), ref);
    if (it != edges_.end()) edges_.erase(it);
    else edges_.push_back(ref);
    sync();
    emit changed();
}

void WeldPanel::togglePoint(const std::string& ref) {
    auto it = std::find(points_.begin(), points_.end(), ref);
    if (it != points_.end()) points_.erase(it);
    else points_.push_back(ref);
    sync();
    emit changed();
}

void WeldPanel::addFacePoint(const std::string& face, double u, double v) {
    facePoints_.push_back(Json{{"face", face}, {"at", Json::array({u, v})}});
    sync();
    emit changed();
}

void WeldPanel::removeFacePoint(size_t i) {
    if (i >= facePoints_.size()) return;
    facePoints_.erase(facePoints_.begin() + std::ptrdiff_t(i));
    sync();
    emit changed();
}

void WeldPanel::setFacePointAt(size_t i, double u, double v) {
    if (i >= facePoints_.size()) return;
    facePoints_[i].erase("sketchPoint");
    facePoints_[i]["at"] = Json::array({u, v});
    sync();
    emit changed();
}

bool WeldPanel::spotType() const { return currentType() && currentType()->value("spot", false); }

bool WeldPanel::seamType() const { return currentType() && currentType()->value("seam", false); }

bool WeldPanel::spot() const { return spotType() && spotMode_->currentIndex() == 0; }

const Json* WeldPanel::currentType() const {
    return findType(standard_->currentData().toString().toStdString(), type_->currentData().toString().toStdString());
}

QString WeldPanel::prompt() const { return frame_ ? text("ui.weld.frameWaitNode") : text("ui.wait.weld"); }

QString WeldPanel::needed() const {
    if (frame_) return text("ui.weld.frameNeedsNode");
    return spot() ? text("ui.weld.pointsNeedVertex") : prompt();
}

QString WeldPanel::whyNotAccept() const { return text(spot() ? "ui.weld.needPoints" : "ui.weld.needFaces"); }

std::vector<PickTarget> WeldPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    if (frame_)
        for (size_t n : frameNodes_) out.push_back({PickTarget::Kind::SketchEntity, *frame_, "n" + std::to_string(n)});
    return out;
}

std::vector<std::string> WeldPanel::selectedRefs() const {
    if (frame_) return {};
    if (spot()) {
        std::vector<std::string> r = points_;
        for (const auto& p : facePoints_)
            if (p.contains("face") && std::find(r.begin(), r.end(), p["face"].get<std::string>()) == r.end()) r.push_back(p["face"].get<std::string>());
        return r;
    }
    std::vector<std::string> r = faces_;
    r.insert(r.end(), edges_.begin(), edges_.end());
    return r;
}

void WeldPanel::sync() {
    refreshAccept();
    auto items = [this](const std::vector<std::string>& refs) {
        std::vector<SelectionItem> out;
        for (const auto& r : refs) out.push_back({labeler_ ? labeler_(r) : QString::fromStdString(r), {}, r});
        return out;
    };
    facesLabel_->setSelection(items(faces_));
    edgesLabel_->setSelection(items(edges_));
    {
        std::vector<SelectionItem> spots = items(points_);
        for (const auto& p : facePoints_) {
            const std::string face = p.value("face", std::string());
            QString where;
            if (p.contains("at") && p["at"].size() == 2)
                where = QString::fromStdString(pmi::formatNumber(p["at"][0].get<double>(), pmi::WELD_DECIMALS)) + "; " +
                        QString::fromStdString(pmi::formatNumber(p["at"][1].get<double>(), pmi::WELD_DECIMALS));
            else if (p.contains("sketchPoint"))
                where = QString::fromStdString(p["sketchPoint"].value("sketch", std::string()) + ":" + p["sketchPoint"].value("entity", std::string()));
            spots.push_back({(labeler_ ? labeler_(face) : QString::fromStdString(face)) + " (" + where + ")", {}, face});
        }
        pointsLabel_->setSelection(spots);
    }
    if (frame_)
        nodesLabel_->setText(frameNodes_.empty()
                                 ? text("ui.weld.frameNodes", {{"count", QString::number(frameNodeCount_)}})
                                 : text("ui.weld.frameNodesPicked", {{"count", QString::number(int(frameNodes_.size()))}}));
    const bool spots = spot();
    facesLabel_->setFieldVisible(!frame_ && !spots);
    edgesLabel_->setFieldVisible(!frame_ && !spots);
    pointsLabel_->setFieldVisible(!frame_ && spots);
    const bool faceAt = !frame_ && spots && !facePoints_.empty() && facePoints_.back().contains("at");
    for (QWidget* w : std::initializer_list<QWidget*>{faceU_, faceV_, faceULabel_, faceVLabel_}) w->setVisible(faceAt);
    if (faceAt && facePoints_.back()["at"].size() == 2) {
        const QString u = QString::fromStdString(pmi::formatNumber(facePoints_.back()["at"][0].get<double>(), pmi::WELD_DECIMALS)),
                      v = QString::fromStdString(pmi::formatNumber(facePoints_.back()["at"][1].get<double>(), pmi::WELD_DECIMALS));
        if (!faceU_->hasFocus() && parseDecimal(faceU_->text()) != parseDecimal(u)) faceU_->setText(u);
        if (!faceV_->hasFocus() && parseDecimal(faceV_->text()) != parseDecimal(v)) faceV_->setText(v);
    }
    const bool spotT = spotType(), seamT = seamType(), spotLine = spotT && !spots;
    diameter_->widget()->setVisible(spotT || seamT);
    diameterLabel_->setVisible(spotT || seamT);
    diameterLabel_->setText(txt(seamT ? "ui.weld.seamWidth" : "ui.weld.diameter"));
    for (QCheckBox* c : {allAround_, openLine_}) c->setVisible(!spotT);
    intermittent_->setVisible(!spotT && !seamT);
    for (QWidget* w : std::initializer_list<QWidget*>{spotMode_, spotModeLabel_}) w->setVisible(spotT && !frame_);
    for (QWidget* w : std::initializer_list<QWidget*>{spotPitch_->widget(), spotPitchLabel_, spotPattern_, spotPatternLabel_}) w->setVisible(spotLine);
    const Json* sj = findStandard(standard_->currentData().toString().toStdString());
    const bool joining = sj && sj->contains("joining");
    requirement_->setVisible(joining);
    requirementLabel_->setVisible(joining);
    for (QCheckBox* c : {field_, removeReinforcement_, smooth_}) c->setVisible(!joining);
    if (joining) intermittent_->setVisible(false);
    const bool g15878 = standard_->currentData().toString() == "gost15878";
    group_->setVisible(g15878);
    groupLabel_->setVisible(g15878);
    nodesLabel_->setVisible(frame_.has_value());
    nodesCaption_->setVisible(frame_.has_value());
    auto refsTip = [](const std::vector<std::string>& refs) {
        QStringList out;
        for (const auto& r : refs) out << QString::fromStdString(r);
        return out.join("\n");
    };
    facesLabel_->widget()->setToolTip(refsTip(faces_));
    edgesLabel_->widget()->setToolTip(refsTip(edges_));
    pointsLabel_->widget()->setToolTip(refsTip(points_));
    const Json* t = currentType();
    const std::string leg = t ? (*t)["leg"].get<std::string>() : std::string("none");
    leg_->widget()->setVisible(leg != "none");
    legLabel_->setVisible(leg != "none");
    const Json* s = findStandard(standard_->currentData().toString().toStdString());
    const bool hasProcesses = s && !(*s)["processes"].empty();
    process_->setVisible(hasProcesses);
    processLabel_->setVisible(hasProcesses);
    const bool im = intermittent_->isChecked() && !spotT && !seamT;
    for (QWidget* w : std::initializer_list<QWidget*>{length_->widget(), pitch_->widget(), pattern_, lengthLabel_, pitchLabel_, patternLabel_}) w->setVisible(im);
    const bool twoSided = t && (*t)["sides"].get<int>() == 2;
    if (!twoSided && pattern_->currentIndex() != 0) {
        const QSignalBlocker b(pattern_);
        pattern_->setCurrentIndex(0);
    }
    pattern_->setEnabled(twoSided);
    if (!twoSided && reverse_->isChecked()) {
        const QSignalBlocker b(reverse_);
        reverse_->setChecked(false);
    }
    reverse_->setVisible(twoSided);
    const bool rev = twoSided && reverse_->isChecked();
    reverseLeg_->widget()->setVisible(rev && leg != "none");
    reverseLegLabel_->setVisible(rev && leg != "none");
    reverseRemoveReinforcement_->setVisible(rev);
    reverseSmooth_->setVisible(rev);
    label_->setText(labelText());
}

Json WeldPanel::definition() const {
    const auto d = model_.doc();
    Json w = Json::object();
    w["standard"] = standard_->currentData().toString().toStdString();
    w["type"] = type_->currentData().toString().toStdString();
    const Json* s = findStandard(w["standard"].get<std::string>());
    if (s && !(*s)["processes"].empty() && !process_->currentData().toString().isEmpty()) w["process"] = process_->currentData().toString().toStdString();
    const Json* t = currentType();
    const std::string legRule = t ? (*t)["leg"].get<std::string>() : std::string("none");
    const std::string leg = leg_->expression();
    if (legRule == "required" || (legRule == "optional" && !leg.empty())) w["leg"] = leg;
    const bool spots = t && t->value("spot", false);
    const bool single = spots && spotMode_->currentIndex() == 0, seam = t && t->value("seam", false);
    if (single) {
        if (!points_.empty() || facePoints_.empty()) w["points"] = points_;
        if (!facePoints_.empty()) w["facePoints"] = facePoints_;
        w["diameter"] = diameter_->expression();
    } else if (!faces_.empty() || edges_.empty()) {
        w["faces"] = Json::array();
        for (const auto& e : faces_) w["faces"].push_back(e);
    } else {
        w["edges"] = Json::array();
        for (const auto& e : edges_) w["edges"].push_back(e);
    }
    if (spots && !single) {
        w["diameter"] = diameter_->expression();
        w["spacing"] = Json{{"pitch", spotPitch_->expression()}, {"pattern", spotPattern_->currentData().toString().toStdString()}};
    }
    if (seam) w["diameter"] = diameter_->expression();
    if (w["standard"] == "gost15878" && group_->currentIndex() == 1) w["group"] = "Б";
    if (s && s->contains("joining")) {
        if (allAround_->isChecked()) w["allAround"] = true;
        if (openLine_->isChecked() && !allAround_->isChecked()) w["openLine"] = true;
        if (const int n = requirement_->text().toInt(); n > 0) w["requirement"] = n;
        return w;
    }
    if (side_->currentIndex() == 1) w["side"] = "back";
    if (allAround_->isChecked() && !spots) w["allAround"] = true;
    if (openLine_->isChecked() && !allAround_->isChecked() && !spots) w["openLine"] = true;
    if (field_->isChecked()) w["field"] = true;
    if (intermittent_->isChecked() && !spots && !seam)
        w["intermittent"] = Json{{"length", length_->expression()},
                                      {"pitch", pitch_->expression()},
                                      {"pattern", pattern_->currentData().toString().toStdString()}};
    if (removeReinforcement_->isChecked()) w["removeReinforcement"] = true;
    if (smooth_->isChecked()) w["smooth"] = true;
    if (const QString p = roughness_->currentData().toString(); !p.isEmpty()) {
        if (const auto v = parseDecimal(roughnessValue_->text()); v && *v > 0)
            w["roughness"] = Json{{"parameter", p.toStdString()}, {"value", *v}};
    }
    const bool twoSided = t && (*t)["sides"].get<int>() == 2;
    if (twoSided && reverse_->isChecked()) {
        Json r = Json::object();
        const std::string rl = reverseLeg_->expression();
        if (legRule != "none" && !rl.empty()) r["leg"] = rl;
        if (reverseRemoveReinforcement_->isChecked()) r["removeReinforcement"] = true;
        if (reverseSmooth_->isChecked()) r["smooth"] = true;
        if (!r.empty()) w["reverse"] = r;
    }
    return w;
}

QString WeldPanel::labelText() const {
    const Json w = definition();
    pmi::WeldTexts texts;
    if (w.contains("leg")) texts.leg = leg_->widget()->text().trimmed().toStdString();
    if (w.contains("intermittent")) {
        texts.length = length_->widget()->text().trimmed().toStdString();
        texts.pitch = pitch_->widget()->text().trimmed().toStdString();
    }
    if (w.contains("reverse") && w["reverse"].contains("leg")) texts.reverseLeg = reverseLeg_->widget()->text().trimmed().toStdString();
    if (w.contains("diameter")) texts.diameter = diameter_->widget()->text().trimmed().toStdString();
    if (w.contains("spacing")) texts.pitch = spotPitch_->widget()->text().trimmed().toStdString();
    QString line = QString::fromStdString(pmi::weldLineText(w, texts));
    for (const auto& st : api_sheet::SheetMetal::weldTypes()["standards"]) {
        const std::string d = st.value("designation", std::string());
        if (d.empty()) continue;
        line.replace(QString::fromStdString(d), QString::fromStdString(api_library::of(model_.session()).libraryStandardText(d)));
    }
    return line;
}

}
