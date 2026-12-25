// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/dim_manipulator.h"
#include "app_features/widgets.h"
#include "app_features/feature_panel.h"
#include "base_util/number_format.h"
#include "api_library/thread_tolerance.h"
#include "app_widgets/decimal_input.h"
#include "app_widgets/flip_button.h"

#include <QStandardItemModel>

#include "app_features/panel_model.h"
#include "app_widgets/captions.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "api_library/catalogs.h"
#include "api_variables/variables.h"
#include "api_features/features.h"
#include "api_geometry/geometry.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QHBoxLayout>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace construe::app {

namespace {
constexpr double HOLE_DEFAULT_DEPTH_MM = 10;
}

ThreadPanel::ThreadPanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.common.thread"), parent, Profiles::Hidden) {
    setObjectName("threadPanel");
    faceLabel_ = addSelectionField("threadFace", txt("ui.common.face"), txt("ui.feature.selectACylindricalFace"), [this](int) {
        face_.clear();
        refit();
    });
    faceLabel_->setRequired(true);
    faceItems_ = faceLabel_->items();
    system_ = new QComboBox;
    system_->setObjectName("threadSystem");
    form_->addRow(txt("ui.thread.system"), system_);
    designation_ = new QComboBox;
    designation_->setObjectName("threadDesignation");
    form_->addRow(txt("ui.common.designation"), designation_);
    custom_ = new QCheckBox(txt("ui.feature.customThread"));
    custom_->setObjectName("threadCustom");
    custom_->setToolTip(txt("ui.feature.customThreadPitchAndProfile"));
    form_->addRow(custom_);
    auto exprRow = [&](const char* name, const char* param, ExprField*& field) {
        auto* w = new QWidget;
        auto* r = new QHBoxLayout(w);
        r->setContentsMargins(0, 0, 0, 0);
        field = newPlainDimensionField(param);
        field->widget()->setObjectName(name);
        r->addWidget(dimRow(field->widget()), 1);
        connect(field->widget(), &QLineEdit::textEdited, this, &ThreadPanel::changed);
        return w;
    };
    auto* pw = exprRow("threadPitch", "pitch", pitch_);
    form_->addRow(txt("ui.common.pitch"), pw);
    pitchLabel_ = form_->labelForField(pw);
    auto* hw = exprRow("threadHeight", "height", height_);
    height_->setAllowEmpty(true);
    height_->widget()->setPlaceholderText(txt("ui.feature.perIso681"));
    form_->addRow(txt("ui.feature.profileHeight"), hw);
    heightLabel_ = form_->labelForField(hw);
    connect(custom_, &QCheckBox::toggled, this, &ThreadPanel::changed);
    byExprBox_ = new QCheckBox(txt("ui.feature.threadByExpression"));
    byExprBox_->setObjectName("threadByExpression");
    form_->addRow(byExprBox_);
    auto exprField = [&](const char* name, const char* param, ExprField*& field) {
        auto* w = new QWidget;
        auto* r = new QHBoxLayout(w);
        r->setContentsMargins(0, 0, 0, 0);
        field = newPlainDimensionField(param);
        field->widget()->setObjectName(name);
        r->addWidget(dimRow(field->widget()), 1);
        connect(field->widget(), &QLineEdit::textEdited, this, &ThreadPanel::changed);
        return w;
    };
    auto* dw = exprField("threadExprDiameter", "diameter", exprDiameter_);
    form_->addRow(txt("ui.feature.nominalDiameter"), dw);
    exprDiameterLabel_ = form_->labelForField(dw);
    auto* ew = exprField("threadExprPitch", "pitch", exprPitch_);
    exprPitch_->setAllowEmpty(true);
    exprPitch_->widget()->setPlaceholderText(txt("ui.thread.coarsePitch"));
    form_->addRow(txt("ui.common.pitch"), ew);
    exprPitchLabel_ = form_->labelForField(ew);
    connect(byExprBox_, &QCheckBox::toggled, this, [this](bool on) {
        if (on) custom_->setChecked(false);
        refit();
        changed();
    });
    tolerance_ = new QComboBox;
    tolerance_->setObjectName("threadTolerance");
    tolerance_->setEditable(true);
    markNotDimension(tolerance_->lineEdit());
    tolerance_->setInsertPolicy(QComboBox::NoInsert);
    tolerance_->setToolTip(txt("ui.feature.threadToleranceTip"));
    form_->addRow(txt("ui.feature.threadTolerance"), tolerance_);
    toleranceLabel_ = form_->labelForField(tolerance_);
    connect(tolerance_, &QComboBox::currentTextChanged, this, &ThreadPanel::changed);
    full_ = new QCheckBox(txt("ui.feature.fullLength"));
    full_->setObjectName("threadFull");
    form_->addRow(full_);
    auto* row = new QHBoxLayout;
    length_ = newDimensionField("length");
    length_->widget()->setObjectName("threadLength");
    reverse_ = new FlipButton("threadReverse", txt("ui.feature.fromTheOtherEndOf2"));
    row->addWidget(dimRow(length_->widget()), 1);
    row->addWidget(reverse_);
    form_->addRow(txt("ui.feature.length"), row);
    hand_ = new ChoiceBox({{"right", txt("ui.feature.rightHand"), "threadHand_right"}, {"left", txt("ui.feature.leftHand"), "threadHand_left"}});
    hand_->setObjectName("threadHand");
    form_->addRow(txt("ui.feature.winding"), hand_);
    auto* rw = exprRow("threadRunout", "runout", runout_);
    runout_->setAllowEmpty(true);
    runout_->widget()->setPlaceholderText(txt("ui.feature.threadRunoutNone"));
    runout_->widget()->setToolTip(txt("ui.feature.threadRunoutTip"));
    form_->addRow(txt("ui.feature.threadRunout"), rw);
    bindParam(faceLabel_->widget(), {"face"});
    bindParam(designation_, {"designation"});
    bindParam(tolerance_, {"tolerance"});
    bindParam(reverse_, {"reverse"});
    bindParam(hand_, {"hand"});
    info_ = new QLabel;
    info_->setObjectName("threadInfo");
    info_->setWordWrap(true);
    info_->setStyleSheet("color: gray;");
    form_->addRow(info_);
    connect(system_, &QComboBox::currentIndexChanged, this, [this] {
        refit({}, true);
        changed();
    });
    connect(designation_, &QComboBox::currentIndexChanged, this, &ThreadPanel::changed);
    connect(full_, &QCheckBox::toggled, this, &ThreadPanel::changed);
    connect(length_->widget(), &QLineEdit::textEdited, this, &ThreadPanel::changed);
    connect(reverse_, &QToolButton::toggled, this, &ThreadPanel::changed);
    connect(hand_, &ChoiceBox::currentIndexChanged, this, &ThreadPanel::changed);
    addSectionOf("threadParams", "ui.panelSection.threadParams",
                 {custom_, pitch_->widget(), height_->widget(), byExprBox_, exprDiameter_->widget(), exprPitch_->widget()});
    addSectionOf("threadTolerance", "ui.panelSection.toleranceHandRunout", {tolerance_, hand_, runout_->widget()});
}

void ThreadPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    face_.clear();
    byExpr_.reset();
    custom_->setChecked(false);
    byExprBox_->setChecked(false);
    exprDiameter_->widget()->setText(plainNumber(8 / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    exprPitch_->widget()->clear();
    exprSystem_.clear();
    tolerance_->setEditText(QString());
    pitch_->widget()->setText(plainNumber(1 / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    runout_->widget()->clear();
    height_->widget()->clear();
    refit();
    full_->setChecked(true);
    length_->widget()->setText(plainNumber(10 / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    reverse_->setChecked(false);
    hand_->setCurrent("right");
    changed();
}

void ThreadPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Thread) return;
    startNew(std::nullopt);
    {
        const QSignalBlocker b(system_);
        system_->setCurrentIndex(0);
    }
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    exprSystem_ = def.value("system", std::string());
    face_ = def["face"];
    if (def.contains("height")) {
        custom_->setChecked(true);
        pitch_->widget()->setText(displayExpr(def["pitch"].get<std::string>(), d->lengthUnit()));
        height_->widget()->setText(displayExpr(def["height"].get<std::string>(), d->lengthUnit()));
        refit();
    } else if (def.contains("diameter")) {
        byExprBox_->setChecked(true);
        exprDiameter_->widget()->setText(displayExpr(def["diameter"].get<std::string>(), d->lengthUnit()));
        exprPitch_->widget()->setText(def.contains("pitch") ? displayExpr(def["pitch"].get<std::string>(), d->lengthUnit()) : QString());
        refit();
    } else {
        refit(def["designation"].get<std::string>());
    }
    full_->setChecked(!def.contains("length"));
    if (def.contains("length")) length_->widget()->setText(displayExpr(def["length"].get<std::string>(), d->lengthUnit()));
    runout_->widget()->setText(def.contains("runout") ? displayExpr(def["runout"].get<std::string>(), d->lengthUnit()) : QString());
    reverse_->setChecked(def.value("reverse", false));
    hand_->setCurrent(def.value("hand", std::string()) == "left" ? "left" : "right");
    tolerance_->setEditText(QString::fromStdString(def.value("tolerance", std::string())));
    loadTargets(def.value("targets", std::vector<std::string>{}));
    changed();
}

bool ThreadPanel::metricThread() const {
    if (fit_ && fit_->taper) return false;
    if (custom_->isChecked() || byExprBox_->isChecked()) return true;
    const std::string des = designation_->currentText().toStdString();
    return des.size() > 1 && des[0] == 'M' && std::isdigit(static_cast<unsigned char>(des[1]));
}

std::optional<std::vector<std::string>> ThreadPanel::unifiedClasses() const {
    if ((fit_ && fit_->taper) || custom_->isChecked() || byExprBox_->isChecked()) return std::nullopt;
    return api::threadUnifiedClasses(designation_->currentText().toStdString(), fit_ && fit_->internal);
}

bool ThreadPanel::toleranceOk() const {
    const std::string t = tolerance_->currentText().trimmed().toStdString();
    if (t.empty()) return true;
    if (const auto classes = unifiedClasses()) return std::find(classes->begin(), classes->end(), t) != classes->end();
    return metricThread() && api::threadToleranceValid(t, fit_ && fit_->internal);
}

bool ThreadPanel::pick(const PickTarget& t) {
    if (t.kind != PickTarget::Kind::Face) return false;
    setFace(t.name, t.body);
    return true;
}

std::vector<PickTarget> ThreadPanel::selectedTargets() const {
    if (face_.empty()) return {};
    return {{PickTarget::Kind::Face, {}, face_}};
}

void ThreadPanel::setFace(const std::string& name, const std::string& body) {
    face_ = name;
    refit();
    (void)body;
    changed();
}

bool ThreadPanel::canAccept() const {
    if (face_.empty() || !toleranceOk()) return false;
    if (byExprBox_->isChecked()) {
        auto D = api_variables::of(model_.session()).checkExpression(exprDiameter_->expression(), expr::LENGTH);
        return D && D->value > 0;
    }
    if (custom_->isChecked() && !(fit_ && fit_->taper)) return customDiameter().has_value();
    return designation_->count() > 0;
}

std::vector<ConfirmBlocker> ThreadPanel::blockers() const {
    if (face_.empty() || !(custom_->isChecked() && fit_ && !fit_->taper)) return {{nullptr, whyNotAccept()}};
    auto P = api_variables::of(model_.session()).checkExpression(pitch_->expression(), expr::LENGTH);
    if (!P) return {{pitch_->widget(), invalidFieldReason(pitch_->widget())}};
    return {{pitch_->widget(), text("ui.why.positive", {{"field", fieldCaption(pitch_->widget())}})}};
}

std::optional<double> ThreadPanel::customDiameter() const {
    if (!fit_) return std::nullopt;
    const auto d = model_.doc();
    auto P = api_variables::of(model_.session()).checkExpression(pitch_->expression(), expr::LENGTH);
    if (!P || !(P->value > 0)) return std::nullopt;
    return fit_->internal ? fit_->diameter + 1.0825 * P->value : fit_->diameter;
}

void ThreadPanel::refit(const std::string& prefer, bool keepSystems) {
    const QSignalBlocker b(designation_);
    const QSignalBlocker bs(system_);
    designation_->clear();
    designation_->setEnabled(!byExprBox_->isChecked());
    fit_.reset();
    fitError_.reset();
    const QString chosen = system_->currentData().toString();
    if (!keepSystems) {
        system_->clear();
        system_->addItem(text("ui.thread.system.all"), QString());
        if (!face_.empty())
            if (auto all = api_features::of(model_.session()).threadFit(face_, selectionState()))
                for (const auto& o : all->options) {
                    const QString sys = QString::fromStdString(o.system);
                    if (system_->findData(sys) >= 0) continue;
                    std::string key = "ui.thread.system." + o.system;
                    std::replace(key.begin() + 17, key.end(), '-', '_');
                    const QString name = text(key);
                    system_->addItem(name == QString::fromStdString(key) ? sys : name, sys);
                }
        const int i = system_->findData(chosen);
        system_->setCurrentIndex(i >= 0 && prefer.empty() ? i : 0);
    }
    if (face_.empty()) return;
    auto r = api_features::of(model_.session()).threadFit(face_, selectionState(), system_->currentData().toString().toStdString());
    if (!r) {
        fitError_ = r.error();
        return;
    }
    fit_ = *r;
    if (byExprBox_->isChecked()) {
        QString shown = exprDiameter_->widget()->text();
        if (auto th = api_geometry::of(model_.session()).threads(api::StateRef::final()); th && editing_)
            for (const auto& t : *th)
                if (t.feature == *editing_) shown = QString::fromStdString(t.designation);
        designation_->addItem(shown);
        designation_->setCurrentIndex(0);
        return;
    }
    for (const auto& o : fit_->options) designation_->addItem(QString::fromStdString(o.designation));
    int pick = fit_->suggested;
    if (!prefer.empty())
        if (const int i = designation_->findText(QString::fromStdString(prefer)); i >= 0) pick = i;
    if (pick >= 0) designation_->setCurrentIndex(pick);
}

namespace {
QString mmText(double v) { return formatNumber(v); }
QString boundText(double v, int dir) {
    const double t = dir > 0 ? std::ceil(v * 10 - 1e-6) / 10 : std::floor(v * 10 + 1e-6) / 10;
    return withUiSeparator(QString::number(t, 'f', 1));
}
}

void ThreadPanel::updateLabels() {
    faceLabel_->setSelection(face_.empty() ? std::vector<SelectionItem>{}
                                       : std::vector<SelectionItem>{{topoCaption(model_.session(), face_, false, selectionState()), {{PickTarget::Kind::Face, {}, face_}}, {}}});
    const bool taper = fit_ && fit_->taper;
    const bool byExpr = byExprBox_->isChecked() && !taper;
    const bool custom = custom_->isChecked() && !taper && !byExpr;
    custom_->setEnabled(!byExpr && !taper);
    byExprBox_->setEnabled(!taper);
    designation_->setEnabled(!byExpr && !custom);
    system_->setEnabled(!byExpr && !custom && !face_.empty());
    form_->setRowVisible(exprDiameterLabel_, byExpr);
    form_->setRowVisible(exprPitchLabel_, byExpr);
    if (byExpr) {
        showExprState(exprDiameter_, expr::LENGTH);
        if (!exprPitch_->widget()->text().trimmed().isEmpty()) showExprState(exprPitch_, expr::LENGTH);
    }
    {
        const QSignalBlocker b(tolerance_);
        const QString keep = tolerance_->currentText();
        const bool internal = fit_ && fit_->internal;
        const auto classes = unifiedClasses();
        const std::vector<std::string>& items = classes ? *classes : api::threadRecommendedTolerances(internal);
        QString listKey = internal ? "i" : "e";
        for (const auto& x : items) listKey += "," + QString::fromStdString(x);
        if (tolerance_->property("listKey").toString() != listKey) {
            tolerance_->clear();
            tolerance_->addItem(QString());
            for (const auto& x : items) tolerance_->addItem(QString::fromStdString(x));
            tolerance_->setProperty("listKey", listKey);
            tolerance_->setEditText(keep);
        }
        tolerance_->setEnabled(metricThread() || classes.has_value());
        tolerance_->setStyleSheet(toleranceOk() ? QString() : QString("color: %1;").arg(COLOR_ERROR_TEXT.color.name()));
    }
    form_->setRowVisible(pitchLabel_, custom);
    form_->setRowVisible(heightLabel_, custom);
    if (custom) {
        const auto d = model_.doc();
        showExprState(pitch_, expr::LENGTH);
        showExprState(height_, expr::LENGTH);
    }
    QString info;
    if (fitError_) {
        info = text("ui.thread.notCylinder");
    } else if (byExpr) {
        info = text("ui.thread.byExpression", {{"diameter", exprDiameter_->widget()->text()},
                                                {"pitch", !exprPitch_->widget()->text().trimmed().isEmpty() ? exprPitch_->widget()->text()
                                                          : !exprSystem_.empty()                    ? text("ui.thread.tablePitch")
                                                                                                    : text("ui.thread.coarsePitch")}});
    } else if (fit_ && fit_->options.empty() && !fit_->nearest.empty()) {
        const auto& n = fit_->nearest.front();
        QStringList near;
        for (const auto& x : fit_->nearest) near << QString::fromStdString(x.designation);
        info = text(fit_->internal ? "ui.thread.mismatchInternal" : "ui.thread.mismatchExternal",
                    {{"actual", mmText(fit_->diameter)},
                     {"thread", QString::fromStdString(n.designation)},
                     {"tapMin", boundText(n.tapMin, 1)},
                     {"tapMax", boundText(n.tapMax, -1)},
                     {"nomMin", boundText(n.nomMin, 1)},
                     {"nomMax", boundText(n.nomMax, -1)},
                     {"nearest", near.join(", ")}});
    } else if (fit_ && designation_->currentIndex() >= 0 && size_t(designation_->currentIndex()) < fit_->options.size() &&
               fit_->options[size_t(designation_->currentIndex())].nominal) {
        info = text("ui.thread.nominalNote", {{"drill", mmText(fit_->options[size_t(designation_->currentIndex())].tapDrill)}});
    }
    if (hand_->current() == "left" && !byExpr && !custom && !designation_->currentText().isEmpty()) {
        const QString label = text("ui.thread.leftLabel", {{"thread", QString::fromStdString(api::threadLabel(designation_->currentText().toStdString(), true))}});
        info = info.isEmpty() ? label : info + "\n" + label;
    }
    info_->setText(info);
    info_->setVisible(!info.isEmpty());
    dimRow(length_->widget())->setEnabled(!full_->isChecked());
    reverse_->setVisible(reverseMatters());
    showExprState(length_, expr::LENGTH);
}

Json ThreadPanel::definition() const {
    const auto d = model_.doc();
    Json def = {{"type", "thread"}, {"face", face_}};
    if (fit_ && fit_->taper) {
        def["designation"] = designation_->currentText().toStdString();
        def["taper"] = true;
    } else if (byExprBox_->isChecked()) {
        def["diameter"] = exprDiameter_->expression();
        if (!exprPitch_->widget()->text().trimmed().isEmpty())
            def["pitch"] = exprPitch_->expression();
        else if (!exprSystem_.empty())
            def["system"] = exprSystem_;
    } else if (custom_->isChecked()) {
        def["diameter"] = plainNumber(customDiameter().value_or(0)).toStdString() + " mm";
        def["pitch"] = pitch_->expression();
        if (!height_->widget()->text().trimmed().isEmpty()) def["height"] = height_->expression();
    } else {
        def["designation"] = designation_->currentText().toStdString();
    }
    if (const QString t = tolerance_->currentText().trimmed(); !t.isEmpty() && (metricThread() || unifiedClasses())) def["tolerance"] = t.toStdString();
    if (!full_->isChecked()) def["length"] = length_->expression();
    if (!runout_->widget()->text().trimmed().isEmpty()) def["runout"] = runout_->expression();
    if (reverse_->isChecked() && reverseMatters()) def["reverse"] = true;
    if (hand_->current() == "left") def["hand"] = "left";
    return def;
}

bool ThreadPanel::reverseMatters() const { return !full_->isChecked() || !runout_->widget()->text().trimmed().isEmpty(); }

HolePanel::HolePanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.common.hole"), parent) {
    setObjectName("holePanel");
    if (auto* l = qobject_cast<QLabel*>(form_->labelForField(profiles_->widget()))) l->setText(txt("ui.feature.position"));
    kind_ = new QComboBox;
    kind_->setObjectName("holeKind");
    kind_->addItem(txt("ui.feature.simple"), "simple");
    kind_->addItem(txt("ui.feature.counterbore"), "counterbore");
    kind_->addItem(txt("ui.feature.countersink"), "countersink");
    kind_->addItem(txt("ui.feature.tapped"), "tapped");
    form_->addRow(txt("ui.common.type"), kind_);
    size_ = new QComboBox;
    size_->setObjectName("holeSize");
    for (const auto& row : api_library::Catalogs::holeTables()["sizes"]) size_->addItem(QString::fromStdString(row["size"].get<std::string>()));
    wrapDimension("diameter", size_)->widget()->setProperty("construeStoredAlways", true);
    form_->addRow(txt("ui.common.dimension"), dimRow(size_));
    pitch_ = new QComboBox;
    pitch_->setObjectName("holePitch");
    form_->addRow(txt("ui.common.pitch"), pitch_);
    pitchLabel_ = form_->labelForField(pitch_);
    tolerance_ = new QComboBox;
    tolerance_->setObjectName("holeTolerance");
    tolerance_->setEditable(true);
    markNotDimension(tolerance_->lineEdit());
    tolerance_->setInsertPolicy(QComboBox::NoInsert);
    tolerance_->addItem(QString());
    for (const auto& x : api::threadRecommendedTolerances(true)) tolerance_->addItem(QString::fromStdString(x));
    tolerance_->setToolTip(txt("ui.feature.threadToleranceTip"));
    form_->addRow(txt("ui.feature.threadTolerance"), tolerance_);
    toleranceLabel_ = form_->labelForField(tolerance_);
    connect(tolerance_, &QComboBox::currentTextChanged, this, &HolePanel::changed);
    fit_ = new ChoiceBox({{"fine", txt("ui.feature.close"), "holeFit_fine"}, {"normal", txt("ui.feature.normal"), "holeFit_normal"}, {"loose", txt("ui.feature.loose"), "holeFit_loose"}});
    fit_->setObjectName("holeFit");
    form_->addRow(txt("ui.feature.fit"), fit_);
    fitLabel_ = form_->labelForField(fit_);
    hand_ = new ChoiceBox({{"right", txt("ui.feature.rightHand"), "holeHand_right"}, {"left", txt("ui.feature.leftHand"), "holeHand_left"}});
    hand_->setObjectName("holeHand");
    form_->addRow(txt("ui.feature.winding"), hand_);
    handLabel_ = form_->labelForField(hand_);
    end_ = new ChoiceBox({{"blind", txt("ui.feature.blind"), "holeEnd_blind"},
                          {"throughAll", txt("ui.feature.throughAll2"), "holeEnd_throughAll"},
                          {"upToNext", txt("ui.feature.upToNext"), "holeEnd_upToNext"},
                          {"upTo", txt("ui.feature.upTo"), "holeEnd_upTo"}});
    end_->setObjectName("holeEnd");
    reverse_ = new FlipButton("holeReverse", txt("ui.feature.flipDirection"));
    auto* endRow = new QHBoxLayout;
    endRow->addWidget(end_, 1);
    endRow->addWidget(reverse_);
    form_->addRow(txt("ui.feature.end"), endRow);
    auto* depthRow = new QHBoxLayout;
    depth_ = newDimensionField("end.depth");
    depth_->widget()->setObjectName("holeDepth");
    depthRow->addWidget(dimRow(depth_->widget()), 1);
    form_->addRow(txt("ui.feature.depth"), depthRow);
    depthLabel_ = form_->labelForField(depthRow);
    upToLabel_ = addSelectionField("holeUpTo", txt("ui.feature.endObject"), txt("ui.feature.selectAFacePlaneEdge"), [this](int i) {
        if (i >= 0 && i < int(upTo_.size())) upTo_.erase(upTo_.begin() + i);
    });
    bindParam(upToLabel_->widget(), {"end.to"});
    upToLabel_->setRequired(true);
    upToOffsetRow_ = new QWidget;
    {
        auto* r = new QHBoxLayout(upToOffsetRow_);
        r->setContentsMargins(0, 0, 0, 0);
        upToOffset_ = newDimensionField("end.offset");
        upToOffset_->widget()->setObjectName("holeUpToOffset");
        r->addWidget(dimRow(upToOffset_->widget()), 1);
    }
    form_->addRow(txt("ui.common.offset"), upToOffsetRow_);
    connect(upToOffset_->widget(), &QLineEdit::textEdited, this, &HolePanel::changed);
    bindParam(kind_, {"kind"});
    bindParam(size_, {"size"});
    bindParam(pitch_, {"pitch"});
    bindParam(tolerance_, {"tolerance"});
    bindParam(fit_, {"fit"});
    bindParam(end_, {"end.type"});
    bindParam(hand_, {"hand"});
    bindParam(reverse_, {"reverse"});
    info_ = new QLabel;
    info_->setObjectName("holeInfo");
    info_->setWordWrap(true);
    info_->setStyleSheet("color: gray;");
    form_->addRow(info_);
    buildTargetsRow();
    bindParam(targets_, {"targets"});
    cut_ = new QComboBox;
    cut_->setObjectName("holeCut");
    cut_->addItem(text("ui.solution.cutAssembly"), "assembly");
    cut_->addItem(text("ui.solution.cutParts"), "parts");
    form_->addRow(text("ui.solution.cut"), cut_);
    form_->setRowVisible(cut_, false);
    bindParam(cut_, {"cut"});
    connect(cut_, &QComboBox::currentIndexChanged, this, &HolePanel::changed);
    addSectionOf("holeSizeParams", "ui.panelSection.sizeParams", {pitch_, tolerance_, fit_, hand_});
    addSectionOf("holeWhere", "ui.panelSection.whereToCut", {cut_, targets_});
    for (QComboBox* b : {kind_, size_, pitch_})
        connect(b, &QComboBox::currentIndexChanged, this, [this, b] {
            if (b == size_) fillPitches();
            applyDefaultDepth();
            changed();
        });
    for (ChoiceBox* r : {fit_, end_})
        connect(r, &ChoiceBox::currentIndexChanged, this, [this] {
            applyDefaultDepth();
            changed();
        });
    connect(depth_->widget(), &QLineEdit::textEdited, this, [this] {
        depthTouched_ = true;
        changed();
    });
    connect(reverse_, &QToolButton::toggled, this, &HolePanel::changed);
    connect(hand_, &ChoiceBox::currentIndexChanged, this, &HolePanel::changed);
    fillPitches();
}

void HolePanel::fillPitches() {
    const QSignalBlocker b(pitch_);
    pitch_->clear();
    for (const auto& row : api_library::Catalogs::holeTables()["sizes"])
        if (QString::fromStdString(row["size"].get<std::string>()) == size_->currentText())
            for (const auto& p : row["pitches"]) {
                const double v = p["pitch"];
                pitch_->addItem(QString::number(v) + (pitch_->count() == 0 ? txt("ui.feature.coarse") : ""), v);
            }
}

void HolePanel::applyDefaultDepth() {
    if (depthTouched_) return;
    const std::string kind = kind_->currentData().toString().toStdString();
    double mm = HOLE_DEFAULT_DEPTH_MM;
    for (const auto& row : api_library::Catalogs::holeTables()["sizes"]) {
        if (QString::fromStdString(row["size"].get<std::string>()) != size_->currentText()) continue;
        if (kind != "counterbore" && kind != "countersink") break;
        const double dh = row["clearance"][fit_->currentData().toString().toStdString()].get<double>();
        const double shoulder = kind == "counterbore" ? row["counterbore"]["t"].get<double>()
                                                      : (row["countersink"]["d"].get<double>() - dh) / 2;
        mm = std::max(mm, shoulder + dh);
    }
    depth_->widget()->setText(plainNumber(mm / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
}

void HolePanel::startNew(const std::optional<std::string>& sketch) {
    editing_.reset();
    title_->setText(assemblyMode() ? QString(txt("ui.feature.assemblyHole")) : baseTitle_);
    banner_->hide();
    sketch_ = sketch.value_or(std::string());
    regions_.reset();
    {
        const QSignalBlocker b1(kind_), b2(size_), b3(fit_), b4(end_);
        kind_->setCurrentIndex(0);
        size_->setCurrentIndex(std::max(0, size_->findText("M6")));
        fit_->setCurrentIndex(1);
        end_->setCurrentIndex(0);
    }
    hand_->setCurrent("right");
    fillPitches();
    tolerance_->setEditText(QString());
    upTo_.clear();
    upToOffset_->widget()->setText("0");
    projections_ = true;
    depthTouched_ = false;
    applyDefaultDepth();
    reverse_->setChecked(false);
    loadTargets({});
    {
        const QSignalBlocker b(cut_);
        cut_->setCurrentIndex(std::max(0, cut_->findData(QString::fromStdString(defaultCut_))));
    }
    form_->setRowVisible(cut_, assemblyMode());
    changed();
}

void HolePanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Hole) return;
    const Json& def = f->pattern()->def();
    startNew(def["sketch"].get<std::string>());
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    {
        const QSignalBlocker b1(kind_), b2(size_), b3(fit_), b4(end_);
        kind_->setCurrentIndex(std::max(0, kind_->findData(QString::fromStdString(def["kind"]))));
        size_->setCurrentIndex(std::max(0, size_->findText(QString::fromStdString(def["size"]))));
        fit_->setCurrentIndex(std::max(0, fit_->findData(QString::fromStdString(def.value("fit", std::string("normal"))))));
        end_->setCurrent(QString::fromStdString(def["end"]["type"].get<std::string>()));
    }
    upTo_.clear();
    if (def["end"].contains("to") && def["end"]["to"].is_array())
        for (const auto& r : def["end"]["to"]) {
            PickTarget t;
            if (r.contains("face")) t = {PickTarget::Kind::Face, {}, r["face"]};
            else if (r.contains("edge")) t = {PickTarget::Kind::Edge, {}, r["edge"]};
            else if (r.contains("vertex")) t = {PickTarget::Kind::Vertex, {}, r["vertex"]};
            else if (r.contains("feature")) t = {PickTarget::Kind::Plane, {}, r["feature"]};
            else if (r.value("datum", std::string()) == "origin") t = {PickTarget::Kind::Origin, {}, "origin"};
            else t = {PickTarget::Kind::Plane, {}, r.value("datum", std::string())};
            upTo_.push_back({t, r});
        }
    upToOffset_->widget()->setText(def["end"].contains("offset") ? displayExpr(def["end"]["offset"].get<std::string>(), d->lengthUnit()) : QString("0"));
    projections_ = def.value("projections", false);
    hand_->setCurrent(def.value("hand", std::string()) == "left" ? "left" : "right");
    fillPitches();
    if (def.contains("pitch"))
        for (int i = 0; i < pitch_->count(); ++i)
            if (std::abs(pitch_->itemData(i).toDouble() - def["pitch"].get<double>()) < 1e-9) pitch_->setCurrentIndex(i);
    if (def["end"].contains("depth")) {
        depth_->widget()->setText(displayExpr(def["end"]["depth"].get<std::string>(), d->lengthUnit()));
        depthTouched_ = true;
    } else {
        applyDefaultDepth();
    }
    reverse_->setChecked(def.value("reverse", false));
    tolerance_->setEditText(QString::fromStdString(def.value("tolerance", std::string())));
    loadTargets(def.value("targets", std::vector<std::string>{}));
    {
        const QSignalBlocker b(cut_);
        cut_->setCurrentIndex(def.value("cut", std::string()) == "parts" ? 1 : 0);
    }
    changed();
}

void HolePanel::updateLabels() {
    FeaturePanel::updateLabels();
    const std::string kind = kind_->currentData().toString().toStdString();
    const bool tapped = kind == "tapped", blind = end_->currentData().toString() == "blind";
    pitch_->setVisible(tapped);
    if (pitchLabel_) pitchLabel_->setVisible(tapped);
    tolerance_->setVisible(tapped);
    if (toleranceLabel_) toleranceLabel_->setVisible(tapped);
    const std::string tol = tolerance_->currentText().trimmed().toStdString();
    tolerance_->setStyleSheet(tol.empty() || api::threadToleranceValid(tol, true) ? QString()
                                                                                    : QString("color: %1;").arg(COLOR_ERROR_TEXT.color.name()));
    hand_->setVisible(tapped);
    if (handLabel_) handLabel_->setVisible(tapped);
    fit_->setVisible(!tapped);
    if (fitLabel_) fitLabel_->setVisible(!tapped);
    dimRow(depth_->widget())->setVisible(blind);
    if (depthLabel_) depthLabel_->setVisible(blind);
    upToLabel_->setFieldVisible(upToMode());
    form_->setRowVisible(upToOffsetRow_, upToMode());
    if (upToMode()) showExprState(upToOffset_, expr::LENGTH);
    std::vector<SelectionItem> items;
    for (const auto& [t, j] : upTo_) {
        QString c;
        switch (t.kind) {
            case PickTarget::Kind::Face: c = topoCaption(model_.session(), t.name, false, selectionState()); break;
            case PickTarget::Kind::Edge: c = topoCaption(model_.session(), t.name, true, selectionState()); break;
            case PickTarget::Kind::Vertex: c = txt("ui.feature.vertex"); break;
            default: c = objectCaption(model_.session(), t.name, CaptionStyle::List, selectionState());
        }
        items.push_back({c, {t}, {}});
    }
    upToLabel_->setSelection(std::move(items));
    if (sketch_.empty()) profiles_->setPrompt(assemblyMode() ? text("ui.hole.placePoint") : QString(txt("ui.feature.selectASketchWithPoints")));
    QString info;
    for (const auto& row : api_library::Catalogs::holeTables()["sizes"]) {
        if (QString::fromStdString(row["size"].get<std::string>()) != size_->currentText()) continue;
        const double dh = tapped ? pitch_->currentIndex() >= 0 ? row["pitches"][size_t(std::max(0, pitch_->currentIndex()))]["drill"].get<double>() : 0.0
                                 : row["clearance"][fit_->currentData().toString().toStdString()].get<double>();
        const QString dText = formatNumber(dh);
        if (tapped) {
            QString thread = size_->currentText();
            if (pitch_->currentIndex() > 0)
                thread += "x" + QString::fromStdString(canonicalNumber(std::round(pitch_->currentData().toDouble() * 1e6) / 1e6));
            thread = QString::fromStdString(api::threadLabel(thread.toStdString(), hand_->current() == "left"));
            info = text("ui.hole.infoTapped", {{"d", dText}, {"thread", thread}});
        } else {
            info = text("ui.hole.infoClearance", {{"d", dText}, {"size", size_->currentText()}});
        }
        if (kind == "counterbore")
            info += QString::fromUtf8(txt("ui.feature.counterboreNN")).arg(mmText(row["counterbore"]["d"].get<double>()), mmText(row["counterbore"]["t"].get<double>()));
        if (kind == "countersink") info += QString::fromUtf8(txt("ui.feature.countersinkN90")).arg(mmText(row["countersink"]["d"].get<double>()));
    }
    info_->setText(info);
    if (blind) showExprState(depth_, expr::LENGTH);
}

bool HolePanel::upToMode() const { return end_->current() == "upTo"; }

std::vector<PickTarget::Kind> HolePanel::fieldKinds() const {
    if (wantsBaseSketch() || !upToMode()) return FeaturePanel::fieldKinds();
    return {PickTarget::Kind::Face, PickTarget::Kind::Edge, PickTarget::Kind::Vertex, PickTarget::Kind::Plane, PickTarget::Kind::Origin};
}

bool HolePanel::takesContextPick(const PickTarget& t) const {
    return !wantsBaseSketch() && upToMode() && (t.kind == PickTarget::Kind::Face || t.kind == PickTarget::Kind::Edge);
}

FeaturePanel::PickOutcome HolePanel::pickTree(const TreePick& p) {
    if (wantsBaseSketch() || !upToMode() || !p.target) return FeaturePanel::pickTree(p);
    if (p.target->kind != PickTarget::Kind::Plane && p.target->kind != PickTarget::Kind::Origin) return FeaturePanel::pickTree(p);
    return pick(*p.target) ? PickOutcome::Taken : PickOutcome::NotTaken;
}

bool HolePanel::pick(const PickTarget& t) {
    if (wantsBaseSketch() || !upToMode()) return FeaturePanel::pick(t);
    Json j;
    switch (t.kind) {
        case PickTarget::Kind::Face: j = {{"face", t.name}}; break;
        case PickTarget::Kind::Edge: j = {{"edge", t.name}}; break;
        case PickTarget::Kind::Vertex: j = {{"vertex", t.name}}; break;
        case PickTarget::Kind::Origin:
            if (csysPartOf(t.name)) return false;
            j = {{"datum", "origin"}};
            break;
        case PickTarget::Kind::Plane:
            if (csysPartOf(t.name)) return false;
            j = t.name.rfind("plane:", 0) == 0 ? Json{{"datum", t.name}} : Json{{"feature", t.name}};
            break;
        default: return false;
    }
    const bool same = !upTo_.empty() && upTo_.front().second == j;
    upTo_.clear();
    if (!same) upTo_.push_back({t, j});
    changed();
    return true;
}

bool HolePanel::canAccept() const {
    if (sketch_.empty()) return false;
    if (upToMode() && upTo_.empty()) return false;
    if (kind_->currentData().toString() != "tapped") return true;
    const std::string tol = tolerance_->currentText().trimmed().toStdString();
    return tol.empty() || api::threadToleranceValid(tol, true);
}

Json HolePanel::definition() const {
    const auto d = model_.doc();
    const std::string kind = kind_->currentData().toString().toStdString();
    Json def = {{"type", "hole"}, {"sketch", sketch_}, {"kind", kind}, {"size", size_->currentText().toStdString()}};
    if (kind == "tapped") {
        if (pitch_->currentIndex() > 0) def["pitch"] = pitch_->currentData().toDouble();
        if (const QString t = tolerance_->currentText().trimmed(); !t.isEmpty()) def["tolerance"] = t.toStdString();
        if (hand_->current() == "left") def["hand"] = "left";
    } else if (fit_->currentData().toString() != "normal") {
        def["fit"] = fit_->currentData().toString().toStdString();
    }
    const std::string type = end_->current().toStdString();
    Json end{{"type", type}};
    if (type == "blind") end["depth"] = depth_->expression();
    if (type == "upTo") {
        Json to = Json::array();
        for (const auto& r : upTo_) to.push_back(r.second);
        end["to"] = to;
        const std::string off = upToOffset_->expression();
        if (!off.empty() && off != "0" && off != "0 " + d->lengthUnit()) end["offset"] = off;
    }
    def["end"] = end;
    if (reverse_->isChecked()) def["reverse"] = true;
    if (projections_) def["projections"] = true;
    if (!targets().empty()) def["targets"] = targets();
    if (assemblyMode() && cut_->currentData().toString() == "parts") def["cut"] = "parts";
    return def;
}

std::optional<LengthManipulatorSource::Axis> HolePanel::manipulatorAxis() const {
    return dimManipulatorAxis(dimManipulatorArrow(model_.session(), definition(), editing_, "/end/depth"));
}

std::optional<double> HolePanel::manipulatorValueMm() const { return dimManipulatorValue(model_.session(), depth_, false); }

QString HolePanel::manipulatorText() const { return depth_->widget()->text(); }

void HolePanel::setFromManipulator(double v0, bool, double along) {
    dimManipulatorSet(model_.session(), depth_, false, v0, along);
    changed();
}

void HolePanel::restoreManipulator(const QString& text, bool) {
    depth_->widget()->setText(text);
    changed();
}

}
