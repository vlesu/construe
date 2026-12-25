// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel.h"

#include "app_features/widgets.h"
#include "app_features/panel_model.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "api_geometry/geometry.h"
#include "api_variables/variables.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>

namespace construe::app {

namespace {

const char* const CURVE_LIMITS[2] = {"from", "to"};
const char* const SURF_LIMITS[4] = {"uFrom", "uTo", "vFrom", "vTo"};
const char* const XYZ[3] = {"x", "y", "z"};

}

ParamPanel::ParamPanel(PanelModel& model, bool surface, QWidget* parent)
    : FeaturePanel(model, txt(surface ? "ui.param.surfaceTitle" : "ui.param.curveTitle"), parent, Profiles::Hidden), surface_(surface) {
    setObjectName(surface ? "paramSurfacePanel" : "paramCurvePanel");
    mode_ = new QComboBox;
    mode_->setObjectName("paramMode");
    mode_->addItem(txt("ui.param.byFormulas"), QString("formula"));
    mode_->addItem(txt("ui.param.byTable"), QString("table"));
    form_->addRow(txt("ui.common.type"), mode_);
    csys_ = addSelectionField("paramCsys", txt("ui.param.csys"), txt("ui.param.selectCsys"), [this](int) {
        csysPick_.reset();
        changed();
    });
    auto row = [&](const QString& label, QWidget* w, std::vector<QWidget*>& rows) {
        form_->addRow(label, w);
        rows.push_back(w);
        if (QWidget* l = form_->labelForField(w)) rows.push_back(l);
    };
    auto field = [&](const char* name) {
        ExprField* f = newNumberField();
        f->setChecker(nullptr, std::nullopt);
        f->widget()->setObjectName(QString("param_") + name);
        connect(f->widget(), &QLineEdit::textEdited, this, &ParamPanel::changed);
        return f;
    };
    if (!surface) {
        param_ = new QComboBox;
        param_->setObjectName("paramName");
        for (const char* n : {"t", "s", "u", "v", "w"}) param_->addItem(QString::fromLatin1(n), QString::fromLatin1(n));
        row(txt("ui.param.parameter"), param_, formulaRows_);
        connect(param_, &QComboBox::currentIndexChanged, this, &ParamPanel::changed);
        const char* labels[2] = {"ui.param.from", "ui.param.to"};
        for (int i = 0; i < 2; ++i) limits_.push_back(field(CURVE_LIMITS[i])), row(txt(labels[i]), limits_.back()->widget(), formulaRows_);
    } else {
        auto names = [&](QComboBox*& c, const char* name, const char* label, const char* initial) {
            c = new QComboBox;
            c->setObjectName(name);
            for (const char* n : {"t", "s", "u", "v", "w"}) c->addItem(QString::fromLatin1(n), QString::fromLatin1(n));
            c->setCurrentIndex(c->findData(QString::fromLatin1(initial)));
            row(txt(label), c, formulaRows_);
            connect(c, &QComboBox::currentIndexChanged, this, [this] {
                updateLimitLabels();
                changed();
            });
        };
        names(paramU_, "paramNameU", "ui.param.parameter1", "u");
        names(paramV_, "paramNameV", "ui.param.parameter2", "v");
        for (int i = 0; i < 4; ++i) {
            limits_.push_back(field(SURF_LIMITS[i]));
            auto* caption = new QLabel;
            form_->addRow(caption, limits_.back()->widget());
            formulaRows_.push_back(limits_.back()->widget());
            formulaRows_.push_back(caption);
        }
        updateLimitLabels();
    }
    for (int i = 0; i < 3; ++i) xyz_[i] = field(XYZ[i]), row(QString::fromLatin1(XYZ[i]).toUpper(), xyz_[i]->widget(), formulaRows_);
    tolerance_ = field("tolerance");
    tolerance_->setAllowEmpty(true);
    tolerance_->widget()->setPlaceholderText(txt("ui.param.defaultTolerance"));
    form_->addRow(txt("ui.param.tolerance"), tolerance_->widget());
    load_ = new QPushButton(txt("ui.param.loadFile"));
    load_->setObjectName("paramLoadFile");
    reload_ = new QPushButton(txt("ui.param.reloadFile"));
    reload_->setObjectName("paramReloadFile");
    auto* buttons = new QWidget;
    auto* bl = new QHBoxLayout(buttons);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->addWidget(load_);
    bl->addWidget(reload_);
    row(QString(), buttons, tableRows_);
    unit_ = new QComboBox;
    unit_->setObjectName("paramTableUnit");
    unit_->addItem(txt("ui.param.unitMm"), QString("mm"));
    unit_->addItem(txt("ui.param.unitCm"), QString("cm"));
    unit_->addItem(txt("ui.param.unitM"), QString("m"));
    unit_->addItem(txt("ui.param.unitIn"), QString("in"));
    row(txt("ui.param.fileUnits"), unit_, tableRows_);
    connect(load_, &QPushButton::clicked, this, [this] {
        const QFileDialog::Options opt = testMode ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
        const QString path = QFileDialog::getOpenFileName(this, txt("ui.param.loadFile"), {}, txt("ui.param.tableFiles"), nullptr, opt);
        if (!path.isEmpty()) loadTable(path);
    });
    connect(reload_, &QPushButton::clicked, this, [this] {
        if (source_.empty()) return;
        if (!QFileInfo::exists(QString::fromStdString(source_))) {
            setPreviewMessage(text("ui.param.fileMissing", {{"file", QFileInfo(QString::fromStdString(source_)).fileName()}}), false);
            return;
        }
        loadTable(QString::fromStdString(source_));
    });
    if (!surface) {
        fit_ = new QComboBox;
        fit_->setObjectName("paramFit");
        fit_->addItem(txt("ui.param.fitInterpolate"), QString("interpolate"));
        fit_->addItem(txt("ui.param.fitSmooth"), QString("smooth"));
        row(txt("ui.param.fit"), fit_, tableRows_);
        connect(fit_, &QComboBox::currentIndexChanged, this, &ParamPanel::changed);
        points_ = new QTableWidget(0, 3);
        points_->setObjectName("paramPoints");
        points_->setHorizontalHeaderLabels({"X", "Y", "Z"});
        points_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        points_->setMinimumHeight(140);
        row(QString(), points_, tableRows_);
        connect(points_, &QTableWidget::cellChanged, this, [this] {
            readPoints();
            changed();
        });
        addPoint_ = new QPushButton(txt("ui.param.addPoint"));
        addPoint_->setObjectName("paramAddPoint");
        removePoint_ = new QPushButton(txt("ui.param.removePoint"));
        removePoint_->setObjectName("paramRemovePoint");
        auto* pb = new QWidget;
        auto* pl = new QHBoxLayout(pb);
        pl->setContentsMargins(0, 0, 0, 0);
        pl->addWidget(addPoint_);
        pl->addWidget(removePoint_);
        row(QString(), pb, tableRows_);
        connect(addPoint_, &QPushButton::clicked, this, [this] {
            const int at = points_->currentRow() >= 0 ? points_->currentRow() + 1 : int(pts_.size());
            const Point3 p = pts_.empty() ? Point3::Zero() : pts_[size_t(std::max(0, at - 1))];
            pts_.insert(pts_.begin() + at, p);
            params_.clear();
            fillPoints();
            points_->setCurrentCell(at, 0);
            changed();
        });
        connect(removePoint_, &QPushButton::clicked, this, [this] {
            const int r = points_->currentRow();
            if (r < 0 || r >= int(pts_.size())) return;
            pts_.erase(pts_.begin() + r);
            params_.clear();
            fillPoints();
            changed();
        });
    } else {
        gridInfo_ = new QLabel;
        gridInfo_->setObjectName("paramGridInfo");
        row(QString(), gridInfo_, tableRows_);
    }
    bindParam(mode_, {"mode"});
    bindParam(csys_->widget(), {"csys"});
    if (param_) bindParam(param_, {"param"});
    if (paramU_) bindParam(paramU_, {"paramU"}), bindParam(paramV_, {"paramV"});
    for (size_t i = 0; i < limits_.size(); ++i) bindParam(limits_[i], {surface ? SURF_LIMITS[i] : CURVE_LIMITS[i]});
    for (int i = 0; i < 3; ++i) bindParam(xyz_[i], {XYZ[i]});
    bindParam(tolerance_->widget(), {"tolerance"});
    bindParam(unit_, {"table.unit"});
    if (fit_) bindParam(fit_, {"table.fit"});
    if (points_) bindParam(points_, {"table.points", "table.params"});
    if (gridInfo_) bindParam(gridInfo_, {"table.rows"});
    if (param_) addSectionOf("paramNames", "ui.panelSection.paramNames", {param_});
    else addSectionOf("paramNames", "ui.panelSection.paramNames", {paramU_, paramV_});
    if (points_) addSectionOf("paramPoints", "ui.panelSection.points", {points_, addPoint_});
    addSectionOf("paramCsysTolerance", "ui.panelSection.csysTolerance", {csys_->widget(), csys_->items()->widget(), tolerance_->widget()});
    connect(mode_, &QComboBox::currentIndexChanged, this, [this] { applyMode(); });
}

std::string ParamPanel::mode() const { return mode_->currentData().toString().toStdString(); }

void ParamPanel::updateLimitLabels() {
    if (!paramU_) return;
    const char* keys[4] = {"ui.param.uFrom", "ui.param.uTo", "ui.param.vFrom", "ui.param.vTo"};
    for (int i = 0; i < 4; ++i)
        if (auto* l = qobject_cast<QLabel*>(form_->labelForField(limits_[size_t(i)]->widget())))
            l->setText(text(keys[i], {{"param", (i < 2 ? paramU_ : paramV_)->currentData().toString()}}));
}

bool ParamPanel::sameParams() const { return paramU_ && paramU_->currentData() == paramV_->currentData(); }

double ParamPanel::unitMm() const {
    const QString u = unit_->currentData().toString();
    return u == "cm" ? 10.0 : u == "m" ? 1000.0 : u == "in" ? 25.4 : 1.0;
}

void ParamPanel::applyMode() {
    const bool formula = mode() == "formula";
    for (QWidget* w : formulaRows_) w->setVisible(formula);
    for (QWidget* w : tableRows_) w->setVisible(!formula);
    changed();
}

void ParamPanel::fillPoints() {
    if (!points_) return;
    const QSignalBlocker b(points_);
    const double u = expr::lengthFactor(api_variables::of(model_.session()).units().length);
    points_->setRowCount(int(pts_.size()));
    for (int i = 0; i < int(pts_.size()); ++i)
        for (int k = 0; k < 3; ++k) points_->setItem(i, k, new QTableWidgetItem(plainNumber(pts_[size_t(i)][k] / u)));
}

void ParamPanel::readPoints() {
    const double u = expr::lengthFactor(api_variables::of(model_.session()).units().length);
    for (int i = 0; i < points_->rowCount() && i < int(pts_.size()); ++i)
        for (int k = 0; k < 3; ++k) {
            const QTableWidgetItem* it = points_->item(i, k);
            if (const auto v = it ? parseDecimal(it->text()) : std::nullopt) pts_[size_t(i)][k] = *v * u;
        }
}

bool ParamPanel::loadTable(const QString& path) {
    auto r = api_geometry::Geometry::readPointTable(path.toStdString(), surface_, unitMm());
    if (!r) {
        setPreviewMessage(errorText(r.error()), true);
        return false;
    }
    source_ = path.toStdString();
    if (surface_) {
        rows_ = r->rows;
    } else {
        pts_ = r->points;
        params_ = r->params;
        fillPoints();
    }
    changed();
    return true;
}

void ParamPanel::startNew(const std::optional<std::string>&) {
    loadTolerances(Json::object());
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    csysPick_.reset();
    source_.clear();
    pts_.clear(), params_.clear(), rows_.clear();
    tableFit_.clear();
    fillPoints();
    if (param_) {
        const QSignalBlocker b(param_);
        param_->setCurrentIndex(0);
        limits_[0]->widget()->setText("0");
        limits_[1]->widget()->setText("360 deg");
        xyz_[0]->widget()->setText("10*cos(t)");
        xyz_[1]->widget()->setText("10*sin(t)");
        xyz_[2]->widget()->setText("");
    } else {
        const QSignalBlocker bu(paramU_), bv(paramV_);
        paramU_->setCurrentIndex(paramU_->findData(QString("u")));
        paramV_->setCurrentIndex(paramV_->findData(QString("v")));
        updateLimitLabels();
        limits_[0]->widget()->setText("0"), limits_[1]->widget()->setText("360 deg"), limits_[2]->widget()->setText("0"), limits_[3]->widget()->setText("180 deg");
        xyz_[0]->widget()->setText("10*sin(v)*cos(u)");
        xyz_[1]->widget()->setText("10*sin(v)*sin(u)");
        xyz_[2]->widget()->setText("10*cos(v)");
    }
    tolerance_->widget()->setText("");
    if (fit_) {
        const QSignalBlocker b(fit_);
        fit_->setCurrentIndex(0);
    }
    {
        const QSignalBlocker b(unit_);
        const double du = expr::lengthFactor(api_variables::of(model_.session()).units().length);
        int best = 0;
        for (int i = 0; i < unit_->count(); ++i) {
            unit_->setCurrentIndex(i);
            if (std::abs(unitMm() - du) < 1e-9) best = i;
        }
        unit_->setCurrentIndex(best);
    }
    const QSignalBlocker b(mode_);
    mode_->setCurrentIndex(0);
    applyMode();
}

void ParamPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || !f->refGeom() || f->type() != (surface_ ? doc::FeatureType::ParamSurface : doc::FeatureType::ParamCurve)) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->refGeom()->def();
    if (def.contains("csys")) csysPick_ = def["csys"].get<std::string>();
    auto str = [&](const char* k) { return def.contains(k) && def[k].is_string() ? QString::fromStdString(def[k].get<std::string>()) : QString(); };
    if (param_) {
        const QSignalBlocker b(param_);
        param_->setCurrentIndex(std::max(0, param_->findData(str("param"))));
    }
    if (paramU_ && def.contains("paramU")) {
        const QSignalBlocker bu(paramU_), bv(paramV_);
        paramU_->setCurrentIndex(std::max(0, paramU_->findData(str("paramU"))));
        paramV_->setCurrentIndex(std::max(0, paramV_->findData(str("paramV"))));
        updateLimitLabels();
    }
    for (size_t i = 0; i < limits_.size(); ++i) limits_[i]->widget()->setText(str(surface_ ? SURF_LIMITS[i] : CURVE_LIMITS[i]));
    for (int i = 0; i < 3; ++i) xyz_[i]->widget()->setText(str(XYZ[i]));
    tolerance_->widget()->setText(str("tolerance"));
    if (def.contains("table")) {
        const Json& t = def["table"];
        source_ = t.value("source", std::string());
        if (t.contains("unit")) {
            const QSignalBlocker b(unit_);
            unit_->setCurrentIndex(std::max(0, unit_->findData(QString::fromStdString(t["unit"].get<std::string>()))));
        }
        auto pt = [](const Json& p) { return Point3(p[0].get<double>(), p[1].get<double>(), p[2].get<double>()); };
        if (surface_) {
            tableFit_ = t.value("fit", std::string());
            for (const auto& r : t["rows"]) {
                rows_.emplace_back();
                for (const auto& p : r) rows_.back().push_back(pt(p));
            }
        } else {
            for (const auto& p : t["points"]) pts_.push_back(pt(p));
            if (t.contains("params"))
                for (const auto& x : t["params"]) params_.push_back(x.get<double>());
            const QSignalBlocker b(fit_);
            fit_->setCurrentIndex(std::max(0, fit_->findData(QString::fromStdString(t.value("fit", std::string("interpolate"))))));
            fillPoints();
        }
    }
    const QSignalBlocker b(mode_);
    mode_->setCurrentIndex(std::max(0, mode_->findData(QString::fromStdString(def.value("mode", std::string("formula"))))));
    applyMode();
}

FeaturePanel::PickOutcome ParamPanel::pickTree(const TreePick& p) {
    if (p.target) return pick(*p.target) ? PickOutcome::Taken : PickOutcome::Refused;
    const auto d = model_.doc();
    if (const auto f = d->active().find(p.feature); f && f->type() == doc::FeatureType::Csys)
        return pick({PickTarget::Kind::Origin, {}, csysPartName(p.feature, {})}) ? PickOutcome::Taken : PickOutcome::Refused;
    return PickOutcome::Refused;
}

bool ParamPanel::pick(const PickTarget& t) {
    if (const auto c = csysPartOf(t.name)) csysPick_ = c->csys;
    else if (t.kind == PickTarget::Kind::Origin) csysPick_.reset();
    else return false;
    changed();
    return true;
}

QString ParamPanel::needed() const {
    if (mode() == "table") return txt(surface_ ? "ui.param.needGrid" : "ui.param.needPoints");
    if (sameParams()) return txt("ui.param.sameParams");
    return txt("ui.param.needCsys");
}

std::vector<PickTarget> ParamPanel::selectedTargets() const {
    if (!csysPick_) return {};
    return {{PickTarget::Kind::Origin, {}, csysPartName(*csysPick_, {})}};
}

bool ParamPanel::canAccept() const {
    if (mode() == "table") return surface_ ? rows_.size() >= 2 && rows_.front().size() >= 2 : pts_.size() >= 2;
    if (sameParams()) return false;
    for (const auto* f : limits_)
        if (f->expression().empty()) return false;
    return !xyz_[0]->expression().empty() && !xyz_[1]->expression().empty() && (!surface_ || !xyz_[2]->expression().empty());
}

void ParamPanel::updateLabels() {
    std::vector<SelectionItem> items;
    if (csysPick_) {
        const PickTarget t{PickTarget::Kind::Origin, {}, csysPartName(*csysPick_, {})};
        const auto d = model_.doc();
        const auto f = d->active().find(*csysPick_);
        items.push_back({QString::fromStdString(f ? f->name() : *csysPick_), {t}, {}});
    }
    csys_->setSelection(items, csysPick_ ? QString() : txt("ui.csys.partOrigin"));
    reload_->setEnabled(!source_.empty());
    if (gridInfo_)
        gridInfo_->setText(text("ui.param.gridInfo", {{"rows", QString::number(rows_.size())},
                                                      {"columns", QString::number(rows_.empty() ? 0 : rows_.front().size())}}));
    if (removePoint_) removePoint_->setEnabled(!pts_.empty());
}

Json ParamPanel::definition() const {
    Json def = {{"type", surface_ ? "paramSurface" : "paramCurve"}, {"mode", mode()}};
    if (csysPick_) def["csys"] = *csysPick_;
    const std::string tol = tolerance_->expression();
    auto point = [](const Point3& p) { return Json::array({p.x(), p.y(), p.z()}); };
    if (mode() == "table") {
        Json t = Json::object();
        if (surface_) {
            t["rows"] = Json::array();
            for (const auto& r : rows_) {
                Json row = Json::array();
                for (const auto& p : r) row.push_back(point(p));
                t["rows"].push_back(row);
            }
            if (!tableFit_.empty()) t["fit"] = tableFit_;
            if (tableFit_ == "smooth" && !tol.empty()) def["tolerance"] = tol;
        } else {
            t["points"] = Json::array();
            for (const auto& p : pts_) t["points"].push_back(point(p));
            if (!params_.empty() && params_.size() == pts_.size()) t["params"] = params_;
            t["fit"] = fit_->currentData().toString().toStdString();
            if (t["fit"] == "smooth" && !tol.empty()) def["tolerance"] = tol;
        }
        if (!source_.empty()) t["source"] = source_, t["unit"] = unit_->currentData().toString().toStdString();
        def["table"] = t;
        return def;
    }
    if (param_) def["param"] = param_->currentData().toString().toStdString();
    else def["paramU"] = paramU_->currentData().toString().toStdString(), def["paramV"] = paramV_->currentData().toString().toStdString();
    for (size_t i = 0; i < limits_.size(); ++i) def[surface_ ? SURF_LIMITS[i] : CURVE_LIMITS[i]] = limits_[i]->expression();
    for (int i = 0; i < 3; ++i)
        if (!xyz_[i]->expression().empty()) def[XYZ[i]] = xyz_[i]->expression();
    if (!tol.empty()) def["tolerance"] = tol;
    return def;
}

}
