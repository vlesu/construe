// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/dim_manipulator.h"
#include "app_features/widgets.h"
#include "api_features/features.h"
#include "app_features/feature_panel.h"
#include "app_widgets/flip_button.h"

#include <QStandardItemModel>

#include "app_features/panel_model.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "api_library/catalogs.h"
#include "api_variables/variables.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>

#include <algorithm>
#include <cctype>
#include <numbers>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace construe::app {

namespace {
constexpr int PATTERN_DEFAULT_COUNT_LINEAR = 3;
constexpr int PATTERN_DEFAULT_COUNT_CIRCULAR = 6;
constexpr double PATTERN_DEFAULT_SPACING_MM = 20;

std::string sourceOperation(const doc::Document& d, const doc::Feature& f, int depth = 0) {
    if (f.extrude()) return f.extrude()->operation();
    if (f.revolve()) return f.revolve()->operation();
    if (f.type() == doc::FeatureType::Hole) return "cut";
    if (!f.pattern()) return "add";
    const Json& def = f.pattern()->def();
    if (f.type() == doc::FeatureType::Gear) return def.value("operation", std::string("cut"));
    if ((f.type() == doc::FeatureType::Pattern || f.type() == doc::FeatureType::Mirror) && depth < 16 && def.contains("features"))
        for (const auto& id : def["features"])
            if (const auto s = d.active().find(id.get<std::string>())) return sourceOperation(d, *s, depth + 1);
    return def.value("operation", std::string("add"));
}

std::optional<PickTarget> refTarget(const Json& r) {
    if (!r.is_object()) return std::nullopt;
    if (r.contains("normal")) return refTarget(r["normal"]);
    if (r.contains("edge")) return PickTarget{PickTarget::Kind::Edge, {}, r["edge"]};
    if (r.contains("face")) return PickTarget{PickTarget::Kind::Face, {}, r["face"]};
    if (r.contains("datum")) {
        const std::string d = r["datum"];
        return PickTarget{d.rfind("plane:", 0) == 0 ? PickTarget::Kind::Plane : PickTarget::Kind::Axis, {}, d};
    }
    if (r.contains("sketchLine"))
        return PickTarget{PickTarget::Kind::SketchEntity, r["sketchLine"].value("sketch", std::string()), r["sketchLine"].value("entity", std::string())};
    if (r.contains("feature") && r["feature"].is_string()) return PickTarget{PickTarget::Kind::Axis, {}, r["feature"]};
    return std::nullopt;
}

Json shiftAux(Json j, int offset) {
    if (j.is_object() && j.size() == 1 && j.contains("aux") && j["aux"].is_number_integer()) return {{"aux", j["aux"].get<int>() + offset}};
    if (j.is_object() || j.is_array())
        for (auto& x : j) x = shiftAux(x, offset);
    return j;
}
}

PatternPanel::PatternPanel(PanelModel& model, bool mirror, QWidget* parent)
    : FeaturePanel(model, mirror ? txt("ui.common.mirror") : txt("ui.common.pattern"), parent, Profiles::Hidden), mirror_(mirror), planeSel_(model.session(), "plane"),
      ref1_(model.session(), "direction"), ref2_(model.session(), "direction") {
    setObjectName(mirror ? "mirrorPanel" : "patternPanel");
    mode_ = new ChoiceBox({{"linear", txt("ui.common.linear"), "patternMode_linear"},
                           {"circular", txt("ui.common.circular"), "patternMode_circular"},
                           {"curve", txt("ui.feature.patternByCurve"), "patternMode_curve"},
                           {"points", txt("ui.feature.patternByPoints"), "patternMode_points"},
                           {"table", txt("ui.feature.patternByTable"), "patternMode_table"},
                           {"fill", txt("ui.feature.patternFill"), "patternMode_fill"}});
    mode_->setObjectName("patternMode");
    form_->addRow(txt("ui.common.type"), mode_);
    if (mirror) mode_->hide(), form_->labelForField(mode_)->hide();
    featuresLabel_ = addSelectionField(mirror ? "mirrorFeatures" : "patternFeatures", txt("ui.feature.features"),
                                       txt("ui.feature.selectFeaturesInTheTree"), [this](int i) {
                                           if (i < int(features_.size())) features_.erase(features_.begin() + i);
                                       });
    featuresLabel_->setManyFormat(txt("ui.feature.featuresN"));
    featureItems_ = featuresLabel_->items();
    wholeBody_ = new QCheckBox(txt("ui.feature.patternWholeBody"));
    wholeBody_->setObjectName(mirror ? "mirrorWholeBody" : "patternWholeBody");
    wholeBody_->setToolTip(txt("ui.feature.patternWholeBodyTip"));
    form_->addRow(wholeBody_);
    connect(wholeBody_, &QCheckBox::toggled, this, &PatternPanel::changed);
    mirrorOnly_ = new QCheckBox(txt("ui.feature.mirrorOnly"));
    mirrorOnly_->setObjectName("mirrorOnly");
    mirrorOnly_->setToolTip(txt("ui.feature.mirrorOnlyTip"));
    form_->addRow(mirrorOnly_);
    mirrorOnly_->setVisible(mirror);
    connect(mirrorOnly_, &QCheckBox::toggled, this, [this](bool on) {
        if (on && !wholeBody_->isChecked()) wholeBody_->setChecked(true);
        changed();
    });
    planeLabel_ = addSelectionField("mirrorPlane", txt("ui.common.plane"), txt("ui.feature.select"), [this](int i) { removeItem(planeSel_, i); });
    planeItems_ = planeLabel_->items();
    if (!mirror) planeLabel_->widget()->hide(), form_->labelForField(planeLabel_->widget())->hide();
    auto exprRow = [&](const char* name, ExprField*& field, QToolButton** rev, const char* param) {
        auto* w = new QWidget;
        auto* row = new QHBoxLayout(w);
        row->setContentsMargins(0, 0, 0, 0);
        field = *param ? newDimensionField(param) : newNumberField();
        field->widget()->setObjectName(name);
        row->addWidget(dimRow(field->widget()), 1);
        if (rev) {
            *rev = new FlipButton(QString(name) + "Reverse");
            row->addWidget(*rev);
            connect(*rev, &QToolButton::toggled, this, &PatternPanel::changed);
        }
        connect(field->widget(), &QLineEdit::textEdited, this, &PatternPanel::changed);
        return w;
    };
    auto add = [&](const QString& label, QWidget* w, std::vector<QWidget*>& group) {
        form_->addRow(label, w);
        group.push_back(w);
        group.push_back(form_->labelForField(w));
    };
    ref1Label_ = makeSelectionFieldWidget("patternRef1", txt("ui.feature.select"), this);
    add(txt("ui.common.direction1"), ref1Label_->widget(), linearRows_);
    auto itemsAfter = [&](SelectionFieldWidget* f) {
        int row = -1;
        QFormLayout::ItemRole role;
        form_->getWidgetPosition(f->widget(), &row, &role);
        form_->insertRow(row + 1, f->items()->widget());
    };
    itemsAfter(ref1Label_);
    ref1Label_->onRemoved(this, [this](int i) { removeItem(ref1_, i), changed(); });
    ref1Items_ = ref1Label_->items();
    add(txt("ui.common.count"), exprRow("patternCount1", count1_, nullptr, ""), linearRows_);
    add(txt("ui.common.spacing"), exprRow("patternSpacing1", spacing1_, &rev1_, "directions.0.spacing"), linearRows_);
    dir2_ = new QCheckBox(txt("ui.common.direction2"));
    dir2_->setObjectName("patternDir2");
    form_->addRow(dir2_);
    linearRows_.push_back(dir2_);
    ref2Label_ = makeSelectionFieldWidget("patternRef2", txt("ui.feature.select"), this);
    add(txt("ui.common.direction2"), ref2Label_->widget(), dir2Rows_);
    itemsAfter(ref2Label_);
    ref2Label_->onRemoved(this, [this](int i) { removeItem(ref2_, i), changed(); });
    ref2Items_ = ref2Label_->items();
    for (auto [field, n] : {std::pair{ref1Label_, 1}, std::pair{ref2Label_, 2}}) {
        field->widget()->setCursor(Qt::PointingHandCursor);
        field->onActivated(this, [this, n] {
            armed_ = n;
            refreshLabels();
        });
    }
    add(txt("ui.common.count"), exprRow("patternCount2", count2_, nullptr, ""), dir2Rows_);
    bindParam(count1_->widget(), {"count", "directions.0.count"});
    bindParam(count2_->widget(), {"directions.1.count"});
    bindParam(ref1Label_->widget(), {"axis", "directions.0.ref"});
    bindParam(ref2Label_->widget(), {"directions.1.ref"});
    bindParam(featuresLabel_->widget(), {"features"});
    bindParam(planeLabel_->widget(), {"plane"});
    add(txt("ui.common.spacing"), exprRow("patternSpacing2", spacing2_, &rev2_, "directions.1.spacing"), dir2Rows_);
    add(txt("ui.common.angle"), exprRow("patternAngle", angle_, &revC_, "angle"), circularRows_);
    curveLabel_ = makeSelectionFieldWidget("patternCurve", txt("ui.feature.select"), this);
    curveLabel_->addTo(form_, txt("ui.feature.patternCurveField"));
    curveLabel_->onRemoved(this, [this](int) { curve_ = nullptr, changed(); });
    bindParam(curveLabel_->widget(), {"curve"});
    {
        QWidget* w = exprRow("patternCurveSpacing", curveSpacing_, &revCurve_, "spacing");
        curveSpacingOn_ = new QCheckBox;
        curveSpacingOn_->setObjectName("patternCurveSpacingOn");
        curveSpacingOn_->setToolTip(txt("ui.feature.patternSetSpacing"));
        static_cast<QHBoxLayout*>(w->layout())->insertWidget(0, curveSpacingOn_);
        connect(curveSpacingOn_, &QCheckBox::toggled, this, [this](bool on) { curveSpacing_->widget()->setEnabled(on), changed(); });
        add(txt("ui.common.spacing"), w, curveRows_);
        tangent_ = new QCheckBox(txt("ui.feature.patternTangent"));
        tangent_->setObjectName("patternTangent");
        connect(tangent_, &QCheckBox::toggled, this, &PatternPanel::changed);
        form_->addRow(tangent_);
        curveRows_.push_back(tangent_);
    }
    sketchLabel_ = makeSelectionFieldWidget("patternSketch", txt("ui.feature.select"), this);
    sketchLabel_->addTo(form_, txt("ui.common.sketch"));
    sketchLabel_->onRemoved(this, [this](int) { sketch_.clear(), changed(); });
    bindParam(sketchLabel_->widget(), {"sketch"});
    refPointsLabel_ = makeSelectionFieldWidget("patternRefPoints", txt("ui.feature.select"), this);
    refPointsLabel_->addTo(form_, txt("ui.feature.formPoints"));
    refPointsLabel_->onRemoved(this, [this](int i) {
        if (i < int(refPoints_.size())) refPoints_.erase(refPoints_.begin() + i);
        changed();
    });
    {
        auto* box = new QWidget;
        auto* v = new QVBoxLayout(box);
        v->setContentsMargins(0, 0, 0, 0);
        table_ = new QTableWidget(0, 4);
        table_->setObjectName("patternTable");
        table_->setHorizontalHeaderLabels({"X", "Y", "Z", txt("ui.common.angle")});
        table_->setMinimumHeight(120);
        connect(table_, &QTableWidget::cellChanged, this, &PatternPanel::changed);
        v->addWidget(table_);
        auto* row = new QHBoxLayout;
        auto button = [&](const char* name, const QString& text, auto fn) {
            auto* b = new QPushButton(text);
            b->setObjectName(name);
            connect(b, &QPushButton::clicked, this, fn);
            row->addWidget(b);
        };
        button("patternTableAdd", txt("ui.feature.patternAddRow"), [this] {
            const int r = table_->rowCount();
            const QSignalBlocker b(table_);
            table_->insertRow(r);
            for (int c = 0; c < table_->columnCount(); ++c) table_->setItem(r, c, new QTableWidgetItem);
            changed();
        });
        button("patternTableRemove", txt("ui.feature.patternRemoveRow"), [this] {
            const int r = table_->currentRow() >= 0 ? table_->currentRow() : table_->rowCount() - 1;
            if (r >= 0) table_->removeRow(r), changed();
        });
        button("patternTablePaste", txt("ui.feature.patternPasteCsv"), [this] { pasteCsv(QGuiApplication::clipboard()->text()); });
        row->addStretch(1);
        v->addLayout(row);
        add(txt("ui.feature.patternRows"), box, tableRows_);
    }
    boundaryLabel_ = makeSelectionFieldWidget("patternBoundary", txt("ui.feature.select"), this);
    boundaryLabel_->addTo(form_, txt("ui.feature.patternBoundary"));
    boundaryLabel_->onRemoved(this, [this](int) { boundary_ = nullptr, changed(); });
    grid_ = new ChoiceBox({{"square", txt("ui.feature.patternGridSquare"), "patternGrid_square"},
                           {"staggered", txt("ui.feature.patternGridStaggered"), "patternGrid_staggered"},
                           {"circular", txt("ui.feature.patternGridCircular"), "patternGrid_circular"}});
    grid_->setObjectName("patternGrid");
    connect(grid_, &ChoiceBox::currentIndexChanged, this, &PatternPanel::changed);
    add(txt("ui.feature.patternGrid"), grid_, fillRows_);
    add(txt("ui.common.spacing"), exprRow("patternFillSpacing", fillSpacing_, nullptr, "spacing"), fillRows_);
    add(txt("ui.feature.patternMargin"), exprRow("patternMargin", margin_, nullptr, "margin"), fillRows_);
    skip_ = new QLineEdit;
    skip_->setObjectName("patternSkip");
    markNotDimension(skip_);
    skip_->setPlaceholderText(txt("ui.feature.patternSkipHint"));
    if (!mirror) form_->addRow(txt("ui.feature.patternSkip"), skip_);
    else skip_->hide();
    connect(skip_, &QLineEdit::textEdited, this, &PatternPanel::changed);
    addSectionOf("patternDirection2", "ui.panelSection.direction2",
                 {dir2_, ref2Label_->widget(), ref2Label_->items()->widget(), count2_->widget(), spacing2_->widget()});
    addSectionOf("patternCurveStep", "ui.panelSection.stepAndTurn", {curveSpacing_->widget(), tangent_});
    if (!mirror) addSectionOf("patternSkip", "ui.panelSection.skipInstances", {skip_});
    connect(mode_, &ChoiceBox::currentIndexChanged, this, [this] {
        count1_->widget()->setText(QString::number(mode() == "circular" ? PATTERN_DEFAULT_COUNT_CIRCULAR : PATTERN_DEFAULT_COUNT_LINEAR));
        if (mode() == "linear" || mode() == "circular") {
            const bool keep = ref1_.hasValue() && ref1_.aux().empty() && !ref1_.value().contains("normal");
            const Json v = keep ? ref1_.value() : Json();
            const QString l = ref1_.label();
            ref1_.setInput(mode() == "linear" ? "direction" : "axis");
            if (keep) ref1_.setValue(v, l);
        }
        applyMode();
    });
    connect(dir2_, &QCheckBox::toggled, this, [this] { applyMode(); });
}

std::vector<std::string> PatternPanel::skipLabels() const {
    std::vector<std::string> out;
    static const QRegularExpression sep("[,;\\s]+");
    for (const QString& t : skip_->text().split(sep, Qt::SkipEmptyParts))
        if (std::find(out.begin(), out.end(), t.toStdString()) == out.end()) out.push_back(t.toStdString());
    return out;
}

std::string PatternPanel::mode() const { return mode_->currentData().toString().toStdString(); }

void PatternPanel::applyMode() {
    const std::string m = mode();
    const bool kept = !keptDef_.is_null();
    const bool lin = !mirror_ && !kept && m == "linear", circ = !mirror_ && !kept && m == "circular";
    const bool cur = !mirror_ && !kept && m == "curve", pts = !mirror_ && !kept && m == "points";
    const bool tab = !mirror_ && !kept && m == "table", fil = !mirror_ && !kept && m == "fill";
    auto show = [&](const std::vector<QWidget*>& group, bool on) {
        for (auto* w : group)
            if (w) w->setVisible(on);
    };
    show(linearRows_, lin);
    show(dir2Rows_, lin && dir2_->isChecked());
    show(circularRows_, circ);
    show(curveRows_, cur);
    show(tableRows_, tab);
    show(fillRows_, fil);
    ref1Label_->widget()->setVisible(lin || circ);
    form_->labelForField(ref1Label_->widget())->setVisible(lin || circ);
    if (!(lin || circ)) ref1Items_->widget()->setVisible(false);
    if (auto* l = qobject_cast<QLabel*>(form_->labelForField(ref1Label_->widget()))) l->setText(lin ? txt("ui.common.direction1") : txt("ui.common.axis"));
    count1_->widget()->parentWidget()->setVisible(lin || circ || cur);
    form_->labelForField(count1_->widget()->parentWidget())->setVisible(lin || circ || cur);
    dimRow(spacing1_->widget())->parentWidget()->setVisible(lin);
    form_->labelForField(dimRow(spacing1_->widget())->parentWidget())->setVisible(lin);
    curveLabel_->setFieldVisible(cur);
    sketchLabel_->setFieldVisible(pts);
    refPointsLabel_->setFieldVisible(pts);
    boundaryLabel_->setFieldVisible(fil);
    if (!mirror_) {
        planeLabel_->widget()->setVisible(tab);
        form_->labelForField(planeLabel_->widget())->setVisible(tab);
        planeItems_->widget()->setVisible(tab);
    }
    curveSpacing_->widget()->setEnabled(curveSpacingOn_->isChecked());
    changed();
}

void PatternPanel::startNew(const std::optional<std::string>&) { startNewMode("linear"); }

void PatternPanel::startNewMode(const std::string& m) {
    loadTolerances(Json::object());
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    features_.clear();
    {
        const QSignalBlocker b(wholeBody_);
        wholeBody_->setChecked(false);
        const QSignalBlocker bm(mirrorOnly_);
        mirrorOnly_->setChecked(false);
    }
    keptDef_ = nullptr;
    skip_->clear();
    ref1_.setInput(m == "circular" ? "axis" : "direction");
    ref2_.clear();
    planeSel_.clear();
    pickTargets_.clear();
    last_ = nullptr;
    armed_ = 0;
    const auto units = api_variables::of(model_.session()).units();
    const QString spacing = plainNumber(PATTERN_DEFAULT_SPACING_MM / expr::lengthFactor(units.length));
    {
        const QSignalBlocker b(mode_), b2(dir2_);
        mode_->setCurrentIndex(std::max(0, mode_->findData(QString::fromStdString(m))));
        dir2_->setChecked(false);
    }
    count1_->widget()->setText(QString::number(m == "circular" ? PATTERN_DEFAULT_COUNT_CIRCULAR : PATTERN_DEFAULT_COUNT_LINEAR));
    count2_->widget()->setText("2");
    curve_ = nullptr;
    boundary_ = nullptr;
    sketch_.clear();
    refPoints_.clear();
    {
        const QSignalBlocker b1(curveSpacingOn_), b2(tangent_), b3(table_), b4(grid_);
        curveSpacingOn_->setChecked(false);
        tangent_->setChecked(false);
        table_->setRowCount(1);
        for (int c = 0; c < table_->columnCount(); ++c) table_->setItem(0, c, new QTableWidgetItem);
        grid_->setCurrentIndex(0);
    }
    curveSpacing_->widget()->setText(spacing);
    fillSpacing_->widget()->setText(spacing);
    margin_->widget()->setText("0");
    revCurve_->setChecked(false);
    spacing1_->widget()->setText(spacing);
    spacing2_->widget()->setText(spacing);
    angle_->widget()->setText(plainNumber(360.0 * (std::numbers::pi / 180) / expr::angleFactor(units.angle)));
    rev1_->setChecked(false);
    rev2_->setChecked(false);
    revC_->setChecked(false);
    applyMode();
}

void PatternPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || !f->pattern()) return;
    const Json& def = f->pattern()->def();
    const std::string m = mirror_ ? std::string("linear") : def.value("mode", std::string("linear"));
    const bool kept = m != "linear" && m != "circular" && m != "curve" && m != "points" && m != "table" && m != "fill";
    startNewMode(kept ? std::string("linear") : m);
    if (!mirror_ && !kept) {
        const QSignalBlocker b(mode_);
        mode_->setCurrentIndex(std::max(0, mode_->findData(QString::fromStdString(m))));
        if (m == "table") planeSel_.setInput("plane");
    }
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    for (const auto& x : def["features"]) features_.push_back(x);
    {
        const QSignalBlocker b(wholeBody_);
        wholeBody_->setChecked(def.value("body", false));
        const QSignalBlocker bm(mirrorOnly_);
        mirrorOnly_->setChecked(def.value("mirrorOnly", false));
    }
    if (!mirror_ && def.contains("skip") && def["skip"].is_array()) {
        QStringList l;
        for (const auto& x : def["skip"])
            if (x.is_string()) l << QString::fromStdString(x.get<std::string>());
        skip_->setText(l.join(", "));
    }
    if (kept) {
        keptDef_ = def;
    } else if (!mirror_ && (m == "curve" || m == "points" || m == "table" || m == "fill")) {
        if (m == "curve") {
            curve_ = def["curve"];
            count1_->widget()->setText(QString::fromStdString(def["count"].get<std::string>()));
            if (def.contains("spacing")) {
                curveSpacingOn_->setChecked(true);
                curveSpacing_->widget()->setText(displayExpr(def["spacing"].get<std::string>(), d->lengthUnit()));
            }
            revCurve_->setChecked(def.value("reverse", false));
            tangent_->setChecked(def.value("orient", std::string("keep")) == "tangent");
        } else if (m == "points") {
            sketch_ = def.value("sketch", std::string());
            if (def.contains("refPoints"))
                for (const auto& r : def["refPoints"]) refPoints_.push_back(r);
        } else if (m == "table") {
            planeSel_.setValue(def["plane"], valueLabel(def["plane"]));
            const QSignalBlocker b(table_);
            table_->setRowCount(0);
            for (const auto& r : def["rows"]) {
                const int i = table_->rowCount();
                table_->insertRow(i);
                const char* keys[4] = {"x", "y", "z", "angle"};
                for (int c = 0; c < 4; ++c) {
                    QString t;
                    if (r.contains(keys[c])) t = displayExpr(r[keys[c]].get<std::string>(), c == 3 ? d->angleUnit() : d->lengthUnit());
                    table_->setItem(i, c, new QTableWidgetItem(t));
                }
            }
        } else {
            boundary_ = def["boundary"];
            const QSignalBlocker b(grid_);
            grid_->setCurrentIndex(std::max(0, grid_->findData(QString::fromStdString(def.value("grid", std::string("square"))))));
            fillSpacing_->widget()->setText(displayExpr(def["spacing"].get<std::string>(), d->lengthUnit()));
            margin_->widget()->setText(def.contains("margin") ? displayExpr(def["margin"].get<std::string>(), d->lengthUnit()) : QString("0"));
        }
    } else if (mirror_) {
        planeSel_.setValue(def["plane"], valueLabel(def["plane"]));
    } else if (def["mode"] == "linear") {
        const auto& dirs = def["directions"];
        ref1_.setValue(dirs[0]["ref"], valueLabel(dirs[0]["ref"]));
        count1_->widget()->setText(QString::fromStdString(dirs[0]["count"].get<std::string>()));
        spacing1_->widget()->setText(displayExpr(dirs[0]["spacing"].get<std::string>(), d->lengthUnit()));
        rev1_->setChecked(dirs[0].value("reverse", false));
        if (dirs.size() > 1) {
            const QSignalBlocker b(dir2_);
            dir2_->setChecked(true);
            ref2_.setValue(dirs[1]["ref"], valueLabel(dirs[1]["ref"]));
            count2_->widget()->setText(QString::fromStdString(dirs[1]["count"].get<std::string>()));
            spacing2_->widget()->setText(displayExpr(dirs[1]["spacing"].get<std::string>(), d->lengthUnit()));
            rev2_->setChecked(dirs[1].value("reverse", false));
        }
    } else {
        ref1_.setValue(def["axis"], valueLabel(def["axis"]));
        count1_->widget()->setText(QString::fromStdString(def["count"].get<std::string>()));
        angle_->widget()->setText(displayExpr(def["angle"].get<std::string>(), d->angleUnit()));
        revC_->setChecked(def.value("reverse", false));
    }
    applyMode();
}

bool PatternPanel::toggleFeature(const std::string& featureId) {
    const auto f = model_.doc()->active().find(featureId);
    const bool tool = f && api_features::Features::isPatternSource(f->type()) && (!editing_ || *editing_ != featureId);
    if (!tool) return false;
    auto it = std::find(features_.begin(), features_.end(), featureId);
    if (it != features_.end()) features_.erase(it);
    else features_.push_back(featureId);
    changed();
    return true;
}

bool PatternPanel::toggleRefPoint(const std::string& id) {
    const auto it = std::find(refPoints_.begin(), refPoints_.end(), id);
    if (it != refPoints_.end()) refPoints_.erase(it);
    else refPoints_.push_back(id);
    last_ = nullptr;
    changed();
    return true;
}

FeaturePanel::PickOutcome PatternPanel::pickTree(const TreePick& p) {
    bool ok = false;
    if (p.target) ok = pick(*p.target);
    else if (!p.feature.empty()) {
        const auto f = model_.doc()->active().find(p.feature);
        if (f && f->revolve() && directionArmed()) ok = pick({PickTarget::Kind::Axis, {}, p.feature});
        else if (f && f->type() == doc::FeatureType::Point && !mirror_ && mode() == "points") {
            ok = toggleRefPoint(p.feature);
        } else if (f && f->type() == doc::FeatureType::Sketch && !mirror_ && (mode() == "points" || mode() == "fill")) {
            if (mode() == "points") sketch_ = p.feature;
            else boundary_ = {{"sketch", p.feature}};
            changed();
            ok = true;
        } else ok = toggleFeature(p.feature);
    }
    return ok ? PickOutcome::Taken : PickOutcome::Refused;
}

QString PatternPanel::neededInTree() const {
    QString h = needed();
    const QString required = QString::fromUtf8(txt("ui.main.required"));
    if (h.startsWith(required)) h = h.mid(required.size());
    return txt("ui.main.requiredExtrudeOrRevolveIn") + h;
}

void PatternPanel::removeItem(SelectionField& f, int i) {
    if (f.hasSet() && i < int(f.picks().size())) {
        const std::string ref = f.picks()[size_t(i)];
        f.click(ref, selectionState());
    } else {
        f.clear();
    }
}

QString PatternPanel::valueLabel(const Json& r) const {
    if (!r.is_object()) return {};
    const auto st = selectionState();
    auto& s = model_.session();
    if (r.contains("normal")) return text("ui.sel.normal", {{"a", valueLabel(r["normal"])}});
    if (r.contains("datum")) return objectCaption(s, r["datum"], CaptionStyle::Candidate, st);
    if (r.contains("sketchLine")) return objectCaption(s, r["sketchLine"].value("sketch", std::string()) + ":" + r["sketchLine"].value("entity", std::string()), CaptionStyle::Candidate, st);
    for (const char* k : {"edge", "face", "feature", "revolveAxis"})
        if (r.contains(k) && r[k].is_string()) return objectCaption(s, r[k], CaptionStyle::Candidate, st);
    return {};
}

std::string PatternPanel::instanceLabelOf(const std::string& name) const {
    if (mirror_) return {};
    const std::string id = editing_ ? *editing_ : "f" + std::to_string(model_.doc()->counters().feature);
    const std::string key = id + ".copy(";
    for (size_t at = name.find(key); at != std::string::npos; at = name.find(key, at + 1)) {
        if (at > 0 && (std::isalnum(static_cast<unsigned char>(name[at - 1])) || name[at - 1] == '_')) continue;
        const size_t b = at + key.size(), e = name.find(',', b);
        if (e != std::string::npos && e > b) return name.substr(b, e - b);
    }
    return {};
}

Json PatternPanel::tableRows() const {
    Json rows = Json::array();
    const char* keys[4] = {"x", "y", "z", "angle"};
    for (int r = 0; r < table_->rowCount(); ++r) {
        Json row = Json::object();
        for (int c = 0; c < 4; ++c)
            if (const auto* it = table_->item(r, c); it && !it->text().trimmed().isEmpty()) row[keys[c]] = normalizeExprInput(it->text());
        if (!row.empty()) rows.push_back(row);
    }
    return rows;
}

bool PatternPanel::pasteCsv(const QString& text) {
    std::vector<QStringList> rows;
    static const QRegularExpression sep("[\\t;,]");
    for (QString line : text.split(QRegularExpression("[\\r\\n]+"), Qt::SkipEmptyParts)) {
        QStringList cells = line.split(sep);
        for (auto& c : cells) c = c.trimmed();
        while (!cells.isEmpty() && cells.back().isEmpty()) cells.removeLast();
        if (cells.isEmpty()) continue;
        if (!parseDecimal(cells[0]) && rows.empty()) continue;
        rows.push_back(cells);
    }
    if (rows.empty()) return false;
    {
        const QSignalBlocker b(table_);
        table_->setRowCount(0);
        for (const auto& r : rows) {
            const int i = table_->rowCount();
            table_->insertRow(i);
            for (int c = 0; c < 4; ++c) table_->setItem(i, c, new QTableWidgetItem(c < r.size() ? r[c] : QString()));
        }
    }
    changed();
    return true;
}

bool PatternPanel::pick(const PickTarget& t) {
    if (!mirror_ && (t.kind == PickTarget::Kind::Face || t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Vertex))
        if (const std::string l = instanceLabelOf(t.name); !l.empty()) {
            auto labels = skipLabels();
            if (auto it = std::find(labels.begin(), labels.end(), l); it != labels.end()) labels.erase(it);
            else labels.push_back(l);
            QStringList out;
            for (const auto& x : labels) out << QString::fromStdString(x);
            skip_->setText(out.join(", "));
            last_ = nullptr;
            changed();
            return true;
        }
    if (!mirror_ && keptDef_.is_null()) {
        const std::string m = mode();
        if (m == "curve") {
            if (t.kind == PickTarget::Kind::Edge) curve_ = {{"edge", t.name}};
            else if (t.kind == PickTarget::Kind::SketchEntity) curve_ = {{"sketchCurve", {{"sketch", t.body}, {"entity", t.name}}}};
            else return false;
            last_ = nullptr;
            changed();
            return true;
        }
        if (m == "points") {
            if (t.kind == PickTarget::Kind::Origin && t.name.rfind("point:", 0) == 0) return toggleRefPoint(t.name.substr(6));
            if (t.kind != PickTarget::Kind::Region && t.kind != PickTarget::Kind::SketchEntity) return false;
            sketch_ = t.body;
            last_ = nullptr;
            changed();
            return true;
        }
        if (m == "fill") {
            if (t.kind == PickTarget::Kind::Region) boundary_ = {{"sketch", t.body}, {"region", t.name}};
            else if (t.kind == PickTarget::Kind::Face) boundary_ = {{"face", t.name}};
            else return false;
            last_ = nullptr;
            changed();
            return true;
        }
    }
    const std::string ref = pickRef(t);
    if (ref.empty()) {
        last_ = nullptr;
        return false;
    }
    const bool lin = mode() == "linear";
    const bool two = lin && dir2_->isChecked();
    auto has = [&](const SelectionField& f) { return std::find(f.picks().begin(), f.picks().end(), ref) != f.picks().end(); };
    SelectionField* f = ref1_.get();
    if (mirror_ || mode() == "table") f = planeSel_.get();
    else if (two && has(ref2_)) f = ref2_.get();
    else if (two && !has(ref1_) && armed_ == 2) f = ref2_.get();
    else if (two && !has(ref1_) && armed_ != 1 && ref1_.hasValue() && !(ref1_.hasSet() && ref1_.extensible())) f = ref2_.get();
    pickTargets_[ref] = t;
    last_ = f;
    const auto outcome = f->click(ref, selectionState());
    if (outcome == SelectionField::Outcome::Rejected) return false;
    if (outcome == SelectionField::Outcome::Accepted || outcome == SelectionField::Outcome::Removed) armed_ = 0;
    changed();
    return true;
}

QString PatternPanel::needed() const {
    if (last_ && !last_->hint().isEmpty()) return last_->hint();
    if (!mirror_ && keptDef_.is_null()) {
        const std::string m = mode();
        if (m == "curve") return txt("ui.feature.requiredCurve");
        if (m == "points") return txt("ui.feature.patternNeedSketch");
        if (m == "fill") return txt("ui.feature.patternNeedBoundary");
    }
    return text(mirror_ || mode() == "table" ? "ui.sel.need.plane" : mode() == "linear" ? "ui.sel.need.direction" : "ui.sel.need.axis");
}

std::vector<PickTarget> PatternPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    auto add = [&](const SelectionField& f) {
        for (const auto& r : f.picks())
            if (auto it = pickTargets_.find(r); it != pickTargets_.end()) out.push_back(it->second);
        if (f.picks().empty() && f.hasValue())
            if (auto t = refTarget(f.value()); t && f.aux().empty()) out.push_back(*t);
    };
    if (mirror_ || mode() == "table") {
        add(planeSel_);
        return out;
    }
    if (mode() == "curve" && curve_.is_object()) {
        if (curve_.contains("sketchCurve"))
            out.push_back({PickTarget::Kind::SketchEntity, curve_["sketchCurve"].value("sketch", std::string()), curve_["sketchCurve"].value("entity", std::string())});
        else if (auto t = refTarget(curve_)) out.push_back(*t);
        return out;
    }
    if (mode() == "fill" && boundary_.is_object()) {
        if (boundary_.contains("face")) out.push_back({PickTarget::Kind::Face, {}, boundary_["face"]});
        else if (boundary_.contains("region")) out.push_back({PickTarget::Kind::Region, boundary_.value("sketch", std::string()), boundary_["region"]});
        return out;
    }
    if (mode() == "points" || mode() == "fill") return out;
    add(ref1_);
    if (mode() == "linear" && dir2_->isChecked()) add(ref2_);
    return out;
}

std::vector<Json> PatternPanel::aux() const {
    if (mirror_ || mode() == "table") return planeSel_.aux();
    if (mode() == "curve" || mode() == "points" || mode() == "fill") return {};
    std::vector<Json> out = ref1_.aux();
    if (mode() == "linear" && dir2_->isChecked()) out.insert(out.end(), ref2_.aux().begin(), ref2_.aux().end());
    return out;
}

bool PatternPanel::selectionPending() const {
    if (mirror_ || mode() == "table") return planeSel_.pending();
    if (mode() == "curve" || mode() == "points" || mode() == "fill") return false;
    return ref1_.pending() || (mode() == "linear" && dir2_->isChecked() && ref2_.pending());
}

bool PatternPanel::canAccept() const {
    if (selectionPending()) return false;
    const bool sources = !features_.empty() || wholeBody_->isChecked();
    if (mirror_) return sources && planeSel_.hasValue();
    if (!keptDef_.is_null()) return sources;
    if (!sources) return false;
    const std::string m = mode();
    if (m == "curve") return curve_.is_object();
    if (m == "points") return !sketch_.empty() || !refPoints_.empty();
    if (m == "table") return planeSel_.hasValue() && !tableRows().empty();
    if (m == "fill") return boundary_.is_object();
    if (!ref1_.hasValue()) return false;
    return mode() != "linear" || !dir2_->isChecked() || ref2_.hasValue();
}

std::string PatternPanel::operation() const {
    const auto d = model_.doc();
    int best = -1;
    std::string op = "add";
    for (const auto& id : features_) {
        const int i = d->active().indexOf(id);
        const auto f = d->active().find(id);
        if (!f || (best >= 0 && i > best)) continue;
        best = i;
        op = sourceOperation(*d, *f);
    }
    return op == "new" ? "add" : op;
}

void PatternPanel::updateLabels() {
    const auto d = model_.doc();
    std::vector<SelectionItem> featureItems;
    for (const auto& id : features_)
        if (const auto f = d->active().find(id)) featureItems.push_back({QString::fromStdString(f->name()), {}, id});
    auto refText = [this](const SelectionField& f) {
        QString t = f.hasValue() ? f.label() : QString(txt("ui.feature.select"));
        if (const auto* c = f.current()) t = candidateLabel(model_.session(), *c, selectionState()) + txt("ui.feature.waitsForYes");
        else if (f.hasSet() && !f.hint().isEmpty() && !f.hasValue()) t = f.hint();
        return t;
    };
    const bool two = !mirror_ && mode() == "linear" && dir2_->isChecked();
    const bool toRef2 = two && (armed_ == 2 || (armed_ != 1 && ref1_.hasValue() && !(ref1_.hasSet() && ref1_.extensible())));
    ref1Label_->setActive(!toRef2);
    ref2Label_->setActive(toRef2);
    featuresLabel_->setSelection(std::move(featureItems));
    auto refItem = [this](const SelectionField& f, QLabel* field) {
        std::vector<SelectionItem> out;
        if (field->isHidden()) return out;
        if (f.hasSet())
            for (const auto& r : f.picks()) {
                SelectionItem it{objectCaption(model_.session(), r, CaptionStyle::Candidate, selectionState()), {}, {}};
                if (auto t = pickTargets_.find(r); t != pickTargets_.end()) it.targets.push_back(t->second);
                else if (auto t2 = pickTargetOf(r)) it.targets.push_back(*t2);
                out.push_back(std::move(it));
            }
        else if (f.hasValue()) {
            SelectionItem it{f.label(), {}, {}};
            if (auto t = refTarget(f.value())) it.targets.push_back(*t);
            out.push_back(std::move(it));
        }
        return out;
    };
    ref1Label_->setSelection(refItem(ref1_, ref1Label_->widget()), refText(ref1_));
    ref2Label_->setSelection(refItem(ref2_, ref2Label_->widget()), refText(ref2_));
    planeLabel_->setSelection(refItem(planeSel_, planeLabel_->widget()), refText(planeSel_));
    auto& s = model_.session();
    std::vector<SelectionItem> ci, si, bi;
    if (curve_.is_object()) {
        const std::string key = curve_.contains("sketchCurve")
                                    ? curve_["sketchCurve"].value("sketch", std::string()) + ":" + curve_["sketchCurve"].value("entity", std::string())
                                    : curve_.value("edge", std::string());
        ci.push_back({objectCaption(s, key, CaptionStyle::Candidate, selectionState()), selectedTargets(), {}});
    }
    if (!sketch_.empty())
        if (const auto f = d->active().find(sketch_)) si.push_back({QString::fromStdString(f->name()), {}, sketch_});
    if (boundary_.is_object()) {
        QString cap;
        if (boundary_.contains("face")) cap = objectCaption(s, boundary_["face"].get<std::string>(), CaptionStyle::Candidate, selectionState());
        else if (const auto f = d->active().find(boundary_.value("sketch", std::string())))
            cap = boundary_.contains("region") ? text("ui.feature.patternRegionOf", {{"a", QString::fromStdString(f->name())}}) : QString::fromStdString(f->name());
        bi.push_back({cap, {}, {}});
    }
    curveLabel_->setSelection(std::move(ci));
    sketchLabel_->setSelection(std::move(si));
    std::vector<SelectionItem> ri;
    for (const auto& r : refPoints_)
        if (const auto f = d->active().find(r)) ri.push_back({QString::fromStdString(f->name()), {{PickTarget::Kind::Origin, {}, refPointPickName(r)}}, {}});
    refPointsLabel_->setSelection(std::move(ri));
    boundaryLabel_->setSelection(std::move(bi));
    showExprState(curveSpacing_, expr::LENGTH);
    showExprState(fillSpacing_, expr::LENGTH);
    showExprState(margin_, expr::LENGTH);
    showExprState(count1_, expr::DIMLESS);
    showExprState(count2_, expr::DIMLESS);
    showExprState(spacing1_, expr::LENGTH);
    showExprState(spacing2_, expr::LENGTH);
    showExprState(angle_, expr::ANGLE);
}

Json PatternPanel::definition() const {
    const auto d = model_.doc();
    if (mirror_) {
        Json def = {{"type", "mirror"}, {"features", features_}, {"plane", planeSel_.hasValue() ? planeSel_.value() : Json(nullptr)}};
        if (wholeBody_->isChecked()) def["body"] = true;
        if (mirrorOnly_->isChecked()) def["body"] = true, def["mirrorOnly"] = true, def["features"] = Json::array();
        return def;
    }
    if (!keptDef_.is_null()) {
        Json def = keptDef_;
        for (const char* key : {"id", "name", "suppressed", "tolerances", "refHints"}) def.erase(key);
        def["type"] = "pattern";
        def["features"] = features_;
        def.erase("skip");
        def.erase("body");
        if (wholeBody_->isChecked()) def["body"] = true;
        if (const auto sk = skipLabels(); !sk.empty()) def["skip"] = sk;
        return def;
    }
    Json def = {{"type", "pattern"}, {"mode", mode()}, {"features", features_}};
    if (wholeBody_->isChecked()) def["body"] = true;
    if (const auto sk = skipLabels(); !sk.empty()) def["skip"] = sk;
    auto count = [](ExprField* f) {
        const std::string t = f->expression();
        return t.empty() ? std::string("1") : t;
    };
    if (mode() == "curve") {
        def["curve"] = curve_;
        def["count"] = count(count1_);
        if (curveSpacingOn_->isChecked()) def["spacing"] = curveSpacing_->expression();
        if (revCurve_->isChecked()) def["reverse"] = true;
        if (tangent_->isChecked()) def["orient"] = "tangent";
    } else if (mode() == "points") {
        if (!sketch_.empty() || refPoints_.empty()) def["sketch"] = sketch_;
        if (!refPoints_.empty()) def["refPoints"] = refPoints_;
    } else if (mode() == "table") {
        def["plane"] = planeSel_.hasValue() ? planeSel_.value() : Json(nullptr);
        def["rows"] = tableRows();
    } else if (mode() == "fill") {
        def["boundary"] = boundary_;
        def["grid"] = grid_->current().toStdString();
        def["spacing"] = fillSpacing_->expression();
        if (const std::string mg = margin_->expression(); !mg.empty()) def["margin"] = mg;
    } else if (mode() == "linear") {
        auto dir = [&](const SelectionField& r, int auxOffset, ExprField* c, ExprField* s, QToolButton* rev) {
            Json j = {{"ref", r.hasValue() ? shiftAux(r.value(), auxOffset) : Json(nullptr)}, {"count", count(c)},
                           {"spacing", s->expression()}};
            if (rev->isChecked()) j["reverse"] = true;
            return j;
        };
        def["directions"] = Json::array({dir(ref1_, 0, count1_, spacing1_, rev1_)});
        if (dir2_->isChecked()) def["directions"].push_back(dir(ref2_, int(ref1_.aux().size()), count2_, spacing2_, rev2_));
    } else {
        def["axis"] = ref1_.hasValue() ? ref1_.value() : Json(nullptr);
        def["count"] = count(count1_);
        def["angle"] = angle_->expression();
        if (revC_->isChecked()) def["reverse"] = true;
    }
    return def;
}

void ExtrudePanel::updateEndTypes() {
    const bool cut = operation() == "cut" || operation() == "intersect";
    if (auto* m = qobject_cast<QStandardItemModel*>(endType_->model()))
        if (QStandardItem* it = m->item(3)) it->setEnabled(cut);
    if (!cut && endType_->currentIndex() == 3) endType_->setCurrentIndex(2);
}

std::string PatternPanel::manipParam() const {
    if (mirror_) return {};
    return mode() == "linear" ? "/directions/0/spacing" : mode() == "circular" ? "/angle" : "";
}

double PatternPanel::manipulatorScale() const {
    const auto a = dimManipulatorArrow(model_.session(), definition(), editing_, manipParam());
    return a ? a->scale : 1;
}

std::optional<LengthManipulatorSource::Axis> PatternPanel::manipulatorAxis() const {
    return dimManipulatorAxis(dimManipulatorArrow(model_.session(), definition(), editing_, manipParam()));
}

std::optional<double> PatternPanel::manipulatorValueMm() const { return dimManipulatorValue(model_.session(), manipField(), manipulatorAngular()); }

QString PatternPanel::manipulatorText() const { return manipField()->widget()->text(); }

void PatternPanel::setFromManipulator(double v0, bool, double along) {
    dimManipulatorSet(model_.session(), manipField(), manipulatorAngular(), v0, along);
    changed();
}

void PatternPanel::restoreManipulator(const QString& text, bool) {
    manipField()->widget()->setText(text);
    changed();
}

}
