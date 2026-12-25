// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel.h"
#include "app_features/widgets.h"
#include "app_widgets/decimal_input.h"
#include "app_widgets/choice_box.h"
#include "app_widgets/flip_button.h"

#include "app_features/panel_model.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "api_library/catalogs.h"
#include "api_geometry/geometry.h"
#include "drive/belt.h"
#include "api_variables/variables.h"
#include "api_features/features.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "gear/involute.h"

#include <QHBoxLayout>

#include <algorithm>
#include <cmath>

namespace construe::app {

namespace {
QString mm(double v) { return formatNumber(v); }
constexpr double DEG = 180 / 3.14159265358979323846;
}

GearPanel::GearPanel(PanelModel& model, QWidget* parent, bool pulley)
    : FeaturePanel(model, txt(pulley ? "ui.common.pulleyGrooves" : "ui.common.gearRim"), parent, Profiles::Hidden), pulley_(pulley) {
    setObjectName(pulley ? "pulleyPanel" : "gearPanel");
    faceLabel_ = addSelectionField("gearFace", txt("ui.common.face"), txt("ui.feature.selectACylindricalFace"), [this](int) {
        face_.clear();
        diameter_.reset();
    });
    faceLabel_->setRequired(true);
    bindParam(faceLabel_->widget(), {"face"});
    faceItems_ = faceLabel_->items();
    kind_ = new QComboBox;
    kind_->setObjectName("gearKind");
    kind_->addItem(txt("ui.feature.gearKindRim"), "gear");
    kind_->addItem(txt("ui.feature.gearKindSpline"), "spline");
    kind_->addItem(txt("ui.feature.gearKindRack"), "rack");
    kind_->addItem(txt("ui.feature.gearKindBevel"), "bevel");
    kind_->addItem(txt("ui.feature.gearKindWorm"), "worm");
    kind_->addItem(txt("ui.feature.gearKindWormWheel"), "wormWheel");
    kind_->addItem(txt("ui.feature.gearKindSprocket"), "sprocket");
    form_->addRow(txt("ui.feature.gearKind"), kind_);
    chain_ = new QComboBox;
    chain_->setObjectName("sprocketChain");
    plain_ = new QCheckBox(txt("ui.feature.sprocketPlain"));
    plain_->setObjectName("sprocketPlain");
    {
        chainRowWidget_ = new QWidget;
        auto* r = new QHBoxLayout(chainRowWidget_);
        r->setContentsMargins(0, 0, 0, 0);
        r->addWidget(chain_, 1);
        r->addWidget(plain_);
        form_->addRow(txt("ui.feature.sprocketChain"), chainRowWidget_);
    }
    connect(chain_, &QComboBox::currentIndexChanged, this, &GearPanel::changed);
    connect(plain_, &QCheckBox::toggled, this, &GearPanel::changed);
    pulleyKind_ = new QComboBox;
    pulleyKind_->setObjectName("pulleyKind");
    pulleyKind_->addItem(txt("ui.feature.pulleyKindVBelt"), "vBelt");
    pulleyKind_->addItem(txt("ui.feature.pulleyKindFlat"), "flat");
    form_->addRow(txt("ui.feature.pulleyKind"), pulleyKind_);
    section_ = new QComboBox;
    section_->setObjectName("pulleySection");
    for (const auto& s : drive::vBeltSections()) section_->addItem(QString::fromStdString(s.name), QString::fromStdString(s.name));
    form_->addRow(txt("ui.feature.pulleySection"), section_);
    for (QComboBox* b : {pulleyKind_, section_})
        connect(b, &QComboBox::currentIndexChanged, this, [this] {
            updateKind();
            changed();
        });
    connect(kind_, &QComboBox::currentIndexChanged, this, [this] {
        updateKind();
        if (!editing_) suggestTeeth();
        changed();
    });
    {
        auto* row = new ChoiceBox({{"add", txt("ui.feature.add2"), "gearOpAdd", txt("ui.feature.teethGrowFromTheFace")},
                                   {"cut", txt("ui.feature.cut"), "gearOpCut", txt("ui.feature.toothSpacesAreCutInto")}});
        row->setObjectName("gearOp");
        op_ = row;
        op_->setCurrent("cut");
        form_->addRow(txt("ui.feature.operation"), row);
        connect(row, &ChoiceBox::chosen, this, [this] {
            if (!editing_) suggestTeeth();
            changed();
        });
    }
    auto field = [this](const char* name, expr::Dim dim, const char* param, bool plain = false) {
        auto* e = plain ? newPlainDimensionField(param, dim) : *param ? newDimensionField(param, dim) : newNumberField(dim);
        e->widget()->setObjectName(name);
        connect(e->widget(), &QLineEdit::textEdited, this, &GearPanel::changed);
        return e;
    };
    module_ = field("gearModule", expr::LENGTH, "module", true);
    pitchKind_ = new QComboBox;
    pitchKind_->setObjectName("gearPitchKind");
    pitchKind_->addItem(txt("ui.feature.gearByModule"), "m");
    pitchKind_->addItem(txt("ui.feature.gearByDiametralPitch"), "P");
    pitchKind_->setToolTip(txt("ui.feature.gearDiametralPitchTip"));
    dp_ = field("gearDiametralPitch", expr::DIMLESS, "", true);
    moduleRow_ = new QWidget;
    auto* mrow = new QHBoxLayout(moduleRow_);
    mrow->setContentsMargins(0, 0, 0, 0);
    mrow->addWidget(pitchKind_);
    mrow->addWidget(dimRow(module_->widget()), 1);
    mrow->addWidget(dimRow(dp_->widget()), 1);
    dimRow(dp_->widget())->hide();
    form_->addRow(txt("ui.feature.module"), moduleRow_);
    connect(pitchKind_, &QComboBox::currentIndexChanged, this, [this] {
        setPitchKind(byDiametralPitch());
        changed();
    });
    edgeLabel_ = addSelectionField("gearEdge", txt("ui.feature.gearRackEdge"), txt("ui.feature.selectAStraightEdge"), [this](int) {
        edge_.clear();
        changed();
    });
    bindParam(edgeLabel_->widget(), {"edge"});
    pulleyDiameter_ = field("pulleyDiameter", expr::LENGTH, "diameter", true);
    form_->addRow(txt("ui.feature.pulleyDiameter"), dimRow(pulleyDiameter_->widget()));
    grooves_ = field("pulleyGrooves", expr::DIMLESS, "");
    bindParam(grooves_->widget(), {"grooves"});
    form_->addRow(txt("ui.feature.pulleyGrooves"), grooves_->widget());
    beltWidth_ = field("pulleyBeltWidth", expr::LENGTH, "beltWidth", true);
    form_->addRow(txt("ui.feature.pulleyBeltWidth"), dimRow(beltWidth_->widget()));
    teeth_ = field("gearTeeth", expr::DIMLESS, "");
    bindParam(teeth_->widget(), {"teeth"});
    form_->addRow(txt("ui.feature.numberOfTeeth"), teeth_->widget());
    splineTeeth_ = new QComboBox;
    splineTeeth_->setObjectName("gearSplineTeeth");
    form_->addRow(txt("ui.feature.gearSplineTeeth"), splineTeeth_);
    connect(splineTeeth_, &QComboBox::activated, this, [this](int i) {
        const QVariant z = splineTeeth_->itemData(i);
        if (!z.isValid()) return;
        teeth_->widget()->setText(QString::number(z.toInt()));
        teethTyped_ = true;
        changed();
    });
    helix_ = field("gearHelix", expr::ANGLE, "helix");
    hand_ = new QComboBox;
    hand_->setObjectName("gearHand");
    hand_->addItem(txt("ui.feature.gearHandRight"), "right");
    hand_->addItem(txt("ui.feature.gearHandLeft"), "left");
    {
        auto* hrow = new QHBoxLayout;
        hrow->addWidget(dimRow(helix_->widget()), 1);
        hrow->addWidget(hand_);
        form_->addRow(txt("ui.feature.gearHelix"), hrow);
    }
    connect(hand_, &QComboBox::currentIndexChanged, this, &GearPanel::changed);
    shift_ = field("gearShift", expr::DIMLESS, "");
    bindParam(shift_->widget(), {"shift"});
    shiftRow_ = shift_->widget();
    form_->addRow(txt("ui.feature.profileShift"), shift_->widget());
    shaftAngle_ = field("gearShaftAngle", expr::ANGLE, "shaftAngle", true);
    bevelRow_ = dimRow(shaftAngle_->widget());
    form_->addRow(txt("ui.feature.gearShaftAngle"), bevelRow_);
    wormQ_ = new QComboBox;
    wormQ_->setObjectName("gearDiameterFactor");
    for (const char* q : {"8", "10", "12.5", "16", "20", "25", "7.1", "9", "11.2", "14", "18", "22.4"}) wormQ_->addItem(formatNumber(std::stod(q)), q);
    wormStarts_ = new QComboBox;
    wormStarts_->setObjectName("gearStarts");
    for (const char* z : {"1", "2", "4"}) wormStarts_->addItem(z, z);
    wormType_ = new QComboBox;
    wormType_->setObjectName("gearWormType");
    wormType_->addItem(txt("ui.feature.gearWormZA"), "ZA");
    wormType_->addItem(txt("ui.feature.gearWormZI"), "ZI");
    {
        wormRow_ = new QWidget;
        auto* r = new QHBoxLayout(wormRow_);
        r->setContentsMargins(0, 0, 0, 0);
        r->addWidget(new QLabel(txt("ui.feature.gearDiameterFactor")));
        r->addWidget(wormQ_, 1);
        r->addWidget(new QLabel(txt("ui.feature.gearStarts")));
        r->addWidget(wormStarts_);
        r->addWidget(wormType_);
        form_->addRow(wormRow_);
    }
    for (QComboBox* b : {wormQ_, wormStarts_, wormType_}) connect(b, &QComboBox::currentIndexChanged, this, &GearPanel::changed);
    splineD_ = field("gearSplineDiameter", expr::LENGTH, "spline.diameter", true);
    splineFlankFit_ = new QComboBox;
    splineFlankFit_->setObjectName("gearSplineFlankFit");
    splineDiameterFit_ = new QComboBox;
    splineDiameterFit_->setObjectName("gearSplineDiameterFit");
    {
        splineRow_ = new QWidget;
        auto* r = new QHBoxLayout(splineRow_);
        r->setContentsMargins(0, 0, 0, 0);
        r->addWidget(dimRow(splineD_->widget()), 1);
        r->addWidget(new QLabel(txt("ui.feature.gearSplineFit")));
        r->addWidget(splineFlankFit_);
        r->addWidget(splineDiameterFit_);
    }
    form_->addRow(txt("ui.feature.gearNominalDiameter"), splineRow_);
    for (QComboBox* b : {splineFlankFit_, splineDiameterFit_}) connect(b, &QComboBox::currentIndexChanged, this, &GearPanel::changed);
    connect(splineD_->widget(), &QLineEdit::textEdited, this, [this] { splineTyped_ = true; });
    centering_ = new ChoiceBox({{"flank", txt("ui.feature.gearCenteringFlank"), "gearCenteringFlank"},
                                {"diameter", txt("ui.feature.gearCenteringDiameter"), "gearCenteringDiameter"},
                                {"inner", txt("ui.feature.gearCenteringInner"), "gearCenteringInner"}});
    centering_->setObjectName("gearCentering");
    form_->addRow(txt("ui.feature.gearCentering"), centering_);
    root_ = new ChoiceBox({{"flat", txt("ui.feature.gearRootFlat"), "gearRootFlat"}, {"round", txt("ui.feature.gearRootRound"), "gearRootRound"}});
    root_->setObjectName("gearRoot");
    form_->addRow(txt("ui.feature.gearRoot"), root_);
    for (ChoiceBox* r : {centering_, root_})
        connect(r, &ChoiceBox::chosen, this, [this] {
            if (centering_->current() == "inner" && root_->current() == "round") root_->setCurrent("flat");
            if (!editing_) suggestTeeth();
            updateSplineLists();
            changed();
        });
    rack_ = new QComboBox;
    rack_->setObjectName("gearRack");
    for (const char* t : {"A", "B", "C", "D", "1", "2", "3", "4"}) rack_->addItem(txt((std::string("ui.feature.gearRack") + t).c_str()), t);
    form_->addRow(txt("ui.feature.gearRack"), rack_);
    mainFlank_ = new QComboBox;
    mainFlank_->setObjectName("gearMainFlank");
    mainFlank_->addItem(txt("ui.feature.gearMainFlankRight"), "right");
    mainFlank_->addItem(txt("ui.feature.gearMainFlankLeft"), "left");
    form_->addRow(txt("ui.feature.gearMainFlank"), mainFlank_);
    connect(mainFlank_, &QComboBox::currentIndexChanged, this, &GearPanel::changed);
    connect(rack_, &QComboBox::currentIndexChanged, this, [this] {
        if (!editing_ && !teethTyped_) suggestTeeth();
        updateKind();
        changed();
    });
    connect(teeth_->widget(), &QLineEdit::textEdited, this, [this] { teethTyped_ = true; });
    for (ExprField* f : {module_, dp_, shift_, splineD_})
        connect(f->widget(), &QLineEdit::textEdited, this, [this] {
            if (!editing_ && (!teethTyped_ || (kind() == "spline" && !splineTyped_))) {
                suggestTeeth();
                changed();
            }
        });
    full_ = new QCheckBox(txt("ui.feature.fullLength"));
    full_->setObjectName("gearFull");
    form_->addRow(full_);
    width_ = field("gearWidth", expr::LENGTH, "width");
    reverse_ = new FlipButton("gearReverse", txt("ui.feature.fromTheOtherEndOf"));
    auto* wrow = new QHBoxLayout;
    widthRow_ = wrow;
    wrow->addWidget(dimRow(width_->widget()), 1);
    wrow->addWidget(reverse_);
    form_->addRow(txt("ui.feature.width"), wrow);
    widthRowLabel_ = form_->labelForField(wrow);
    sector_ = new QCheckBox(txt("ui.feature.sector"));
    sector_->setObjectName("gearSector");
    form_->addRow(sector_);
    sectorStart_ = field("gearSectorStart", expr::ANGLE, "sector.start");
    sectorAngle_ = field("gearSectorAngle", expr::ANGLE, "sector.angle");
    auto* srow = new QHBoxLayout;
    srow->addWidget(new QLabel(txt("ui.feature.from")));
    srow->addWidget(dimRow(sectorStart_->widget()), 1);
    srow->addWidget(new QLabel(txt("ui.feature.angle")));
    srow->addWidget(dimRow(sectorAngle_->widget()), 1);
    form_->addRow(txt("ui.feature.sector"), srow);
    sectorAnglesRow_ = form_->labelForField(srow);
    sectorKind_ = new ChoiceBox({{"angles", txt("ui.feature.sectorAngles"), "gearSectorKind_angles"},
                                 {"faces", txt("ui.feature.sectorFaces"), "gearSectorKind_faces"}});
    sectorKind_->setObjectName("gearSectorKind");
    form_->addRow(QString(), sectorKind_);
    sectorFacesField_ = addSelectionField("gearSectorFaces", txt("ui.feature.sectorFaces"), txt("ui.feature.selectTwoPlanarFaces"), [this](int i) {
        if (i < int(sectorFaces_.size())) sectorFaces_.erase(sectorFaces_.begin() + i);
    });
    sectorFacesField_->setManyFormat(txt("ui.common.facesN"));
    bindParam(sectorFacesField_->widget(), {"sector.faces"});
    gearFields_.add(faceLabel_);
    gearFields_.add(sectorFacesField_);
    connect(sectorKind_, &ChoiceBox::chosen, this, [this](const QString& k) {
        if (k == "faces") gearFields_.setActive(sectorFacesField_);
        else gearFields_.setActive(faceLabel_);
        changed();
    });
    mate_ = new QCheckBox(txt("ui.feature.gearMate"));
    mate_->setObjectName("gearMate");
    form_->addRow(mate_);
    mateTeeth_ = field("gearMateTeeth", expr::DIMLESS, "");
    mateShift_ = field("gearMateShift", expr::DIMLESS, "");
    bindParam(mateTeeth_->widget(), {"mate.teeth"});
    bindParam(mateShift_->widget(), {"mate.shift"});
    mateInternal_ = new QCheckBox(txt("ui.feature.gearMateInternal"));
    mateInternal_->setObjectName("gearMateInternal");
    {
        mateRow_ = new QWidget;
        auto* r = new QHBoxLayout(mateRow_);
        r->setContentsMargins(0, 0, 0, 0);
        r->addWidget(new QLabel(txt("ui.feature.gearMateTeeth")));
        r->addWidget(mateTeeth_->widget(), 1);
        mateShiftLabel_ = new QLabel(txt("ui.feature.gearMateShift"));
        r->addWidget(mateShiftLabel_);
        r->addWidget(mateShift_->widget(), 1);
        r->addWidget(mateInternal_);
        form_->addRow(mateRow_);
    }
    relief_ = new QCheckBox(txt("ui.feature.gearRelief"));
    relief_->setObjectName("gearRelief");
    form_->addRow(relief_);
    reliefDepth_ = field("gearReliefDepth", expr::LENGTH, "relief.depth", true);
    reliefHeight_ = field("gearReliefHeight", expr::LENGTH, "relief.height", true);
    reliefParabolic_ = new QCheckBox(txt("ui.feature.gearReliefParabolic"));
    reliefParabolic_->setObjectName("gearReliefParabolic");
    {
        reliefRow_ = new QWidget;
        auto* r = new QHBoxLayout(reliefRow_);
        r->setContentsMargins(0, 0, 0, 0);
        r->addWidget(new QLabel(txt("ui.feature.gearReliefDepth")));
        r->addWidget(dimRow(reliefDepth_->widget()), 1);
        r->addWidget(new QLabel(txt("ui.feature.gearReliefHeight")));
        r->addWidget(dimRow(reliefHeight_->widget()), 1);
        r->addWidget(reliefParabolic_);
        form_->addRow(reliefRow_);
    }
    rootRelief_ = new QCheckBox(txt("ui.feature.gearRootRelief"));
    rootRelief_->setObjectName("gearRootRelief");
    form_->addRow(rootRelief_);
    rootReliefDepth_ = field("gearRootReliefDepth", expr::LENGTH, "rootRelief.depth", true);
    rootReliefHeight_ = field("gearRootReliefHeight", expr::LENGTH, "rootRelief.height", true);
    rootReliefParabolic_ = new QCheckBox(txt("ui.feature.gearReliefParabolic"));
    rootReliefParabolic_->setObjectName("gearRootReliefParabolic");
    {
        rootReliefRow_ = new QWidget;
        auto* r = new QHBoxLayout(rootReliefRow_);
        r->setContentsMargins(0, 0, 0, 0);
        r->addWidget(new QLabel(txt("ui.feature.gearReliefDepth")));
        r->addWidget(dimRow(rootReliefDepth_->widget()), 1);
        r->addWidget(new QLabel(txt("ui.feature.gearReliefHeight")));
        r->addWidget(dimRow(rootReliefHeight_->widget()), 1);
        r->addWidget(rootReliefParabolic_);
        form_->addRow(rootReliefRow_);
    }
    for (QCheckBox* b : {mate_, mateInternal_, relief_, reliefParabolic_, rootRelief_, rootReliefParabolic_})
        connect(b, &QCheckBox::toggled, this, [this] {
            updateKind();
            changed();
        });
    accuracy_ = new QLineEdit;
    accuracy_->setObjectName("gearAccuracy");
    markNotDimension(accuracy_);
    connect(accuracy_, &QLineEdit::textEdited, this, &GearPanel::changed);
    accuracy_->setPlaceholderText("7-C");
    form_->addRow(txt("ui.feature.accuracyGrade"), accuracy_);
    info_ = new QLabel;
    info_->setObjectName("gearInfo");
    info_->setWordWrap(true);
    info_->setStyleSheet("color: gray;");
    form_->addRow(info_);
    connect(full_, &QCheckBox::toggled, this, &GearPanel::changed);
    connect(sector_, &QCheckBox::toggled, this, &GearPanel::changed);
    connect(reverse_, &QToolButton::toggled, this, &GearPanel::changed);
    addSectionOf("gearTooth", "ui.panelSection.toothProfile",
                 {helix_->widget(), shift_->widget(), splineRow_, centering_, root_, rack_, mainFlank_});
    addSectionOf("gearLength", "ui.panelSection.rimLength",
                 {full_, reverse_, sector_, sectorAnglesRow_, sectorKind_, sectorFacesField_->widget(),
                  sectorFacesField_->items()->widget()});
    addSectionOf("gearMate", "ui.panelSection.matingGear", {mate_, mateRow_});
    addSectionOf("gearModification", "ui.panelSection.modificationAccuracy", {relief_, reliefRow_, rootRelief_, rootReliefRow_, accuracy_});
}

void GearPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    face_.clear();
    edge_.clear();
    diameter_.reset();
    keptSector_.reset();
    helix_->widget()->setText("0");
    hand_->setCurrentIndex(0);
    sectorFaces_.clear();
    sectorKind_->setCurrent("angles");
    gearFields_.setActive(faceLabel_);
    op_->setCurrent("cut");
    teethTyped_ = false;
    module_->widget()->setText("2");
    {
        const QSignalBlocker b(pitchKind_);
        pitchKind_->setCurrentIndex(inchDocument() ? 1 : 0);
        dp_->widget()->setText("12");
        dimRow(module_->widget())->setVisible(!inchDocument());
        dimRow(dp_->widget())->setVisible(inchDocument());
    }
    teeth_->widget()->setText("20");
    shift_->widget()->setText("0");
    full_->setChecked(true);
    width_->widget()->setText(plainNumber(10 / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    reverse_->setChecked(false);
    sector_->setChecked(false);
    sectorStart_->widget()->setText("0");
    sectorAngle_->widget()->setText("90");
    accuracy_->clear();
    {
        const QSignalBlocker b1(kind_), b2(rack_);
        kind_->setCurrentIndex(0);
        rack_->setCurrentIndex(0);
    }
    splineTyped_ = false;
    splineD_->widget()->setText("20");
    centering_->setCurrent("flank");
    root_->setCurrent("flat");
    mate_->setChecked(false);
    mateTeeth_->widget()->setText("40");
    mateShift_->widget()->setText("0");
    mateInternal_->setChecked(false);
    shaftAngle_->widget()->setText("90");
    wormQ_->setCurrentIndex(1);
    wormStarts_->setCurrentIndex(0);
    wormType_->setCurrentIndex(0);
    relief_->setChecked(false);
    reliefDepth_->widget()->setText("0.04");
    reliefHeight_->widget()->setText("0.8");
    reliefParabolic_->setChecked(false);
    rootRelief_->setChecked(false);
    rootReliefDepth_->widget()->setText("0.02");
    rootReliefHeight_->widget()->setText("1");
    rootReliefParabolic_->setChecked(false);
    mainFlank_->setCurrentIndex(0);
    updateSplineLists();
    splineFlankFit_->setCurrentIndex(0);
    splineDiameterFit_->setCurrentIndex(0);
    loadChains();
    {
        const QSignalBlocker b1(chain_), b2(pulleyKind_), b3(section_);
        chain_->setCurrentIndex(std::max(0, chain_->findData("ПР-12,7-18,2")));
        pulleyKind_->setCurrentIndex(0);
        section_->setCurrentIndex(std::max(0, section_->findData("A")));
    }
    plain_->setChecked(false);
    pulleyDiameter_->widget()->setText("125");
    grooves_->widget()->setText("1");
    beltWidth_->widget()->setText("50");
    if (pulley_) title_->setText(baseTitle_);
    updateKind();
    changed();
}

void GearPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (f && (f->type() == doc::FeatureType::Sprocket || f->type() == doc::FeatureType::PulleyGroove)) return startEditDrive(*f);
    if (!f || f->type() != doc::FeatureType::Gear) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    face_ = def["face"];
    edge_ = def.value("edge", std::string());
    if (def.contains("helix")) helix_->widget()->setText(displayExpr(def["helix"].get<std::string>(), d->angleUnit()));
    hand_->setCurrentIndex(def.value("hand", std::string("right")) == "left" ? 1 : 0);
    op_->setCurrent(def.value("operation", std::string("cut")) == "add" ? "add" : "cut");
    if (auto r = api_features::of(model_.session()).threadFit(face_, selectionState()); r && !r->taper) diameter_ = r->diameter, internal_ = r->internal;
    if (const auto P = gear::diametralPitchOf(def["module"].get<std::string>())) {
        const QSignalBlocker b(pitchKind_);
        pitchKind_->setCurrentIndex(1);
        dp_->widget()->setText(displayExpr(*P, d->lengthUnit()));
        dimRow(module_->widget())->hide();
        dimRow(dp_->widget())->show();
    } else {
        const QSignalBlocker b(pitchKind_);
        pitchKind_->setCurrentIndex(0);
        module_->widget()->setText(displayExpr(def["module"].get<std::string>(), d->lengthUnit()));
        dimRow(module_->widget())->show();
        dimRow(dp_->widget())->hide();
    }
    teeth_->widget()->setText(QString::fromStdString(def.value("teeth", std::string("20"))));
    shift_->widget()->setText(QString::fromStdString(def.value("shift", std::string("0"))));
    full_->setChecked(!def.contains("width"));
    if (def.contains("width")) width_->widget()->setText(displayExpr(def["width"].get<std::string>(), d->lengthUnit()));
    reverse_->setChecked(def.value("reverse", false));
    if (def.contains("sector")) {
        if (def["sector"].contains("faces")) {
            sector_->setChecked(true);
            sectorKind_->setCurrent("faces");
            for (const auto& x : def["sector"]["faces"]) sectorFaces_.push_back(x);
        } else {
            sector_->setChecked(true);
            sectorStart_->widget()->setText(displayExpr(def["sector"]["start"].get<std::string>(), d->angleUnit()));
            sectorAngle_->widget()->setText(displayExpr(def["sector"]["angle"].get<std::string>(), d->angleUnit()));
        }
    }
    accuracy_->setText(QString::fromStdString(def.value("accuracy", std::string())));
    {
        const QSignalBlocker b1(kind_), b2(rack_);
        const std::string form = def.value("form", std::string());
        kind_->setCurrentIndex(kind_->findData(def.contains("spline") ? QString("spline") : form.empty() ? QString("gear") : QString::fromStdString(form)));
        rack_->setCurrentIndex(std::max(0, rack_->findData(QString::fromStdString(def.value("rack", std::string("A"))))));
    }
    if (def.contains("spline")) {
        const Json& sp = def["spline"];
        splineD_->widget()->setText(displayExpr(sp["diameter"].get<std::string>(), d->lengthUnit()));
        centering_->setCurrent(QString::fromStdString(sp.value("centering", std::string("flank"))));
        root_->setCurrent(QString::fromStdString(sp.value("root", std::string("flat"))));
        updateSplineLists();
        if (sp.contains("fit")) {
            auto pick = [](QComboBox* b, const std::string& v) { b->setCurrentIndex(std::max(0, b->findData(QString::fromStdString(v)))); };
            pick(splineFlankFit_, sp["fit"].value("flank", std::string()));
            pick(splineDiameterFit_, sp["fit"].value("diameter", std::string()));
        }
    }
    mainFlank_->setCurrentIndex(def.value("mainFlank", std::string("right")) == "left" ? 1 : 0);
    if (def.contains("rootRelief")) {
        const Json& rd = def["rootRelief"];
        rootRelief_->setChecked(true);
        rootReliefDepth_->widget()->setText(displayExpr(rd["depth"].get<std::string>(), d->lengthUnit()));
        rootReliefHeight_->widget()->setText(displayExpr(rd["height"].get<std::string>(), d->lengthUnit()));
        rootReliefParabolic_->setChecked(rd.value("shape", std::string("linear")) == "parabolic");
    }
    if (def.contains("mate")) {
        const Json& md = def["mate"];
        mate_->setChecked(true);
        mateTeeth_->widget()->setText(QString::fromStdString(md["teeth"].get<std::string>()));
        mateShift_->widget()->setText(QString::fromStdString(md.value("shift", std::string("0"))));
        mateInternal_->setChecked(md.value("internal", false));
    }
    if (def.contains("shaftAngle")) shaftAngle_->widget()->setText(displayExpr(def["shaftAngle"].get<std::string>(), d->angleUnit()));
    if (def.contains("diameterFactor")) wormQ_->setCurrentIndex(std::max(0, wormQ_->findData(QString::fromStdString(def["diameterFactor"].get<std::string>()))));
    if (def.contains("starts")) wormStarts_->setCurrentIndex(std::max(0, wormStarts_->findData(QString::fromStdString(def["starts"].get<std::string>()))));
    wormType_->setCurrentIndex(def.value("wormType", std::string("ZA")) == "ZI" ? 1 : 0);
    if (bevelOrWorm()) mate_->setChecked(false);
    if (def.contains("relief")) {
        const Json& rd = def["relief"];
        relief_->setChecked(true);
        reliefDepth_->widget()->setText(displayExpr(rd["depth"].get<std::string>(), d->lengthUnit()));
        reliefHeight_->widget()->setText(displayExpr(rd["height"].get<std::string>(), d->lengthUnit()));
        reliefParabolic_->setChecked(rd.value("shape", std::string("linear")) == "parabolic");
    }
    updateKind();
    changed();
}

bool GearPanel::pick(const PickTarget& t) {
    if (kind() == "rack" && t.kind == PickTarget::Kind::Edge) {
        edge_ = t.name;
        changed();
        return true;
    }
    if (t.kind != PickTarget::Kind::Face) return false;
    if (kind() == "rack" || kind() == "bevel") {
        face_ = t.name;
        changed();
        return true;
    }
    if (gearFields_.active() == sectorFacesField_ && sector_->isChecked() && sectorKind_->current() == "faces") {
        if (auto it = std::find(sectorFaces_.begin(), sectorFaces_.end(), t.name); it != sectorFaces_.end()) sectorFaces_.erase(it);
        else if (sectorFaces_.size() < 2) sectorFaces_.push_back(t.name);
        else sectorFaces_.back() = t.name;
        changed();
        return true;
    }
    setFace(t.name);
    return true;
}

std::vector<PickTarget> GearPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    if (!face_.empty()) out.push_back({PickTarget::Kind::Face, {}, face_});
    if (!edge_.empty() && kind() == "rack") out.push_back({PickTarget::Kind::Edge, {}, edge_});
    for (const auto& fc : sectorFaces_) out.push_back({PickTarget::Kind::Face, {}, fc});
    return out;
}

void GearPanel::setFace(const std::string& name) {
    face_ = name;
    diameter_.reset();
    teethTyped_ = false;
    splineTyped_ = false;
    if (auto r = api_features::of(model_.session()).threadFit(face_, selectionState()); r && !r->taper) {
        diameter_ = r->diameter;
        internal_ = r->internal;
        if (!editing_) suggestTeeth();
    }
    changed();
}

long GearPanel::suggestedTeeth(double D, double m, double x, bool internal, bool add, double ha, double c) {
    const double tol = regen::GEAR_DIAMETER_TOL / m, h = 2 * (ha + c);
    long z = 0;
    if (add) z = internal ? long(std::floor(D / m - h - 2 * x + tol)) : long(std::ceil(D / m + h - 2 * x - tol));
    else z = internal ? long(std::ceil(D / m + 2 * (ha - x) - tol)) : long(std::floor(D / m - 2 * (ha + x) + tol));
    z = std::max<long>(z, internal ? gear::GEAR_MIN_TEETH_INTERNAL : gear::GEAR_MIN_TEETH);
    if (add && internal && std::abs(ha - 1) < 1e-12 && std::abs(c - 0.25) < 1e-12) {
        auto df = [&](long n) -> std::optional<double> {
            if (n < gear::GEAR_MIN_TEETH_INTERNAL || n > gear::GEAR_MAX_TEETH) return std::nullopt;
            auto g = gear::geometry({m, int(n), x, true});
            return g ? std::optional<double>(g->df) : std::nullopt;
        };
        const double t = regen::GEAR_DIAMETER_TOL;
        for (auto v = df(z + 1); v && *v <= D + t; v = df(z + 1)) ++z;
        for (auto v = df(z); v && *v > D + t && z > gear::GEAR_MIN_TEETH_INTERNAL; v = df(z)) --z;
    }
    return z;
}

double GearPanel::suggestedSplineDiameter(double D, double m, bool internal, bool add, bool diameterCentring, bool roundRoot,
                                          bool innerCentring) {
    if (internal) return add ? (roundRoot ? D - 0.44 * m : D) : D + 2 * m;
    if (add) return D + (innerCentring ? 2.0 : roundRoot ? 2.76 : 2.2) * m;
    return diameterCentring ? D : D + 0.2 * m;
}

void GearPanel::updateSplineLists() {
    const Json& t = api_library::Catalogs::splineTables();
    const QString c = centering_->current();
    auto refill = [](QComboBox* b, const std::vector<std::string>& items) {
        const QString was = b->currentData().toString();
        const QSignalBlocker blk(b);
        b->clear();
        b->addItem(QStringLiteral("—"), QString());
        for (const auto& v : items) b->addItem(QString::fromStdString(v), QString::fromStdString(v));
        b->setCurrentIndex(std::max(0, b->findData(was)));
    };
    std::vector<std::string> flank, diameter;
    if (c == "flank") {
        for (const auto& f : t["flankFits"]) flank.push_back(f[0].get<std::string>() + "/" + f[1].get<std::string>());
    } else {
        for (const auto& h : t["diameterCentring"]["flankHub"])
            for (const auto& s : t["diameterCentring"]["flankShaft"]) flank.push_back(h.get<std::string>() + "/" + s.get<std::string>());
        const Json& d = t[c == "diameter" ? "diameterCentring" : "innerCentring"];
        for (const char* row : {"1", "2"})
            for (const auto& h : d["hub"][row])
                for (const auto& s : d["shaft"][row]) diameter.push_back(h.get<std::string>() + "/" + s.get<std::string>());
    }
    refill(splineFlankFit_, flank);
    refill(splineDiameterFit_, diameter);
    const QSignalBlocker blk(splineTeeth_);
    splineTeeth_->clear();
    const auto m = moduleValue();
    const auto D = fieldValue(splineD_, expr::LENGTH);
    if (m && D) {
        const auto zs = api_library::Catalogs::splineTeeth(*D, *m);
        for (const auto& row : t["sizes"]) {
            if (std::abs(row["D"].get<double>() - *D) > 1e-9) continue;
            for (int z : zs) {
                const bool preferred = std::any_of(row["preferred"].begin(), row["preferred"].end(), [&](const Json& k) {
                    return row["teeth"].contains(k.get<std::string>()) && row["teeth"][k.get<std::string>()].get<int>() == z;
                });
                const QString label = preferred ? text("ui.feature.gearSplinePreferred", {{"z", QString::number(z)}}) : QString::number(z);
                if (preferred) splineTeeth_->insertItem(0, label, z);
                else splineTeeth_->addItem(label, z);
            }
        }
    }
    splineTeeth_->setCurrentIndex(-1);
    form_->setRowVisible(splineTeeth_, kind() == "spline" && splineTeeth_->count() > 0);
}

QString GearPanel::kind() const { return kind_->currentData().toString(); }

std::vector<PickTarget::Kind> GearPanel::fieldKinds() const {
    if (kind() == "rack") return {PickTarget::Kind::Face, PickTarget::Kind::Edge};
    return {PickTarget::Kind::Face};
}

void GearPanel::suggestTeeth() {
    if (kind() == "bevel" || kind() == "worm") return;
    if (sprocket() || pulley_) return;
    const auto m = moduleValue();
    if (!diameter_ || !m || *m <= 0) return;
    if (kind() == "spline") {
        if (!splineTyped_) {
            const double D = suggestedSplineDiameter(*diameter_, *m, internal_, adds(), centering_->current() == "diameter",
                                                     root_->current() == "round", centering_->current() == "inner");
            splineD_->widget()->setText(plainNumber(D / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
        }
        const auto D = fieldValue(splineD_, expr::LENGTH);
        if (D && !teethTyped_)
            teeth_->widget()->setText(QString::number(std::max<long>(gear::GEAR_MIN_TEETH_SPLINE, long(std::ceil(*D / *m - 2 - 1e-9)))));
        return;
    }
    const auto x = fieldValue(shift_, expr::DIMLESS);
    const gear::BasicRack& k = gear::basicRack(gear::RackType(std::max(0, rack_->currentIndex())));
    teeth_->widget()->setText(QString::number(suggestedTeeth(*diameter_, *m, x.value_or(0), internal_, adds(), k.ha, k.c)));
}

void GearPanel::updateKind() {
    const bool drv = sprocket() || pulley_;
    form_->setRowVisible(kind_, !pulley_);
    form_->setRowVisible(chainRowWidget_, sprocket());
    form_->setRowVisible(pulleyKind_, pulley_);
    form_->setRowVisible(section_, pulley_ && pulleyKind_->currentData().toString() == "vBelt");
    form_->setRowVisible(dimRow(pulleyDiameter_->widget()), pulley_);
    form_->setRowVisible(grooves_->widget(), pulley_ && pulleyKind_->currentData().toString() == "vBelt");
    form_->setRowVisible(dimRow(beltWidth_->widget()), pulley_ && pulleyKind_->currentData().toString() == "flat");
    form_->setRowVisible(moduleRow_, !drv);
    form_->setRowVisible(teeth_->widget(), !pulley_);
    form_->setRowVisible(accuracy_, !drv);
    form_->setRowVisible(full_, !pulley_);
    if (widthRowLabel_) form_->setRowVisible(widthRowLabel_, !pulley_);
    form_->setRowVisible(sector_, !pulley_);
    form_->setRowVisible(op_, !pulley_);
    for (int row = 0; row < form_->rowCount(); ++row)
        if (auto* it = form_->itemAt(row, QFormLayout::FieldRole); it && it->layout() && it->layout()->indexOf(hand_) >= 0) form_->setRowVisible(row, !drv);
    form_->setRowVisible(edgeLabel_->widget(), false);
    if (drv) {
        for (QWidget* w : {shiftRow_, splineRow_, static_cast<QWidget*>(mainFlank_), static_cast<QWidget*>(rootRelief_), rootReliefRow_,
                           static_cast<QWidget*>(splineTeeth_), static_cast<QWidget*>(centering_), static_cast<QWidget*>(root_),
                           static_cast<QWidget*>(rack_), static_cast<QWidget*>(mate_), mateRow_, static_cast<QWidget*>(relief_), reliefRow_})
            form_->setRowVisible(w, false);
        return;
    }
    const bool rackForm = kind() == "rack";
    const bool spline = kind() == "spline" || rackForm;
    form_->setRowVisible(edgeLabel_->widget(), rackForm);
    form_->setRowVisible(op_, !rackForm);
    form_->setRowVisible(sector_, !rackForm);
    form_->setRowVisible(sectorKind_, !rackForm && sector_->isChecked());
    hand_->setEnabled(kind() != "spline");
    helix_->widget()->setEnabled(kind() != "spline");
    form_->setRowVisible(shiftRow_, !spline);
    form_->setRowVisible(splineRow_, spline);
    const bool modified = !spline && rack_->currentIndex() >= 4;
    form_->setRowVisible(mainFlank_, modified);
    form_->setRowVisible(rootRelief_, !spline);
    form_->setRowVisible(rootReliefRow_, !spline && rootRelief_->isChecked());
    splineDiameterFit_->setVisible(spline && centering_->current() != "flank");
    form_->setRowVisible(splineTeeth_, spline && splineTeeth_->count() > 0);
    form_->setRowVisible(centering_, spline);
    form_->setRowVisible(root_, spline);
    form_->setRowVisible(rack_, !spline || rackForm);
    form_->setRowVisible(splineRow_, kind() == "spline");
    form_->setRowVisible(splineTeeth_, kind() == "spline" && splineTeeth_->count() > 0);
    form_->setRowVisible(centering_, kind() == "spline");
    form_->setRowVisible(root_, kind() == "spline");
    form_->setRowVisible(mate_, !spline);
    form_->setRowVisible(mateRow_, !spline && mate_->isChecked());
    form_->setRowVisible(relief_, !spline);
    form_->setRowVisible(reliefRow_, !spline && relief_->isChecked());
    const bool bevel = kind() == "bevel", worm = kind() == "worm", wheel = kind() == "wormWheel";
    form_->setRowVisible(bevelRow_, bevel);
    form_->setRowVisible(wormRow_, worm || wheel);
    wormType_->setVisible(worm || wheel);
    if (bevelOrWorm()) {
        for (QWidget* w : {static_cast<QWidget*>(rack_), static_cast<QWidget*>(mainFlank_), static_cast<QWidget*>(rootRelief_), rootReliefRow_,
                           static_cast<QWidget*>(relief_), reliefRow_, static_cast<QWidget*>(mate_)})
            form_->setRowVisible(w, false);
        form_->setRowVisible(mateRow_, bevel);
        hand_->setEnabled(false);
        helix_->widget()->setEnabled(false);
        form_->setRowVisible(op_, wheel);
        form_->setRowVisible(sector_, wheel);
        form_->setRowVisible(sectorKind_, wheel && sector_->isChecked());
        form_->setRowVisible(shiftRow_, !worm);
    }
    form_->setRowVisible(full_, !worm);
    form_->setRowVisible(widthRow_, !worm);
    mateShiftLabel_->setVisible(!bevel);
    mateShift_->widget()->setVisible(!bevel);
    mateInternal_->setVisible(!bevel);
    form_->setRowVisible(teeth_->widget(), !worm);
}

bool GearPanel::bevelOrWorm() const { return kind() == "bevel" || kind() == "worm" || kind() == "wormWheel"; }

std::optional<gear::Params> GearPanel::params() const {
    const auto m = moduleValue();
    const auto z = fieldValue(teeth_, expr::DIMLESS);
    if (!m || !z || std::abs(*z - std::round(*z)) >= 1e-9) return std::nullopt;
    gear::Params p(*m, int(std::lround(*z)), 0, internal_);
    if (kind() == "spline") {
        const auto D = fieldValue(splineD_, expr::LENGTH);
        if (!D) return std::nullopt;
        p.rack = gear::splineRack(internal_, {centering_->current() == "diameter", root_->current() == "round", centering_->current() == "inner"});
        p.x = gear::splineShift(*D, p.m, p.z);
        return p;
    }
    const auto x = fieldValue(shift_, expr::DIMLESS);
    if (!x) return std::nullopt;
    p.x = *x;
    p.rack = gear::basicRack(gear::RackType(std::max(0, rack_->currentIndex())));
    if (mate_->isChecked()) {
        const auto mz = fieldValue(mateTeeth_, expr::DIMLESS), mx = fieldValue(mateShift_, expr::DIMLESS);
        if (!mz || !mx || std::abs(*mz - std::round(*mz)) >= 1e-9) return std::nullopt;
        p.mate = gear::Mate{int(std::lround(*mz)), *mx, mateInternal_->isChecked()};
    }
    if (relief_->isChecked()) {
        const auto dv = fieldValue(reliefDepth_, expr::LENGTH), hv = fieldValue(reliefHeight_, expr::LENGTH);
        if (!dv || !hv) return std::nullopt;
        p.relief = {*dv, *hv, reliefParabolic_->isChecked()};
    }
    p.mainLeft = rack_->currentIndex() >= 4 && mainFlank_->currentData().toString() == "left";
    if (rootRelief_->isChecked()) {
        const auto dv = fieldValue(rootReliefDepth_, expr::LENGTH), hv = fieldValue(rootReliefHeight_, expr::LENGTH);
        if (!dv || !hv) return std::nullopt;
        p.rootRelief = {*dv, *hv, rootReliefParabolic_->isChecked()};
    }
    return p;
}

bool GearPanel::byDiametralPitch() const { return pitchKind_->currentData().toString() == "P"; }

bool GearPanel::inchDocument() const {
    const auto lu = api_variables::of(model_.session()).units().length;
    return lu == expr::LengthUnit::in || lu == expr::LengthUnit::ft;
}

std::string GearPanel::moduleExpression() const {
    return byDiametralPitch() ? gear::diametralPitchModuleExpr(dp_->expression()) : module_->expression();
}

std::optional<double> GearPanel::moduleValue() const {
    auto q = api_variables::of(model_.session()).checkExpression(moduleExpression(), expr::LENGTH);
    if (!q) return std::nullopt;
    return q->value;
}

void GearPanel::setPitchKind(bool byP) {
    if (byP) {
        const auto m = api_variables::of(model_.session()).checkExpression(module_->expression(), expr::LENGTH);
        if (m)
            if (const auto P = gear::diametralPitchFromModule(m->value)) dp_->widget()->setText(plainNumber(*P));
    } else {
        const auto m = api_variables::of(model_.session()).checkExpression(gear::diametralPitchModuleExpr(dp_->expression()), expr::LENGTH);
        if (m) module_->widget()->setText(plainNumber(m->value / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    }
    dimRow(module_->widget())->setVisible(!byP);
    dimRow(dp_->widget())->setVisible(byP);
}

std::optional<double> GearPanel::fieldValue(ExprField* f, expr::Dim dim) const {
    const auto d = model_.doc();
    auto q = api_variables::of(model_.session()).checkExpression(f->expression(), dim);
    if (!q) return std::nullopt;
    return q->value;
}

bool GearPanel::canAccept() const {
    if (bevelOrWorm()) {
        if (face_.empty() || !moduleValue()) return false;
        if (kind() == "worm") return diameter_.has_value();
        auto z = fieldValue(teeth_, expr::DIMLESS);
        if (!z || std::abs(*z - std::round(*z)) >= 1e-9 || !fieldValue(shift_, expr::DIMLESS)) return false;
        if (!full_->isChecked() && !fieldValue(width_, expr::LENGTH)) return false;
        if (kind() == "bevel") {
            const auto mz = fieldValue(mateTeeth_, expr::DIMLESS);
            return mz && std::abs(*mz - std::round(*mz)) < 1e-9 && fieldValue(shaftAngle_, expr::ANGLE);
        }
        if (!diameter_) return false;
        if (sector_->isChecked() && sectorKind_->current() == "faces") return sectorFaces_.size() == 2;
        return !sector_->isChecked() || (fieldValue(sectorStart_, expr::ANGLE) && fieldValue(sectorAngle_, expr::ANGLE));
    }
    if (kind() == "rack")
        return !face_.empty() && !edge_.empty() && moduleValue() && fieldValue(teeth_, expr::DIMLESS) && fieldValue(helix_, expr::ANGLE) &&
               (full_->isChecked() || fieldValue(width_, expr::LENGTH));
    if (face_.empty() || !diameter_) return false;
    if (sprocket() || pulley_) return canAcceptDrive();
    if (!fieldValue(helix_, expr::ANGLE)) return false;
    if (!params()) return false;
    if (!full_->isChecked() && !fieldValue(width_, expr::LENGTH)) return false;
    if (sector_->isChecked() && sectorKind_->current() == "faces") return sectorFaces_.size() == 2;
    if (sector_->isChecked() && (!fieldValue(sectorStart_, expr::ANGLE) || !fieldValue(sectorAngle_, expr::ANGLE))) return false;
    return true;
}

std::vector<ConfirmBlocker> GearPanel::blockers() const {
    std::vector<ConfirmBlocker> out;
    if (face_.empty() || (!diameter_ && kind() != "rack" && kind() != "bevel") || (kind() == "rack" && edge_.empty())) out.push_back({nullptr, whyNotAccept()});
    auto need = [&](ExprField* f, expr::Dim dim, bool integer) {
        const auto v = fieldValue(f, dim);
        if (!v) out.push_back({f->widget(), invalidFieldReason(f->widget())});
        else if (integer && std::abs(*v - std::round(*v)) >= 1e-9) out.push_back({f->widget(), text("ui.why.integer", {{"field", fieldCaption(f->widget())}})});
    };
    if (pulley_) {
        need(pulleyDiameter_, expr::LENGTH, false);
        if (pulleyKind_->currentData().toString() == "vBelt") need(grooves_, expr::DIMLESS, true);
        else need(beltWidth_, expr::LENGTH, false);
        return out;
    }
    if (sprocket()) {
        if (!chainRow()) out.push_back({chain_, text("ui.why.fill", {{"field", txt("ui.feature.sprocketChain")}})});
        need(teeth_, expr::DIMLESS, true);
        if (!full_->isChecked()) need(width_, expr::LENGTH, false);
        if (sector_->isChecked()) need(sectorStart_, expr::ANGLE, false), need(sectorAngle_, expr::ANGLE, false);
        return out;
    }
    ExprField* m = byDiametralPitch() ? dp_ : module_;
    if (!moduleValue()) out.push_back({m->widget(), invalidFieldReason(m->widget())});
    if (kind() != "worm") need(teeth_, expr::DIMLESS, true);
    if (kind() != "spline" && !bevelOrWorm()) need(helix_, expr::ANGLE, false);
    if (kind() == "worm") {
        return out;
    } else if (kind() == "bevel" || kind() == "wormWheel") {
        need(shift_, expr::DIMLESS, false);
        if (kind() == "bevel") need(mateTeeth_, expr::DIMLESS, true), need(shaftAngle_, expr::ANGLE, false);
    } else if (kind() == "rack") {
    } else if (kind() == "spline") {
        need(splineD_, expr::LENGTH, false);
    } else {
        need(shift_, expr::DIMLESS, false);
        if (mate_->isChecked()) need(mateTeeth_, expr::DIMLESS, true), need(mateShift_, expr::DIMLESS, false);
        if (relief_->isChecked()) need(reliefDepth_, expr::LENGTH, false), need(reliefHeight_, expr::LENGTH, false);
        if (rootRelief_->isChecked()) need(rootReliefDepth_, expr::LENGTH, false), need(rootReliefHeight_, expr::LENGTH, false);
    }
    if (!full_->isChecked()) need(width_, expr::LENGTH, false);
    if (sector_->isChecked()) need(sectorStart_, expr::ANGLE, false), need(sectorAngle_, expr::ANGLE, false);
    return out;
}

bool GearPanel::reverseMatters() const {
    if (kind() == "bevel" || kind() == "worm") return false;
    return !full_->isChecked() || sector_->isChecked();
}

void GearPanel::updateLabels() {
    faceLabel_->setSelection(face_.empty() ? std::vector<SelectionItem>{}
                                       : std::vector<SelectionItem>{{topoCaption(model_.session(), face_, false, selectionState()), {{PickTarget::Kind::Face, {}, face_}}, {}}});
    const auto d = model_.doc();
    if (byDiametralPitch()) showExprState(dp_, expr::DIMLESS);
    else showExprState(module_, expr::LENGTH);
    dimRow(width_->widget())->setEnabled(!full_->isChecked());
    reverse_->setVisible(reverseMatters());
    if (!full_->isChecked()) showExprState(width_, expr::LENGTH);
    updateSplineLists();
    const bool byFaces = sector_->isChecked() && sectorKind_->current() == "faces";
    form_->setRowVisible(sectorKind_, sector_->isChecked());
    form_->setRowVisible(sectorAnglesRow_, sector_->isChecked() && !byFaces);
    sectorFacesField_->setFieldVisible(byFaces);
    dimRow(sectorStart_->widget())->setEnabled(sector_->isChecked());
    dimRow(sectorAngle_->widget())->setEnabled(sector_->isChecked());
    {
        std::vector<SelectionItem> items;
        for (const auto& fc : sectorFaces_) items.push_back({topoCaption(model_.session(), fc, false, selectionState()), {{PickTarget::Kind::Face, {}, fc}}, {}});
        sectorFacesField_->setSelection(std::move(items));
    }
    QString info;
    if (bevelOrWorm()) {
        info = bevelWormInfo();
    } else if (!face_.empty() && !diameter_) {
        info = text("ui.gear.notCylinder");
    } else if (diameter_ && (sprocket() || pulley_)) {
        driveInfo(info);
    } else if (diameter_) {
        const auto p = params();
        const bool spline = kind() == "spline";
        if (p) {
            const double* m = &p->m;
            auto g = api_geometry::Geometry::gearGeometry(*p);
            if (!g) {
                info = errorText(g.error());
            } else {
                const auto D = spline ? fieldValue(splineD_, expr::LENGTH) : std::nullopt;
                if (spline)
                    info = text(internal_ ? "ui.gear.splineHub" : "ui.gear.splineShaft",
                                {{"face", mm(*diameter_)}, {"D", mm(D.value_or(0))}, {"x", mm(p->x)}, {"da", mm(g->da)}, {"df", mm(g->df)}});
                else
                    info = text(internal_ ? "ui.gear.internal" : "ui.gear.external",
                                {{"face", mm(*diameter_)}, {"d", mm(g->d)}, {"da", mm(g->da)}, {"df", mm(g->df)}});
                const double tol = regen::GEAR_DIAMETER_TOL;
                if (adds()) {
                    if (internal_ ? *diameter_ < g->df - tol : *diameter_ > g->df + tol)
                        info += ". " + text("ui.gear.rootMismatch", {{"df", mm(g->df)}, {"face", mm(*diameter_)}});
                } else {
                    const bool smaller = *diameter_ < g->da - tol, larger = *diameter_ > g->da + tol;
                    if (internal_ ? larger : smaller) info += ". " + text("ui.gear.mismatch", {{"da", mm(g->da)}, {"face", mm(*diameter_)}});
                    else if (internal_ ? smaller : larger) info += ". " + text("ui.gear.trimmed", {{"da", mm(g->da)}, {"face", mm(*diameter_)}});
                }
                for (const auto& w : g->warnings) info += " " + errorText(w);
                if (spline && D && !api_library::Catalogs::splineSizeInTable(*D, *m, p->z))
                    info += " " + errorText(Error("REGEN_GEAR_SPLINE_SIZE").with("diameter", *D).with("module", *m).with("teeth", double(p->z)));
                if (p->mate)
                    info += ". " + text("ui.gear.pair", {{"z", QString::number(p->mate->z)}, {"aw", mm(g->aw)}, {"dy", mm(g->dy)},
                                                         {"eps", formatNumber(std::round(g->epsilon * 1000) / 1000)}});
                if (spline)
                    info += ". " + text(internal_ ? "ui.gear.splineMeshesHub" : "ui.gear.splineMeshesShaft",
                                        {{"D", mm(D.value_or(0))}, {"m", mm(*m)}, {"z", QString::number(p->z)}});
                else
                    info += ". " + text(internal_ ? "ui.gear.meshesInternal" : "ui.gear.meshesExternal", {{"m", mm(*m)}, {"d", mm(g->d)}});
                if (inchDocument() || byDiametralPitch())
                    if (const auto P = gear::diametralPitchFromModule(*m)) info += ". " + text("ui.gear.diametralPitch", {{"P", mm(*P)}});
            }
        }
    }
    info_->setText(info);
    info_->setVisible(!info.isEmpty());
}

QString GearPanel::bevelWormInfo() const {
    const auto m = moduleValue();
    if (!m) return {};
    auto num = [&](ExprField* f, expr::Dim dim) { return fieldValue(f, dim); };
    if (kind() == "bevel") {
        const auto z1 = num(teeth_, expr::DIMLESS), z2 = num(mateTeeth_, expr::DIMLESS), sg = num(shaftAngle_, expr::ANGLE), x = num(shift_, expr::DIMLESS);
        if (!z1 || !z2 || !sg || !x) return {};
        gear::BevelParams bp;
        bp.me = *m, bp.z1 = int(std::lround(*z1)), bp.z2 = int(std::lround(*z2)), bp.sigma = *sg, bp.xe = *x;
        if (!full_->isChecked())
            if (const auto b = num(width_, expr::LENGTH)) bp.b = *b;
        const auto g = api_geometry::Geometry::bevelGearGeometry(bp);
        if (!g) return errorText(g.error());
        return text("ui.gear.bevel", {{"de", mm(g->de)}, {"dae", mm(g->dae)}, {"Re", mm(g->Re)}, {"delta", mm(g->delta * DEG)}, {"b", mm(g->b)}});
    }
    gear::WormParams wp;
    wp.m = *m, wp.q = wormQ_->currentData().toString().toDouble(), wp.z1 = wormStarts_->currentData().toString().toInt();
    if (kind() == "wormWheel") {
        const auto z2 = num(teeth_, expr::DIMLESS), x = num(shift_, expr::DIMLESS);
        if (!z2 || !x) return {};
        wp.z2 = int(std::lround(*z2)), wp.x = *x;
    }
    const auto g = api_geometry::Geometry::wormGearGeometry(wp);
    if (!g) return errorText(g.error());
    if (kind() == "worm")
        return text("ui.gear.worm", {{"d1", mm(g->d1)}, {"da1", mm(g->da1)}, {"gamma", mm(g->gamma * DEG)}, {"pz", mm(g->pz)}});
    return text("ui.gear.wormWheel", {{"d2", mm(g->d2)}, {"da2", mm(g->da2)}, {"aw", mm(g->aw)}});
}

Json GearPanel::definition() const {
    if (sprocket() || pulley_) return driveDefinition();
    const auto d = model_.doc();
    Json def = {{"type", "gear"}, {"face", face_}, {"module", moduleExpression()},
                     {"teeth", teeth_->expression()}};
    if (bevelOrWorm()) {
        def["form"] = kind().toStdString();
        const std::string x = shift_->expression();
        if (kind() != "worm" && !x.empty() && x != "0") def["shift"] = x;
        if (kind() == "bevel") {
            def["mate"] = {{"teeth", mateTeeth_->expression()}};
            const std::string sg = shaftAngle_->expression();
            if (!sg.empty() && sg != "90") def["shaftAngle"] = sg;
        } else {
            def["diameterFactor"] = wormQ_->currentData().toString().toStdString();
            def["starts"] = wormStarts_->currentData().toString().toStdString();
            if (wormType_->currentData().toString() == "ZI") def["wormType"] = "ZI";
            if (kind() == "worm") def.erase("teeth");
        }
    } else if (kind() == "rack") {
        def["form"] = "rack";
        def["edge"] = edge_;
        if (rack_->currentIndex() > 0) def["rack"] = rack_->currentData().toString().toStdString();
    } else if (kind() == "spline") {
        def["spline"] = {{"diameter", splineD_->expression()}};
        if (centering_->current() != "flank") def["spline"]["centering"] = centering_->current().toStdString();
        if (root_->current() == "round") def["spline"]["root"] = "round";
        const QString ff = splineFlankFit_->currentData().toString(), df = splineDiameterFit_->currentData().toString();
        if (!ff.isEmpty() && (centering_->current() == "flank" || !df.isEmpty())) {
            def["spline"]["fit"] = {{"flank", ff.toStdString()}};
            if (centering_->current() != "flank") def["spline"]["fit"]["diameter"] = df.toStdString();
        }
    } else {
        const std::string x = shift_->expression();
        if (!x.empty() && x != "0") def["shift"] = x;
        if (rack_->currentIndex() > 0) def["rack"] = rack_->currentData().toString().toStdString();
        if (mate_->isChecked()) {
            def["mate"] = {{"teeth", mateTeeth_->expression()}};
            const std::string mx = mateShift_->expression();
            if (!mx.empty() && mx != "0") def["mate"]["shift"] = mx;
            if (mateInternal_->isChecked()) def["mate"]["internal"] = true;
        }
        if (relief_->isChecked()) {
            def["relief"] = {{"depth", reliefDepth_->expression()}, {"height", reliefHeight_->expression()}};
            if (reliefParabolic_->isChecked()) def["relief"]["shape"] = "parabolic";
        }
        if (rack_->currentIndex() >= 4 && mainFlank_->currentData().toString() == "left") def["mainFlank"] = "left";
        if (rootRelief_->isChecked()) {
            def["rootRelief"] = {{"depth", rootReliefDepth_->expression()}, {"height", rootReliefHeight_->expression()}};
            if (rootReliefParabolic_->isChecked()) def["rootRelief"]["shape"] = "parabolic";
        }
    }
    if (kind() != "spline" && !bevelOrWorm()) {
        const std::string h = helix_->expression();
        if (!h.empty() && h != "0") {
            def["helix"] = h;
            if (hand_->currentData().toString() == "left") def["hand"] = "left";
        }
    }
    if (!full_->isChecked() && kind() != "worm") def["width"] = width_->expression();
    if (reverse_->isChecked() && (reverseMatters() || kind() == "rack")) def["reverse"] = true;
    if (adds() && kind() != "rack" && kind() != "bevel" && kind() != "worm") def["operation"] = "add";
    if (sector_->isChecked() && sectorKind_->current() == "faces" && (!bevelOrWorm() || kind() == "wormWheel"))
        def["sector"] = {{"faces", sectorFaces_}};
    else if (sector_->isChecked() && kind() != "rack" && kind() != "bevel" && kind() != "worm")
        def["sector"] = {{"start", sectorStart_->expression()}, {"angle", sectorAngle_->expression()}};
    if (!accuracy_->text().trimmed().isEmpty()) def["accuracy"] = accuracy_->text().trimmed().toStdString();
    return def;
}

std::optional<double> GearPanel::exprValue(const std::string& e, expr::Dim dim) const {
    if (e.empty()) return std::nullopt;
    auto q = api_variables::of(model_.session()).checkExpression(e, dim);
    if (!q) return std::nullopt;
    return q->value;
}

void GearPanel::loadChains() {
    chains_.clear();
    const QSignalBlocker b(chain_);
    chain_->clear();
    const auto cat = api_library::of(model_.session()).libraryCatalog();
    const auto* it = cat ? cat->find("gost-591-69.sprocket") : nullptr;
    if (!it) return;
    const auto& sz = it->package.sizes;
    auto cell = [&](const auto& r, const char* c) {
        const int i = sz.column(c);
        return i >= 0 && size_t(i) < r.values.size() ? r.values[size_t(i)] : std::string();
    };
    for (const auto& r : sz.rows) {
        chains_.push_back({cell(r, "code"), cell(r, "t"), cell(r, "d1"), cell(r, "b1"), cell(r, "A"), cell(r, "h"), cell(r, "n")});
        chain_->addItem(QString::fromStdString(chains_.back().code), QString::fromStdString(chains_.back().code));
    }
}

const GearPanel::ChainRow* GearPanel::chainRow() const {
    const std::string code = chain_->currentData().toString().toStdString();
    for (const auto& c : chains_)
        if (c.code == code) return &c;
    return nullptr;
}

void GearPanel::startEditDrive(const doc::Feature& f) {
    startNew(std::nullopt);
    editing_ = f.id();
    title_->setText(QString::fromStdString(f.name()));
    const Json& def = f.pattern()->def();
    const auto d = model_.doc();
    face_ = def["face"];
    if (auto r = api_features::of(model_.session()).threadFit(face_, selectionState()); r && !r->taper) diameter_ = r->diameter, internal_ = r->internal;
    reverse_->setChecked(def.value("reverse", false));
    if (f.type() == doc::FeatureType::Sprocket) {
        {
            const QSignalBlocker b(kind_);
            kind_->setCurrentIndex(kind_->findData("sprocket"));
        }
        op_->setCurrent(def.value("operation", std::string("cut")) == "add" ? "add" : "cut");
        const std::string code = def.value("chain", std::string());
        if (chain_->findData(QString::fromStdString(code)) < 0 && !code.empty()) {
            chains_.push_back({code, def.value("pitch", std::string()), def.value("rollerDiameter", std::string()), def.value("innerWidth", std::string()),
                               def.value("rowPitch", std::string("0")), def.value("plateHeight", std::string("0")), def.value("rows", std::string("1"))});
            chain_->addItem(QString::fromStdString(code), QString::fromStdString(code));
        }
        chain_->setCurrentIndex(std::max(0, chain_->findData(QString::fromStdString(code))));
        plain_->setChecked(def.value("profile", std::string("shifted")) == "plain");
        teeth_->widget()->setText(QString::fromStdString(def["teeth"].get<std::string>()));
        full_->setChecked(!def.contains("width"));
        if (def.contains("width")) width_->widget()->setText(displayExpr(def["width"].get<std::string>(), d->lengthUnit()));
        if (def.contains("sector")) {
            sector_->setChecked(true);
            sectorStart_->widget()->setText(displayExpr(def["sector"]["start"].get<std::string>(), d->angleUnit()));
            sectorAngle_->widget()->setText(displayExpr(def["sector"]["angle"].get<std::string>(), d->angleUnit()));
        }
    } else {
        pulleyKind_->setCurrentIndex(std::max(0, pulleyKind_->findData(QString::fromStdString(def.value("kind", std::string("vBelt"))))));
        section_->setCurrentIndex(std::max(0, section_->findData(QString::fromStdString(def.value("section", std::string("A"))))));
        pulleyDiameter_->widget()->setText(displayExpr(def["diameter"].get<std::string>(), d->lengthUnit()));
        grooves_->widget()->setText(QString::fromStdString(def.value("grooves", std::string("1"))));
        if (def.contains("beltWidth")) beltWidth_->widget()->setText(displayExpr(def["beltWidth"].get<std::string>(), d->lengthUnit()));
    }
    updateKind();
    changed();
}

bool GearPanel::canAcceptDrive() const {
    if (pulley_) {
        if (!fieldValue(pulleyDiameter_, expr::LENGTH)) return false;
        if (pulleyKind_->currentData().toString() == "flat") return fieldValue(beltWidth_, expr::LENGTH).has_value();
        const auto n = fieldValue(grooves_, expr::DIMLESS);
        return n && std::abs(*n - std::round(*n)) < 1e-9 && *n >= 1;
    }
    const auto z = fieldValue(teeth_, expr::DIMLESS);
    if (!chainRow() || !z || std::abs(*z - std::round(*z)) >= 1e-9) return false;
    if (!full_->isChecked() && !fieldValue(width_, expr::LENGTH)) return false;
    if (sector_->isChecked() && (!fieldValue(sectorStart_, expr::ANGLE) || !fieldValue(sectorAngle_, expr::ANGLE))) return false;
    return true;
}

void GearPanel::driveInfo(QString& info) const {
    if (pulley_) {
        const auto dp = fieldValue(pulleyDiameter_, expr::LENGTH);
        if (!dp) return;
        if (pulleyKind_->currentData().toString() != "vBelt") {
            info = text("ui.pulley.flat", {{"face", mm(*diameter_)}, {"d", mm(*dp)}});
            return;
        }
        auto g = api_geometry::Geometry::pulleyGrooveGeometry(section_->currentData().toString().toStdString(), *dp);
        if (!g) {
            info = errorText(g.error());
            return;
        }
        const double de = drive::pulleyOuterDiameter(*g);
        info = text("ui.pulley.vBelt", {{"face", mm(*diameter_)}, {"dp", mm(*dp)}, {"de", mm(de)}, {"Wp", mm(g->Wp)}, {"e", mm(g->e)}, {"f", mm(g->f)}});
        if (*diameter_ < de - regen::GEAR_DIAMETER_TOL) info += ". " + text("ui.gear.mismatch", {{"da", mm(de)}, {"face", mm(*diameter_)}});
        return;
    }
    const ChainRow* c = chainRow();
    const auto z = fieldValue(teeth_, expr::DIMLESS);
    if (!c || !z) return;
    const auto t = exprValue(c->t, expr::LENGTH), d1 = exprValue(c->d1, expr::LENGTH), b1 = exprValue(c->b1, expr::LENGTH);
    const auto A = exprValue(c->A, expr::LENGTH), h = exprValue(c->h, expr::LENGTH), n = exprValue(c->n, expr::DIMLESS);
    if (!t || !d1 || !b1) return;
    auto g = api_geometry::Geometry::sprocketGeometry(*t, *d1, *b1, h.value_or(0), A.value_or(0), int(std::lround(n.value_or(1))),
                                                       int(std::lround(*z)), plain_->isChecked());
    if (!g) {
        info = errorText(g.error());
        return;
    }
    info = text("ui.sprocket.info", {{"face", mm(*diameter_)}, {"dd", mm(g->dd)}, {"De", mm(g->De)}, {"Di", mm(g->Di)}});
    if (!adds() && *diameter_ < g->De - regen::GEAR_DIAMETER_TOL) info += ". " + text("ui.gear.mismatch", {{"da", mm(g->De)}, {"face", mm(*diameter_)}});
}

Json GearPanel::driveDefinition() const {
    Json def;
    if (pulley_) {
        const std::string k = pulleyKind_->currentData().toString().toStdString();
        def = {{"type", "pulleyGroove"}, {"face", face_}, {"kind", k}, {"diameter", pulleyDiameter_->expression()}};
        if (k == "vBelt") {
            def["section"] = section_->currentData().toString().toStdString();
            def["grooves"] = grooves_->expression();
        } else {
            def["beltWidth"] = beltWidth_->expression();
        }
        if (reverse_->isChecked()) def["reverse"] = true;
        return def;
    }
    const ChainRow* c = chainRow();
    def = {{"type", "sprocket"}, {"face", face_}, {"teeth", teeth_->expression()}};
    if (c) {
        def["chain"] = c->code;
        def["pitch"] = c->t, def["rollerDiameter"] = c->d1, def["innerWidth"] = c->b1;
        if (exprValue(c->h, expr::LENGTH).value_or(0) > 0) def["plateHeight"] = c->h;
        if (exprValue(c->n, expr::DIMLESS).value_or(1) > 1) def["rows"] = c->n, def["rowPitch"] = c->A;
    }
    if (plain_->isChecked()) def["profile"] = "plain";
    if (!full_->isChecked()) def["width"] = width_->expression();
    if (reverse_->isChecked() && reverseMatters()) def["reverse"] = true;
    if (adds()) def["operation"] = "add";
    if (sector_->isChecked()) def["sector"] = {{"start", sectorStart_->expression()}, {"angle", sectorAngle_->expression()}};
    return def;
}

}
