// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/busy_indicator_api.h"
#include "app_features/widgets.h"
#include "app_features/appearance_block.h"
#include "app_features/properties_panel.h"
#include "app_widgets/decimal_input.h"

#include "app_features/panel_model.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_section.h"
#include "app_widgets/theme.h"
#include "base_util/number_format.h"
#include "api_library/parts.h"
#include "api_assembly/assembly_state.h"
#include "api_annotations/annotations.h"
#include "api_library/catalogs.h"
#include "api_elements/elements.h"
#include "api_analysis/analysis.h"
#include "api_features/features.h"
#include "api_variables/variables.h"
#include "api_geometry/geometry.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "regen/tables.h"
#include "library/package.h"

#include <QApplication>
#include <QColorDialog>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace construe::app {

namespace {

const char* const SWATCHES[] = {"#8C8F93", "#C9CED3", "#B87333", "#C9A44C", "#4F8FCC", "#6DB3A0",
                                "#E0E0D8", "#D9534F", "#F0AD4E", "#5CB85C", "#5B5F63", "#FFFFFF"};
constexpr int SWATCH_PX = 18;

class SwatchBar : public QWidget {
public:
    explicit SwatchBar(std::function<void(const std::string&)> picked, QWidget* parent = nullptr) : QWidget(parent), picked_(std::move(picked)) {
        setFixedHeight(SWATCH_PX + 4);
        setMinimumWidth(int(std::size(SWATCHES)) * (SWATCH_PX + 3));
        setCursor(Qt::PointingHandCursor);
    }
    QRect swatchRect(int i) const { return QRect(2 + i * (SWATCH_PX + 3), 2, SWATCH_PX, SWATCH_PX); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        for (int i = 0; i < int(std::size(SWATCHES)); ++i) {
            p.setPen(QColor("#666666"));
            p.setBrush(QColor(SWATCHES[i]));
            p.drawRect(swatchRect(i));
        }
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        for (int i = 0; i < int(std::size(SWATCHES)); ++i)
            if (swatchRect(i).contains(e->position().toPoint())) picked_(SWATCHES[i]);
    }

private:
    std::function<void(const std::string&)> picked_;
};

QString fmt(double v, int prec = 3) { return QString::number(v, 'g', prec + 4); }

}

PropertiesPanel::PropertiesPanel(PanelModel& model, QWidget* parent) : QWidget(parent), model_(model) {
    setObjectName("propertiesPanel");
    auto* col = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(txt("ui.common.properties"), "propertiesClose");
    col->addWidget(head->widget());
    const QFont f = head->title()->font();
    auto* body = new QWidget;
    body->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* bodyCol = new QVBoxLayout(body);
    bodyCol->setContentsMargins(0, 0, 0, 0);
    col->addWidget(new PanelScroll(body), 1);
    formBox_ = new QWidget;
    auto* form = new QFormLayout(formBox_);
    form->setContentsMargins(0, 0, 0, 0);
    form_ = form;
    bodyCol->addWidget(formBox_);
    instBox_ = new QWidget;
    instBox_->setObjectName("instanceProperties");
    {
        auto* f2 = new QFormLayout(instBox_);
        f2->setContentsMargins(0, 0, 0, 0);
        instName_ = new QLineEdit;
        instName_->setObjectName("instanceName");
        f2->addRow(txt("ui.common.name3"), instName_);
        auto lab = [&](const char* name, const QString& text) {
            auto* l = new QLabel;
            l->setObjectName(name);
            l->setTextInteractionFlags(Qt::TextSelectableByMouse);
            f2->addRow(text, l);
            return l;
        };
        instObject_ = lab("instanceObject", txt("ui.common.object"));
        instDesignation_ = lab("instanceDesignation", txt("ui.common.designation"));
        instMaterial_ = lab("instanceMaterial", txt("ui.common.material"));
        instMass_ = lab("instanceMass", txt("ui.props.massKg"));
        auto chk = [&](const char* name, const QString& text, const char* flag) {
            auto* c = new QCheckBox(text);
            c->setObjectName(name);
            f2->addRow("", c);
            connect(c, &QCheckBox::toggled, this, [this, flag](bool v) {
                if (loading_ || instance_.empty()) return;
                auto& s = model_.session();
                const auto d = api::core(s).document().document;
                if (auto r = api_assembly::of(s).setInstanceFlags(instance_, Json{{flag, v}}); !r) emit commandFailed(r.error());
            });
            return c;
        };
        instFixed_ = chk("instanceFixed", txt("ui.props.fixed"), "fixed");
        instHidden_ = chk("instanceHidden", txt("ui.props.hidden"), "hidden");
        instSuppressed_ = chk("instanceSuppressed", txt("ui.props.suppressed"), "suppressed");
        instTransparent_ = chk("instanceTransparent", txt("ui.common.transparent"), "transparent");
        instNoSection_ = new QCheckBox(txt("ui.props.noSection"));
        instNoSection_->setObjectName("instanceNoSection");
        f2->addRow("", instNoSection_);
        connect(instNoSection_, &QCheckBox::toggled, this, [this](bool v) {
            if (loading_ || instance_.empty()) return;
            if (auto r = api_library::partsOf(model_.session()).setLibraryNoSection(instance_, v); !r) emit commandFailed(r.error());
        });
        {
            auto* row = new QWidget;
            auto* rl = new QHBoxLayout(row);
            rl->setContentsMargins(0, 0, 0, 0);
            auto* sw = new SwatchBar([this](const std::string& c) { setInstanceColor(c); });
            sw->setObjectName("instanceSwatches");
            rl->addWidget(sw);
            auto* byPart = new QToolButton;
            byPart->setObjectName("instanceColorByPart");
            byPart->setText(txt("ui.props.byPart"));
            rl->addWidget(byPart);
            f2->addRow(txt("ui.props.instanceColor"), row);
            auto* hexRow = new QWidget;
            auto* hl = new QHBoxLayout(hexRow);
            hl->setContentsMargins(0, 0, 0, 0);
            instColorHex_ = new QLineEdit;
            instColorHex_->setObjectName("instanceColorHex");
            instColorHex_->setPlaceholderText("#RRGGBB");
            hl->addWidget(instColorHex_, 1);
            auto* pickC = new QToolButton;
            pickC->setObjectName("instanceColorPick");
            pickC->setText(QString::fromUtf8("…"));
            pickC->setToolTip(txt("ui.props.chooseColor"));
            hl->addWidget(pickC);
            f2->addRow("", hexRow);
            connect(byPart, &QToolButton::clicked, this, [this] { setInstanceColor(std::nullopt); });
            connect(pickC, &QToolButton::clicked, this, [this] { openInstanceColorDialog(); });
            connect(instColorHex_, &QLineEdit::editingFinished, this, [this] {
                if (!fieldsLive()) return;
                const QString t = instColorHex_->text().trimmed().toUpper();
                if (!t.isEmpty()) setInstanceColor(t.toStdString());
            });
        }
        instAppearance_ = new AppearanceBlock(model_, "instance");
        f2->addRow(txt("ui.props.instanceAppearance"), instAppearance_);
        connect(instAppearance_, &AppearanceBlock::commandFailed, this, [this](const Error& e) { emit commandFailed(e); });
        auto* open = new QPushButton(txt("ui.props.openObject"));
        open->setObjectName("instanceOpen");
        instOpen_ = open;
        f2->addRow("", open);
        instVars_ = new QWidget;
        instVars_->setObjectName("instanceVariables");
        instVarsForm_ = new QFormLayout(instVars_);
        instVarsForm_->setContentsMargins(0, 6, 0, 0);
        f2->addRow(instVars_);
        instElastic_ = new QLabel;
        instElastic_->setObjectName("instanceElastic");
        instElastic_->setWordWrap(true);
        instElastic_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        f2->addRow(instElastic_);
        instElasticWarning_ = new QLabel;
        instElasticWarning_->setObjectName("instanceElasticWarning");
        instElasticWarning_->setWordWrap(true);
        instElasticWarning_->setStyleSheet(QString("color: %1").arg(COLOR_ERROR_TEXT.color.name()));
        f2->addRow(instElasticWarning_);
        instFlexBox_ = new QWidget;
        instFlexBox_->setObjectName("instanceFlex");
        auto* ff = new QFormLayout(instFlexBox_);
        ff->setContentsMargins(0, 0, 0, 0);
        instFlexMode_ = new QComboBox;
        instFlexMode_->setObjectName("instanceFlexMode");
        for (const char* m : {"none", "measure", "fixed", "free"})
            instFlexMode_->addItem(txt((std::string("ui.flex.mode.") + m).c_str()), QString(m));
        ff->addRow(txt("ui.flex.title"), instFlexMode_);
        instFlexA_ = new QLineEdit;
        instFlexA_->setObjectName("instanceFlexA");
        ff->addRow(txt("ui.flex.refA"), instFlexA_);
        instFlexB_ = new QLineEdit;
        instFlexB_->setObjectName("instanceFlexB");
        ff->addRow(txt("ui.flex.refB"), instFlexB_);
        instFlexKind_ = new QComboBox;
        instFlexKind_->setObjectName("instanceFlexKind");
        for (const char* k : {"distance", "axisDistance", "angle"})
            instFlexKind_->addItem(txt((std::string("ui.flex.kind.") + k).c_str()), QString(k));
        ff->addRow(txt("ui.flex.kind"), instFlexKind_);
        instFlexValue_ = new QLineEdit;
        instFlexValue_->setObjectName("instanceFlexValue");
        ff->addRow(txt("ui.flex.value"), instFlexValue_);
        instFlexApply_ = new QPushButton(txt("ui.flex.apply"));
        instFlexApply_->setObjectName("instanceFlexApply");
        ff->addRow("", instFlexApply_);
        f2->addRow(instFlexBox_);
        connect(instFlexApply_, &QPushButton::clicked, this, [this] { applyInstanceFlex(); });
        connect(open, &QPushButton::clicked, this, [this] {
            if (!instance_.empty()) emit openInstance(QString::fromStdString(instance_));
        });
        connect(instName_, &QLineEdit::editingFinished, this, [this] {
            if (!fieldsLive() || instance_.empty()) return;
            auto& s = model_.session();
            const auto d = api::core(s).document().document;
            for (const auto& in : d->active().instances())
                if (in.id() == instance_ && in.name() == instName_->text().trimmed().toStdString()) return;
            if (auto r = api_assembly::of(s).renameInstance(instance_, instName_->text().toStdString()); !r) emit commandFailed(r.error());
        });
    }
    bodyCol->addWidget(instBox_);
    instBox_->hide();
    name_ = new QLineEdit;
    name_->setObjectName("partName");
    form->addRow(txt("ui.common.name2"), name_);
    designation_ = new QLineEdit;
    designation_->setObjectName("partDesignation");
    designation_->setPlaceholderText(QString::fromUtf8(txt("ui.props.abcd123456001")));
    designation_->setToolTip(txt("ui.props.designationPerGost2201"));
    form->addRow(txt("ui.common.designation"), designation_);
    material_ = new QComboBox;
    material_->setObjectName("partMaterial");
    form->addRow(txt("ui.common.material"), material_);
    {
        auto* approx = new QLabel;
        approx->setObjectName("partMaterialApproximate");
        approx->setWordWrap(true);
        form->addRow("", approx);
    }
    sheetStock_ = new QComboBox;
    sheetStock_->setObjectName("partSheetStock");
    form->addRow(txt("ui.props.sheetStock"), sheetStock_);
    stockDesignation_ = new QLabel;
    stockDesignation_->setObjectName("partStockDesignation");
    stockDesignation_->setWordWrap(true);
    stockDesignation_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow("", stockDesignation_);
    ownBox_ = new QWidget;
    auto* own = new QFormLayout(ownBox_);
    own->setContentsMargins(0, 0, 0, 0);
    auto field = [&](const char* name, const QString& label) {
        auto* e = new QLineEdit;
        e->setObjectName(name);
        own->addRow(label, e);
        return e;
    };
    ownName_ = field("ownName", txt("ui.common.name2"));
    ownDensity_ = field("ownDensity", QString::fromUtf8(txt("ui.props.densityKgM")));
    ownE_ = field("ownYoung", txt("ui.props.youngSModulusMpa"));
    ownNu_ = field("ownPoisson", txt("ui.props.poissonSRatio"));
    ownYield_ = field("ownYield", txt("ui.props.yieldStrengthMpa"));
    ownUltimate_ = field("ownUltimate", txt("ui.props.ultimateStrengthMpa"));
    for (QLineEdit* e : {ownDensity_, ownE_, ownNu_, ownYield_, ownUltimate_}) installDecimalInput(e, DecimalMode::Number);
    ownHatch_ = new QComboBox;
    ownHatch_->setObjectName("ownHatch");
    for (const auto& [key, value] : {std::pair{"ui.props.hatchMetal", "metal"}, std::pair{"ui.props.hatchNonmetal", "nonmetal"},
                                     std::pair{"ui.props.hatchWood", "wood"}, std::pair{"ui.props.hatchStone", "stone"},
                                     std::pair{"ui.props.hatchGlass", "glass"}, std::pair{"ui.props.hatchLiquid", "liquid"},
                                     std::pair{"ui.props.hatchCeramic", "ceramic"}, std::pair{"ui.props.hatchConcrete", "concrete"},
                                     std::pair{"ui.props.hatchGround", "ground"}, std::pair{"ui.props.hatchMesh", "mesh"},
                                     std::pair{"ui.props.hatchBackfill", "backfill"}})
        ownHatch_->addItem(txt(key), QString(value));
    own->addRow(txt("ui.props.hatchKind"), ownHatch_);
    auto* assign = new QPushButton(txt("ui.props.assign"));
    assign->setObjectName("ownAssign");
    own->addRow(assign);
    ownBox_->hide();
    form->addRow(ownBox_);
    auto* colorRow = new QWidget;
    colorRow_ = colorRow;
    auto* cr = new QHBoxLayout(colorRow);
    cr->setContentsMargins(0, 0, 0, 0);
    auto* bar = new SwatchBar([this](const std::string& c) { setPartColor(c); });
    bar->setObjectName("partSwatches");
    cr->addWidget(bar);
    auto* byMaterial = new QToolButton;
    byMaterial->setObjectName("partColorByMaterial");
    byMaterial->setText(txt("ui.props.byMaterial"));
    cr->addWidget(byMaterial);
    form->addRow(txt("ui.props.partColor"), colorRow);
    colorHex_ = new QLineEdit;
    colorHex_->setObjectName("partColorHex");
    colorHex_->setPlaceholderText("#RRGGBB");
    auto* hexRow = new QWidget;
    auto* hr = new QHBoxLayout(hexRow);
    hr->setContentsMargins(0, 0, 0, 0);
    hr->addWidget(colorHex_, 1);
    auto* pick = new QToolButton;
    pick->setObjectName("partColorPick");
    pick->setText(QString::fromUtf8("…"));
    pick->setToolTip(txt("ui.props.chooseColor"));
    hr->addWidget(pick);
    form->addRow("", hexRow);
    connect(pick, &QToolButton::clicked, this, [this] { openColorDialog(); });
    partAppearance_ = new AppearanceBlock(model_, "part");
    form->addRow(txt("ui.props.partAppearance"), partAppearance_);
    connect(partAppearance_, &AppearanceBlock::commandFailed, this, [this](const Error& e) { emit commandFailed(e); });
    transparent_ = new QCheckBox(txt("ui.props.transparentInAssemblies"));
    transparent_->setObjectName("partTransparent");
    form->addRow("", transparent_);
    connect(transparent_, &QCheckBox::toggled, this, [this](bool on) {
        if (loading_) return;
        auto& s = model_.session();
        if (auto r = api_elements::of(s).setElementProperties(api::core(s).activeElement(), Json{{"transparent", on}}); !r) emit commandFailed(r.error());
    });
    noSection_ = new QCheckBox(txt("ui.props.noSection"));
    noSection_->setObjectName("partNoSection");
    form->addRow("", noSection_);
    connect(noSection_, &QCheckBox::toggled, this, [this](bool on) {
        if (loading_) return;
        auto& s = model_.session();
        if (auto r = api_elements::of(s).setElementProperties(api::core(s).activeElement(), Json{{"noSection", on ? Json(true) : Json(nullptr)}}); !r)
            emit commandFailed(r.error());
    });
    generalLinear_ = new QComboBox;
    generalLinear_->setObjectName("partGeneralLinear");
    generalLinear_->addItem("—", QString());
    for (const auto& [cls, key] : {std::pair{"f", "ui.props.generalFine"}, std::pair{"m", "ui.props.generalMedium"},
                                   std::pair{"c", "ui.props.generalCoarse"}, std::pair{"v", "ui.props.generalVeryCoarse"}})
        generalLinear_->addItem(QString::fromUtf8(cls) + QString::fromUtf8(" — ") + txt(key), QString(cls));
    form->addRow(txt("ui.props.generalLinear"), generalLinear_);
    generalGeometric_ = new QComboBox;
    generalGeometric_->setObjectName("partGeneralGeometric");
    generalGeometric_->addItem("—", QString());
    for (const char* cls : {"H", "K", "L"}) generalGeometric_->addItem(cls, QString(cls));
    form->addRow(txt("ui.props.generalGeometric"), generalGeometric_);
    generalNote_ = new QLabel;
    generalNote_->setObjectName("partGeneralNote");
    generalNote_->setWordWrap(true);
    generalNote_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow("", generalNote_);
    for (QComboBox* c : {generalLinear_, generalGeometric_})
        connect(c, &QComboBox::activated, this, [this] { applyGeneralTolerances(); });
    {
        auto* title = new QLabel(txt("ui.props.elastic"));
        title->setFont(f);
        form->addRow(title);
        elastic_ = new QLabel;
        elastic_->setObjectName("partElastic");
        elastic_->setWordWrap(true);
        elastic_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        form->addRow(elastic_);
        auto* row = new QWidget;
        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 0, 0, 0);
        elasticMake_ = new QPushButton(txt("ui.props.elasticMake"));
        elasticMake_->setObjectName("partElasticMake");
        elasticRemove_ = new QPushButton(txt("ui.props.elasticRemove"));
        elasticRemove_->setObjectName("partElasticRemove");
        hl->addWidget(elasticMake_);
        hl->addWidget(elasticRemove_);
        hl->addStretch(1);
        form->addRow(row);
        connect(elasticMake_, &QPushButton::clicked, this, [this] {
            if (auto r = api_features::of(model_.session()).makeElastic(); !r) emit commandFailed(r.error());
        });
        connect(elasticRemove_, &QPushButton::clicked, this, [this] {
            if (auto r = api_features::of(model_.session()).setElastic(nullptr); !r) emit commandFailed(r.error());
        });
        fea_ = new QWidget;
        fea_->setObjectName("partElasticFea");
        auto* fl = new QFormLayout(fea_);
        fl->setContentsMargins(0, 0, 0, 0);
        fl->addRow(new QLabel(txt("ui.props.feaTitle")));
        feaFixed_ = new QLineEdit;
        feaFixed_->setObjectName("partElasticFeaFixed");
        feaAddFixed_ = new QPushButton(txt("ui.props.feaAddFixed"));
        feaAddFixed_->setObjectName("partElasticFeaAddFixed");
        auto* fixedRow = new QWidget;
        auto* fxl = new QHBoxLayout(fixedRow);
        fxl->setContentsMargins(0, 0, 0, 0);
        fxl->addWidget(feaFixed_, 1);
        fxl->addWidget(feaAddFixed_);
        fl->addRow(txt("ui.props.feaFixed"), fixedRow);
        feaLoaded_ = new QLineEdit;
        feaLoaded_->setObjectName("partElasticFeaLoaded");
        feaSetLoaded_ = new QPushButton(txt("ui.props.feaSetLoaded"));
        feaSetLoaded_->setObjectName("partElasticFeaSetLoaded");
        auto* loadRow = new QWidget;
        auto* ldl = new QHBoxLayout(loadRow);
        ldl->setContentsMargins(0, 0, 0, 0);
        ldl->addWidget(feaLoaded_, 1);
        ldl->addWidget(feaSetLoaded_);
        fl->addRow(txt("ui.props.feaLoaded"), loadRow);
        feaDirection_ = new QLineEdit("0; 0; -1");
        feaDirection_->setObjectName("partElasticFeaDirection");
        fl->addRow(txt("ui.props.feaDirection"), feaDirection_);
        auto* btnRow = new QWidget;
        auto* bl = new QHBoxLayout(btnRow);
        bl->setContentsMargins(0, 0, 0, 0);
        feaApply_ = new QPushButton(txt("ui.props.feaApply"));
        feaApply_->setObjectName("partElasticFeaApply");
        feaCompute_ = new QPushButton(txt("ui.props.feaCompute"));
        feaCompute_->setObjectName("partElasticCompute");
        bl->addWidget(feaApply_);
        bl->addWidget(feaCompute_);
        bl->addStretch(1);
        fl->addRow(btnRow);
        form->addRow(fea_);
        connect(feaAddFixed_, &QPushButton::clicked, this, [this] {
            if (face_.empty()) return emit message(txt("ui.props.feaSelectFace"), true);
            QStringList names = feaFixed_->text().split(';', Qt::SkipEmptyParts);
            for (auto& n : names) n = n.trimmed();
            if (!names.contains(QString::fromStdString(face_))) names << QString::fromStdString(face_);
            feaFixed_->setText(names.join("; "));
        });
        connect(feaSetLoaded_, &QPushButton::clicked, this, [this] {
            if (face_.empty()) return emit message(txt("ui.props.feaSelectFace"), true);
            feaLoaded_->setText(QString::fromStdString(face_));
        });
        connect(feaApply_, &QPushButton::clicked, this, [this] { applyFea(); });
        connect(feaCompute_, &QPushButton::clicked, this, [this] { computeStiffness(); });
    }
    faceRow_ = new QWidget;
    auto* fr = new QHBoxLayout(faceRow_);
    fr->setContentsMargins(0, 0, 0, 0);
    auto* fbar = new SwatchBar([this](const std::string& c) { setFaceColor(c); });
    fbar->setObjectName("faceSwatches");
    fr->addWidget(fbar);
    auto* reset = new QToolButton;
    reset->setObjectName("faceColorReset");
    reset->setText(txt("ui.props.reset"));
    fr->addWidget(reset);
    faceTitle_ = new QLabel(txt("ui.props.faceColor"));
    form->addRow(faceTitle_, faceRow_);
    faceTitle_->hide();
    faceRow_->hide();
    auto* massTitle = new QLabel(txt("ui.props.massProperties"));
    massTitle->setFont(f);
    form->addRow(massTitle);
    auto ro = [&](const char* name, const QString& label) {
        auto* l = new QLabel;
        l->setObjectName(name);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        form->addRow(label, l);
        return l;
    };
    volume_ = ro("massVolume", QString::fromUtf8(txt("ui.props.volumeMm")));
    area_ = ro("massArea", QString::fromUtf8(txt("ui.props.areaMm")));
    mass_ = ro("massMass", txt("ui.props.massKg"));
    centroid_ = ro("massCentroid", txt("ui.props.centerOfMassMm"));
    moments_ = ro("massMoments", QString::fromUtf8(txt("ui.props.principalMomentsKgMm")));
    weldMass_ = ro("weldMass", txt("ui.props.weldMetal"));
    form->setRowVisible(weldMass_, false);
    missing_ = new QLabel;
    missing_->setObjectName("assemblyMissingMaterial");
    form->addRow(missing_);
    missing_->hide();
    bodyCol->addStretch(1);

    head->onCloseRequested(this, [this] { accepted(); });
    connect(name_, &QLineEdit::editingFinished, this, [this] {
        if (!fieldsLive()) return;
        auto& s = model_.session();
        const auto d = api::core(s).document().document;
        if (name_->text().trimmed().toStdString() == d->active().name()) return;
        auto r = api_elements::of(s).renameElement(d->active().id(), name_->text().toStdString());
        if (!r) emit commandFailed(r.error());
    });
    connect(designation_, &QLineEdit::editingFinished, this, [this] {
        if (!fieldsLive()) return;
        auto& s = model_.session();
        const auto d = api::core(s).document().document;
        const std::string t = designation_->text().trimmed().toStdString();
        if (t == d->active().designation().value_or(std::string())) return;
        auto r = api_elements::of(s).setElementProperties(d->active().id(), Json{{"designation", t.empty() ? Json(nullptr) : Json(t)}});
        if (!r) emit commandFailed(r.error());
    });
    connect(material_, &QComboBox::activated, this, [this](int i) { applyMaterialIndex(i); });
    connect(sheetStock_, &QComboBox::activated, this, [this](int i) {
        auto& s = model_.session();
        const QString id = sheetStock_->itemData(i).toString();
        auto r = api_elements::of(s).setElementProperties(api::core(s).document().document->active().id(),
                                                      Json{{"sheetStock", id.isEmpty() ? Json(nullptr) : Json{{"product", id.toStdString()}}}});
        if (!r) emit commandFailed(r.error());
    });
    connect(assign, &QPushButton::clicked, this, &PropertiesPanel::applyOwnMaterial);
    connect(byMaterial, &QToolButton::clicked, this, [this] { setPartColor(std::nullopt); });
    connect(colorHex_, &QLineEdit::editingFinished, this, [this] {
        if (!fieldsLive()) return;
        const QString t = colorHex_->text().trimmed().toUpper();
        if (t.isEmpty()) return;
        setPartColor(t.toStdString());
    });
    connect(reset, &QToolButton::clicked, this, [this] { setFaceColor(std::nullopt); });
}

void PropertiesPanel::setInstanceColor(const std::optional<std::string>& c) {
    if (loading_ || instance_.empty()) return;
    auto& s = model_.session();
    const auto d = api::core(s).document().document;
    if (auto r = api_assembly::of(s).setInstanceColor(instance_, c); !r) emit commandFailed(r.error());
}

void PropertiesPanel::openInstanceColorDialog() {
    for (auto* open : findChildren<QColorDialog*>("instanceColorDialog"))
        if (open->isVisible()) {
            open->raise();
            open->activateWindow();
            return;
        }
    auto* dlg = new QColorDialog(this);
    dlg->setObjectName("instanceColorDialog");
    dlg->setOption(QColorDialog::DontUseNativeDialog);
    dlg->setWindowTitle(txt("ui.props.instanceColor"));
    const QColor current(instColorHex_->text().trimmed());
    dlg->setCurrentColor(current.isValid() ? current : COLOR_BODY.color);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    connect(dlg, &QColorDialog::colorSelected, this, [this](const QColor& c) {
        if (!c.isValid()) return;
        instColorHex_->setText(c.name(QColor::HexRgb).toUpper());
        setInstanceColor(instColorHex_->text().toStdString());
    });
    dlg->setModal(false);
    dlg->show();
}

void PropertiesPanel::openColorDialog() {
    for (auto* open : findChildren<QColorDialog*>("partColorDialog"))
        if (open->isVisible()) {
            open->raise();
            open->activateWindow();
            return;
        }
    auto* dlg = new QColorDialog(this);
    dlg->setObjectName("partColorDialog");
    dlg->setOption(QColorDialog::DontUseNativeDialog);
    dlg->setWindowTitle(txt("ui.props.partColor"));
    const QColor current(colorHex_->text().trimmed());
    dlg->setCurrentColor(current.isValid() ? current : COLOR_BODY.color);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    connect(dlg, &QColorDialog::colorSelected, this, [this](const QColor& c) {
        if (!c.isValid()) return;
        colorHex_->setText(c.name(QColor::HexRgb).toUpper());
        setPartColor(colorHex_->text().toStdString());
    });
    dlg->setModal(false);
    dlg->show();
}

void PropertiesPanel::showEvent(QShowEvent* e) {
    live_ = true;
    QWidget::showEvent(e);
}

void PropertiesPanel::hideEvent(QHideEvent* e) {
    if (live_)
        if (auto* f = qobject_cast<QLineEdit*>(QApplication::focusWidget()); f && isAncestorOf(f)) emit f->editingFinished();
    live_ = false;
    QWidget::hideEvent(e);
}

void PropertiesPanel::refresh() {
    loading_ = true;
    {
        auto& s = model_.session();
        const auto d = api::core(s).document().document;
        const doc::Instance* in = nullptr;
        if (!instance_.empty() && d->active().isAssembly())
            for (const auto& x : d->active().instances())
                if (x.id() == instance_) in = &x;
        if (!in) instance_.clear();
        formBox_->setVisible(!in);
        instBox_->setVisible(in != nullptr);
        if (in) {
            faceTitle_->hide();
            faceRow_->hide();
            instName_->setText(QString::fromStdString(in->name()));
            const int ei = d->elementIndex(in->refElement());
            const doc::LibraryPart* lp = api_assembly::of(s).instanceLibraryPart(in->id());
            instOpen_->setText(lp ? txt("ui.library.replaceDots") : txt("ui.props.openObject"));
            instObject_->setText(lp ? QString::fromStdString(api_library::of(s).libraryText(lp->title))
                                    : in->refFile().empty() && ei >= 0 ? QString::fromStdString(d->elements()[size_t(ei)].name())
                                                                     : QString::fromStdString(in->refFile()));
            const QString dash = QString::fromUtf8("—");
            if (auto inf = api_assembly::of(s).instanceInfo(in->id())) {
                instDesignation_->setText(inf->designation ? QString::fromStdString(*inf->designation) : dash);
                instMaterial_->setText(inf->material ? QString::fromStdString(api_library::of(s).libraryText(*inf->material)) : dash);
                instMass_->setText(inf->mass ? formatNumber(*inf->mass) : dash);
            } else {
                instDesignation_->setText(dash), instMaterial_->setText(dash), instMass_->setText(dash);
            }
            instFixed_->setChecked(in->fixed());
            instHidden_->setChecked(in->hidden());
            instSuppressed_->setChecked(in->suppressed());
            instTransparent_->setChecked(in->transparent());
            instNoSection_->setVisible(lp != nullptr);
            if (auto* fl = qobject_cast<QFormLayout*>(instNoSection_->parentWidget() ? instNoSection_->parentWidget()->layout() : nullptr))
                fl->setRowVisible(instNoSection_, lp != nullptr);
            instNoSection_->setChecked(api_library::partsOf(s).libraryNoSection(in->id()).value_or(false));
            instColorHex_->setText(in->color() ? QString::fromStdString(*in->color()) : QString());
            refreshInstanceVariables();
            refreshInstanceElastic(in->id());
            refreshAppearance();
            loading_ = false;
            return;
        }
    }
    auto& s = model_.session();
    const auto d = api::core(s).document().document;
    const auto& el = d->active();
    name_->setText(QString::fromStdString(el.name()));
    designation_->setText(QString::fromStdString(el.designation().value_or(std::string())));
    transparent_->setChecked(el.transparent());
    noSection_->setChecked(el.noSection());
    {
        const Json g = el.generalTolerances() && el.generalTolerances()->is_object() ? *el.generalTolerances() : Json::object();
        const std::string lin = g.value("linear", std::string()), geo = g.value("geometric", std::string());
        generalLinear_->setCurrentIndex(std::max(0, generalLinear_->findData(QString::fromStdString(lin))));
        generalGeometric_->setCurrentIndex(std::max(0, generalGeometric_->findData(QString::fromStdString(geo))));
        generalNote_->setText(QString::fromStdString(api_annotations::Annotations::generalToleranceNote(lin, geo)));
    }
    refreshElastic();
    material_->clear();
    material_->addItem(QString::fromUtf8(txt("ui.props.notSet")), QString());
    const MaterialTexts mtr = materialTexts(model_.session());
    const MaterialChoice choice = materialChoice(api_library::Catalogs::materialLibrary(), el.material(), mtr);
    for (const auto& [name, data] : choice.items) {
        material_->addItem(QString::fromStdString(name), QString::fromStdString(data));
        for (const auto& m : api_library::Catalogs::materialLibrary()["materials"])
            if (m["id"] == data) {
                const std::string tip = materialTooltip(m, mtr);
                if (!tip.empty()) material_->setItemData(material_->count() - 1, QString::fromStdString(tip), Qt::ToolTipRole);
            }
    }
    const int current = choice.current;
    material_->addItem(QString::fromUtf8(txt("ui.props.custom")), QString("__own__"));
    material_->setCurrentIndex(current);
    const std::optional<std::string> analog = el.material() ? regen::materialStrengthAnalog(*el.material()) : std::nullopt;
    auto* approx = findChild<QLabel*>("partMaterialApproximate");
    approx->setText(analog ? text("ui.props.materialApproximate", {{"analog", QString::fromStdString(mtr.text ? mtr.text(*analog) : *analog)}}) : QString());
    colorHex_->setText(QString::fromStdString(el.color().value_or(std::string())));
    const bool sheetPart = el.kind() == "part" && el.sheetMetal().value_or(std::any_of(el.features().begin(), el.features().end(), [](const doc::FeaturePtr& f) {
                               return f->type() == doc::FeatureType::SheetMetal;
                           }));
    sheetStock_->clear();
    sheetStock_->addItem(QString::fromUtf8(txt("ui.props.notSet")), QString());
    for (const auto& p : api_library::Catalogs::sheetStock()["products"])
        sheetStock_->addItem(QString::fromStdString(p["name"].get<std::string>() + " " + p["standard"].get<std::string>()),
                             QString::fromStdString(p["id"].get<std::string>()));
    const std::string stockId = el.sheetStock() && el.sheetStock()->contains("product") ? (*el.sheetStock())["product"].get<std::string>() : std::string();
    sheetStock_->setCurrentIndex(std::max(0, sheetStock_->findData(QString::fromStdString(stockId))));
    QString stockText;
    if (sheetPart && !stockId.empty())
        if (auto info = api_library::of(s).partStockInfo(el.id())) {
            stockText = QString::fromStdString((*info)["designation"].get<std::string>());
            if (stockText.isEmpty() && info->contains("thickness"))
                for (const auto& p : api_library::Catalogs::sheetStock()["products"])
                    if (p["id"] == stockId)
                        stockText = text("ui.props.stockThickness", {{"t", formatNumber((*info)["thickness"].get<double>())},
                                                                     {"standard", QString::fromStdString(p["standard"].get<std::string>())}});
        }
    stockDesignation_->setText(stockText);
    form_->setRowVisible(sheetStock_, sheetPart);
    form_->setRowVisible(stockDesignation_, sheetPart);
    const bool asmEl = el.isAssembly();
    for (QWidget* w : {static_cast<QWidget*>(material_), colorRow_, colorHex_->parentWidget(), static_cast<QWidget*>(transparent_)})
        form_->setRowVisible(w, !asmEl);
    form_->setRowVisible(approx, !asmEl && analog.has_value());
    form_->setRowVisible(noSection_, !asmEl);
    for (QWidget* w : {static_cast<QWidget*>(generalLinear_), static_cast<QWidget*>(generalGeometric_), static_cast<QWidget*>(generalNote_)})
        form_->setRowVisible(w, !asmEl);
    if (asmEl) ownBox_->hide();
    missing_->setVisible(false);
    form_->setRowVisible(weldMass_, false);
    if (asmEl) {
        if (auto am = busyRun("assemblyMassProperties", [&] { return api_assembly::of(s).assemblyMassProperties(); })) {
            const auto& mp = am->props;
            volume_->setText(fmt(mp.volume));
            area_->setText(fmt(mp.area));
            mass_->setText(mp.mass ? fmt(*mp.mass) : QString::fromUtf8("—"));
            centroid_->setText(QString("%1; %2; %3").arg(fmt(mp.centroid.x())).arg(fmt(mp.centroid.y())).arg(fmt(mp.centroid.z())));
            moments_->setText(mp.mass ? QString("%1; %2; %3").arg(fmt(mp.principalMoments[0])).arg(fmt(mp.principalMoments[1])).arg(fmt(mp.principalMoments[2]))
                                      : QString::fromUtf8("—"));
            if (am->welds > 0) {
                weldMass_->setText(am->weldMass ? fmt(*am->weldMass) + " " + QString::fromUtf8(txt("ui.props.kg"))
                                                : fmt(am->weldVolume) + " " + QString::fromUtf8(txt("ui.props.mm3")));
                form_->setRowVisible(weldMass_, true);
            }
            if (am->missingMaterial > 0) {
                missing_->setText(QString(txt("ui.props.noMaterialN")).arg(am->missingMaterial));
                missing_->setVisible(true);
            }
        }
        refreshAppearance();
        loading_ = false;
        return;
    }
    if (auto mp = busyRun("massProperties", [&] { return api_geometry::of(s).massProperties(api::StateRef::final()); })) {
        volume_->setText(fmt(mp->volume));
        area_->setText(fmt(mp->area));
        mass_->setText(mp->mass ? fmt(*mp->mass) : QString::fromUtf8("—"));
        centroid_->setText(QString("%1; %2; %3").arg(fmt(mp->centroid.x())).arg(fmt(mp->centroid.y())).arg(fmt(mp->centroid.z())));
        if (mp->density)
            moments_->setText(QString("%1; %2; %3")
                                  .arg(fmt(mp->principalMoments[0] * *mp->density))
                                  .arg(fmt(mp->principalMoments[1] * *mp->density))
                                  .arg(fmt(mp->principalMoments[2] * *mp->density)));
        else
            moments_->setText(QString::fromUtf8("—"));
    }
    refreshAppearance();
    loading_ = false;
}

void PropertiesPanel::refreshAppearance() {
    if (!instance_.empty() && !formBox_->isVisibleTo(this)) {
        api_appearance::AppearanceTarget t;
        t.instance = instance_;
        instAppearance_->setTarget(t);
    } else if (formBox_->isVisibleTo(this) && partAppearance_) {
        const auto doc = api::core(model_.session()).document().document;
        const doc::Element& el = doc->active();
        partAppearance_->setVisible(el.kind() == "part" || el.isBody());
        api_appearance::AppearanceTarget t;
        t.face = face_;
        if (partAppearance_->isVisibleTo(this)) partAppearance_->setTarget(t);
    }
}

void PropertiesPanel::setFace(const std::string& face) {
    face_ = face;
    faceTitle_->setVisible(!face.empty());
    faceRow_->setVisible(!face.empty());
    if (partAppearance_ && instance_.empty()) {
        api_appearance::AppearanceTarget t;
        t.face = face;
        partAppearance_->setTarget(t);
    }
}

namespace {
std::string shown(const std::function<std::string(const std::string&)>& f, const std::string& t) { return f ? f(t) : t; }
}

MaterialTexts materialTexts(const api::Session& s) {
    return {[&s](const std::string& t) { return api_library::of(s).libraryText(t); },
            [&s](const std::string& t) { return api_library::of(s).libraryStandardText(t); }};
}

MaterialChoice materialChoice(const Json& library, const std::optional<Json>& material, const MaterialTexts& tr) {
    MaterialChoice out;
    for (const auto& m : library["materials"]) {
        out.items.emplace_back(shown(tr.text, m["name"].get<std::string>()), m["id"].get<std::string>());
        if (material && material->contains("id") && (*material)["id"] == m["id"]) out.current = int(out.items.size());
    }
    if (material && out.current == 0) {
        out.items.emplace_back(shown(tr.text, (*material)["name"].get<std::string>()), "__current__");
        out.current = int(out.items.size());
    }
    return out;
}

std::string materialTooltip(const Json& record, const MaterialTexts& tr) {
    std::string out = record.value("standard", std::string());
    if (!out.empty()) out = shown(tr.standard, out);
    if (const auto analog = regen::materialStrengthAnalog(record)) {
        if (!out.empty()) out += "\n";
        out += text("ui.props.materialApproximate", {{"analog", QString::fromStdString(shown(tr.text, *analog))}}).toStdString();
    }
    const auto it = record.find("analogs");
    if (it == record.end() || !it->is_array() || it->empty()) return out;
    if (!out.empty()) out += "\n";
    out += txt("ui.props.materialAnalogs");
    for (const auto& a : *it) {
        std::string head = a.value("standard", std::string());
        if (!head.empty()) head = shown(tr.standard, head);
        if (head.empty()) {
            const std::string sys = a.value("system", std::string());
            if (sys == "gost") head = txt("ui.props.systemGost");
            else
                for (char c : sys) head += char(std::toupper(static_cast<unsigned char>(c)));
        }
        out += "\n" + head + " " + a.value("grade", std::string());
        const std::string note = a.value("note", std::string());
        if (!note.empty()) out += " (" + shown(tr.text, note) + ")";
    }
    return out;
}

void PropertiesPanel::applyGeneralTolerances() {
    if (!fieldsLive()) return;
    auto& s = model_.session();
    Json g = Json::object();
    if (const QString l = generalLinear_->currentData().toString(); !l.isEmpty()) g["linear"] = l.toStdString();
    if (const QString c = generalGeometric_->currentData().toString(); !c.isEmpty()) g["geometric"] = c.toStdString();
    const Json v = g.empty() ? Json(nullptr) : g;
    const auto d = api::core(s).document().document;
    generalNote_->setText(QString::fromStdString(api_annotations::Annotations::generalToleranceNote(g.value("linear", std::string()), g.value("geometric", std::string()))));
    if (d->active().generalTolerances().value_or(Json(nullptr)) == v) return;
    if (auto r = api_elements::of(s).setElementProperties(api::core(s).activeElement(), Json{{"generalTolerances", v}}); !r) emit commandFailed(r.error());
}

void PropertiesPanel::applyMaterialIndex(int index) {
    const QString id = material_->itemData(index).toString();
    if (id == "__own__") {
        ownBox_->show();
        return;
    }
    ownBox_->hide();
    if (id == "__current__") return;
    auto& s = model_.session();
    const auto d = api::core(s).document().document;
    Json mat = nullptr;
    for (const auto& m : api_library::Catalogs::materialLibrary()["materials"])
        if (QString::fromStdString(m["id"].get<std::string>()) == id) mat = api_library::Catalogs::documentMaterial(m);
    auto r = api_elements::of(s).setElementProperties(d->active().id(), Json{{"material", mat}});
    if (!r) emit commandFailed(r.error());
}

void PropertiesPanel::applyOwnMaterial() {
    auto num = [](QLineEdit* e, bool& ok) {
        const auto v = parseDecimal(e->text());
        ok = v.has_value();
        return v.value_or(0);
    };
    bool ok1 = false, ok2 = false, ok3 = false, ok4 = false, ok5 = true;
    const double rho = num(ownDensity_, ok1), E = num(ownE_, ok2), nu = num(ownNu_, ok3), su = num(ownUltimate_, ok4);
    Json yield = nullptr;
    if (!ownYield_->text().trimmed().isEmpty()) yield = num(ownYield_, ok5);
    auto& s = model_.session();
    const auto d = api::core(s).document().document;
    if (!ok1 || !ok2 || !ok3 || !ok4 || !ok5) {
        emit message(txt("ui.props.materialPropertiesMustBeNumbers"), true);
        return;
    }
    Json mat = {{"name", ownName_->text().trimmed().toStdString()}, {"density", rho}, {"youngModulus", E}, {"poisson", nu},
                     {"yieldStrength", yield}, {"tensileStrength", su}, {"color", "#8C8F93"}};
    if (const QString h = ownHatch_->currentData().toString(); h != "metal") mat["hatch"] = h.toStdString();
    auto r = api_elements::of(s).setElementProperties(d->active().id(), Json{{"material", mat}});
    if (!r) emit commandFailed(r.error());
    else ownBox_->hide();
}

void PropertiesPanel::setPartColor(const std::optional<std::string>& c) {
    auto& s = model_.session();
    const auto d = api::core(s).document().document;
    auto r = api_elements::of(s).setElementProperties(d->active().id(), Json{{"color", c ? Json(*c) : Json(nullptr)}});
    if (!r) emit commandFailed(r.error());
}

void PropertiesPanel::setFaceColor(const std::optional<std::string>& c) {
    if (face_.empty()) return;
    auto& s = model_.session();
    auto r = api_elements::of(s).setFaceColor(face_, c);
    if (!r) emit commandFailed(r.error());
}

}

namespace construe::app {

namespace {

std::string instanceVariablesKey(const std::string& instance, const std::string& language, const api::InstanceVariables& iv) {
    std::string key = instance + "|" + iv.qualifier + "|" + language;
    for (const auto& t : iv.tables) {
        key += "|t" + t.id + ":" + t.active;
        for (const auto& r : t.variants) key += "," + r.name;
    }
    for (const auto& v : iv.variables) key += "|v" + v.id + ":" + v.name + ":" + v.expr + ":" + v.comment.value_or("");
    return key;
}

}

void PropertiesPanel::refreshInstanceVariables() {
    auto& s = model_.session();
    auto iv = api_variables::of(s).instanceVariables(instance_);
    if (!iv || iv->variables.empty()) {
        instVars_->hide();
        instVarsKey_.clear();
        return;
    }
    instVars_->show();
    const bool lib = api_assembly::of(s).instanceLibraryPart(instance_) != nullptr;
    auto libText = [&](const std::string& t) { return QString::fromStdString(lib ? api_library::of(s).libraryText(t) : t); };
    const std::string key = instanceVariablesKey(instance_, api_library::of(s).libraryLanguage(), *iv);
    if (key != instVarsKey_) {
        instVarsKey_ = key;
        while (instVarsForm_->rowCount() > 0) instVarsForm_->removeRow(0);
        variantBoxes_.clear();
        overrideEdits_.clear();
        valueLabels_.clear();
        instQualifier_ = new QLabel(text("ui.variant.qualifier", {{"name", QString::fromStdString(iv->qualifier)}}));
        instQualifier_->setObjectName("instanceQualifier");
        instQualifier_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        instVarsForm_->addRow(instQualifier_);
        for (const auto& t : iv->tables) {
            auto* box = new QComboBox;
            box->setObjectName(QString::fromStdString("instanceVariant_" + t.id));
            box->addItem(text("ui.variant.instanceDefault", {{"name", QString::fromStdString(t.active)}}), QString());
            for (const auto& r : t.variants) box->addItem(QString::fromStdString(r.name), QString::fromStdString(r.name));
            connect(box, &QComboBox::activated, this, [this](int) {
                if (!loading_) applyInstanceVariables();
            });
            instVarsForm_->addRow(lib && t.name == library::LIB_SIZES_TABLE_NAME ? text("ui.library.sizesTable") : QString::fromStdString(t.name), box);
            variantBoxes_[t.id] = box;
        }
        for (const auto& v : iv->variables) {
            auto* row = new QWidget;
            auto* h = new QHBoxLayout(row);
            h->setContentsMargins(0, 0, 0, 0);
            auto* edit = new QLineEdit;
            edit->setObjectName(QString::fromStdString("instanceOverride_" + v.name));
            edit->setPlaceholderText(QString::fromStdString(v.expr));
            if (iv->standard.count(v.id)) {
                edit->setReadOnly(true);
                edit->setEnabled(false);
                edit->setPlaceholderText(text("ui.library.byStandard"));
            }
            auto* val = new QLabel;
            val->setObjectName(QString::fromStdString("instanceValue_" + v.name));
            val->setMinimumWidth(60);
            h->addWidget(edit, 1);
            h->addWidget(val);
            auto* label = new QLabel(QString::fromStdString(v.name));
            if (v.comment) {
                label->setToolTip(libText(*v.comment));
                edit->setToolTip(libText(*v.comment));
            }
            connect(edit, &QLineEdit::editingFinished, this, [this] {
                if (fieldsLive()) applyInstanceVariables();
            });
            instVarsForm_->addRow(label, row);
            overrideEdits_[v.id] = edit;
            valueLabels_[v.id] = val;
        }
    }
    for (auto& [tid, box] : variantBoxes_) {
        QString row;
        for (const auto& r : iv->variantRows)
            if (r.table == tid) row = QString::fromStdString(r.row);
        const int i = box->findData(row);
        box->setCurrentIndex(i < 0 ? 0 : i);
    }
    const auto vars = api_variables::of(s).variableValues();
    const auto units = api_variables::of(s).units();
    for (const auto& v : iv->variables) {
        QLineEdit* edit = overrideEdits_[v.id];
        QString formula;
        for (const auto& o : iv->overrides)
            if (o.variable == v.id) formula = QString::fromStdString(o.expr);
        if (!edit->hasFocus()) edit->setText(formula);
        QLabel* val = valueLabels_[v.id];
        const expr::VariableEntry* e = vars.find(iv->qualifier + "." + v.name);
        val->setToolTip(QString());
        if (e && e->isString()) {
            val->setText(QString::fromStdString(e->text));
        } else if (e && e->value.ok()) {
            val->setText(QString::fromStdString(expr::format(*e->value, units, UI_DECIMALS)));
        } else {
            val->setText(QString::fromUtf8("ⓧ"));
            if (e) val->setToolTip(errorText(e->value.error(), api::core(s).document().document.get()));
        }
    }
}

void PropertiesPanel::applyInstanceVariables() {
    if (instance_.empty()) return;
    const auto iv = api_variables::of(model_.session()).instanceVariables(instance_);
    if (!iv || instanceVariablesKey(instance_, api_library::of(model_.session()).libraryLanguage(), *iv) != instVarsKey_) return;
    std::vector<doc::Instance::VariantRow> rows;
    for (const auto& [tid, box] : variantBoxes_)
        if (const QString r = box->currentData().toString(); !r.isEmpty()) rows.push_back({tid, r.toStdString()});
    std::vector<doc::Instance::Override> overrides;
    for (const auto& [vid, edit] : overrideEdits_) {
        const std::string t = normalizeExprInput(edit->text());
        if (!t.empty()) overrides.push_back({vid, t});
    }
    auto& s = model_.session();
    const auto d = api::core(s).document().document;
    for (const auto& in : d->active().instances())
        if (in.id() == instance_ && in.variantRows() == rows && in.overrides() == overrides) return;
    if (auto r = api_variables::of(s).setInstanceVariables(instance_, rows, overrides); !r) emit commandFailed(r.error());
}

namespace {

QString jnum(const Json& j, const char* key) {
    return j.contains(key) && j[key].is_number() ? formatNumber(j[key].get<double>()) : QString::fromUtf8("—");
}

QString messageText(const Json& m) {
    std::map<std::string, QString> sub;
    if (m.contains("params"))
        for (auto it = m["params"].begin(); it != m["params"].end(); ++it)
            sub[it.key()] = it.value().is_number() ? formatNumber(it.value().get<double>())
                                                   : QString::fromStdString(it.value().is_string() ? it.value().get<std::string>() : it.value().dump());
    return text("error." + m.value("code", std::string()), sub);
}

}

void PropertiesPanel::refreshElastic() {
    if (!elastic_) return;
    auto& s = model_.session();
    const auto d = api::core(s).document().document;
    const bool part = d->active().kind() == "part";
    const bool has = part && d->active().elastic().has_value();
    elasticMake_->setVisible(part && !has);
    elasticRemove_->setVisible(has);
    const bool fea = has && d->active().elastic()->value("kind", std::string()) == "fea";
    fea_->setVisible(part && (!has || fea));
    feaCompute_->setEnabled(fea);
    if (fea) {
        const Json f = d->active().elastic()->value("fea", Json::object());
        QStringList fixed;
        for (const auto& n : f.value("fixed", Json::array())) fixed << QString::fromStdString(n.get<std::string>());
        if (!feaFixed_->hasFocus()) feaFixed_->setText(fixed.join("; "));
        if (!feaLoaded_->hasFocus()) feaLoaded_->setText(QString::fromStdString(f.value("loaded", std::string())));
        QStringList dir;
        for (const auto& x : f.value("direction", Json::array())) dir << QString::number(x.get<double>());
        if (!feaDirection_->hasFocus() && dir.size() == 3) feaDirection_->setText(dir.join("; "));
    }
    if (!has) {
        elastic_->setText(part ? txt("ui.props.elasticNone") : QString());
        return;
    }
    auto r = api_features::of(s).elasticResult();
    if (!r || r->is_null()) {
        elastic_->setText(QString::fromStdString(d->active().elastic()->value("kind", std::string())));
        return;
    }
    const Json& j = *r;
    QStringList lines;
    lines << txt((std::string("ui.elastic.kind.") + j["params"].value("kind", std::string("compression"))).c_str());
    if (j.contains("spring")) {
        const Json& sp = j["spring"];
        lines << text("ui.elastic.spring", {{"c", jnum(sp, "c")}, {"free", jnum(sp, "free")}, {"limit", jnum(sp, "limitValue")},
                                            {"force", jnum(sp, "F3")}});
        QStringList failed;
        for (const auto& c : sp.value("checks", Json::array()))
            if (!c.value("ok", true)) failed << QString::fromStdString(c.value("code", std::string()));
        if (!failed.isEmpty()) lines << text("ui.elastic.checksFailed", {{"codes", failed.join(", ")}});
    }
    if (j.contains("current"))
        lines << text("ui.elastic.state", {{"state", QString::fromStdString(j.value("state", std::string()))}, {"value", jnum(j["current"], "value")},
                                           {"deformation", jnum(j["current"], "deformation")}, {"force", jnum(j["current"], "force")},
                                           {"stress", jnum(j["current"], "stress")}});
    for (const auto& m : j.value("messages", Json::array())) lines << messageText(m);
    elastic_->setText(lines.join("\n"));
}

void PropertiesPanel::applyFea() {
    const auto d = api::core(model_.session()).document().document;
    Json fixed = Json::array();
    for (const QString& n : feaFixed_->text().split(';', Qt::SkipEmptyParts))
        if (!n.trimmed().isEmpty()) fixed.push_back(n.trimmed().toStdString());
    const std::string loaded = feaLoaded_->text().trimmed().toStdString();
    const QStringList xyz = feaDirection_->text().split(';');
    Json dir = Json::array();
    bool ok = xyz.size() == 3;
    for (const QString& v : xyz) {
        bool num = false;
        const double x = v.trimmed().toDouble(&num);
        ok = ok && num;
        dir.push_back(x);
    }
    if (fixed.empty() || loaded.empty() || !ok) return emit message(txt("ui.props.feaIncomplete"), true);
    Json field = d->active().elastic() && d->active().elastic()->value("kind", std::string()) == "fea" ? *d->active().elastic()
                                                                                                        : Json{{"kind", "fea"}};
    Json fea = field.value("fea", Json::object());
    fea["fixed"] = fixed;
    fea["loaded"] = loaded;
    fea["direction"] = dir;
    field["fea"] = fea;
    if (auto r = api_features::of(model_.session()).setElastic(field); !r) emit commandFailed(r.error());
}

void PropertiesPanel::computeStiffness() {
    auto r = api_analysis::of(model_.session()).computeStiffness();
    if (!r) return emit commandFailed(r.error());
    emit message(text("ui.props.feaComputed", {{"c", jnum(*r, "stiffness")}, {"stress", jnum(*r, "stressPerForce")}}), false);
    emit showStudy(QString::fromStdString((*r)["study"].get<std::string>()));
}

void PropertiesPanel::refreshInstanceElastic(const std::string& instance) {
    if (!instElastic_) return;
    auto& s = model_.session();
    Json row;
    if (auto t = api_assembly::of(s).elasticElements())
        for (const auto& r : *t)
            if (r.value("instance", std::string()) == instance && r.value("path", std::string()) == instance) row = r;
    const bool elastic = !row.is_null();
    instElastic_->setVisible(elastic);
    instFlexBox_->setVisible(elastic);
    instElasticWarning_->setVisible(false);
    if (!elastic) return;
    instElastic_->setText(text("ui.flex.state", {{"state", QString::fromStdString(row.value("state", std::string()))}, {"value", jnum(row, "value")},
                                                 {"deformation", jnum(row, "deformation")}, {"force", jnum(row, "force")},
                                                 {"stress", jnum(row, "stress")}, {"margin", jnum(row, "margin")}}));
    QStringList warnings;
    for (const auto& m : row.value("messages", Json::array())) warnings << messageText(m);
    instElasticWarning_->setText(warnings.join("\n"));
    instElasticWarning_->setVisible(!warnings.isEmpty());
    const Json flex = row.contains("flex") && row["flex"].is_object() ? row["flex"] : Json::object();
    std::string mode = "none";
    if (flex.contains("measure")) mode = "measure";
    else if (flex.contains("fixed")) mode = "fixed";
    else if (flex.contains("free")) mode = "free";
    instFlexMode_->setCurrentIndex(std::max(0, instFlexMode_->findData(QString::fromStdString(mode))));
    const Json m = flex.contains("measure") && flex["measure"].is_object() ? flex["measure"] : Json::object();
    instFlexA_->setText(QString::fromStdString(m.value("a", std::string())));
    instFlexB_->setText(QString::fromStdString(m.value("b", std::string())));
    instFlexKind_->setCurrentIndex(std::max(0, instFlexKind_->findData(QString::fromStdString(m.value("kind", std::string("distance"))))));
    instFlexValue_->setText(QString::fromStdString(flex.contains("fixed") && flex["fixed"].is_string() ? flex["fixed"].get<std::string>() : std::string()));
}

void PropertiesPanel::applyInstanceFlex() {
    if (instance_.empty()) return;
    const std::string mode = instFlexMode_->currentData().toString().toStdString();
    Json flex;
    if (mode == "measure")
        flex = {{"measure", {{"a", instFlexA_->text().trimmed().toStdString()}, {"b", instFlexB_->text().trimmed().toStdString()},
                             {"kind", instFlexKind_->currentData().toString().toStdString()}}}};
    else if (mode == "fixed") flex = {{"fixed", instFlexValue_->text().trimmed().toStdString()}};
    else if (mode == "free") flex = {{"free", true}};
    if (auto r = api_assembly::of(model_.session()).setInstanceFlex(instance_, flex); !r) emit commandFailed(r.error());
}

}
