// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/motion_panel.h"

#include "app_features/panel_model.h"
#include "app_widgets/messages.h"
#include "doc/model.h"
#include "dynamics/dynamics.h"

#include <QApplication>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPainter>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>
#include <set>

namespace construe::app_assembly {

using app::text;

namespace {

QString T(const char* key) { return QString::fromUtf8(app::txt(key)); }
QString T(const std::string& key) { return QString::fromUtf8(app::txt(key.c_str())); }
QString number(double v) { return QString::number(v, 'g', 6); }

const std::pair<const char*, std::array<double, 3>> GRAVITY_DIRS[] = {{"−Z", {0, 0, -1}}, {"−Y", {0, -1, 0}}, {"−X", {-1, 0, 0}},
                                                                      {"+Z", {0, 0, 1}},  {"+Y", {0, 1, 0}},  {"+X", {1, 0, 0}}};
const QColor SERIES_COLORS[] = {QColor(31, 119, 180), QColor(214, 39, 40), QColor(44, 160, 44), QColor(255, 127, 14),
                                QColor(148, 103, 189), QColor(140, 86, 75)};
constexpr int SPRING_COILS = 8;
constexpr double SPRING_SIGN_MM = 4;
constexpr double TORSION_SIGN_MM = 8;
constexpr double ARROW_MM = 30;
constexpr int ARROW_HEAD_PERCENT = 25;

QTableWidget* table(const char* name, const QStringList& head) {
    auto* t = new QTableWidget(0, int(head.size()));
    t->setObjectName(name);
    t->setHorizontalHeaderLabels(head);
    t->horizontalHeader()->setStretchLastSection(true);
    t->setMinimumHeight(110);
    return t;
}

QLineEdit* cellEdit(const char* name, const QString& v) {
    auto* e = new QLineEdit(v);
    e->setObjectName(name);
    return e;
}

QString cellText(QTableWidget* t, int r, int c) {
    if (auto* e = qobject_cast<QLineEdit*>(t->cellWidget(r, c))) return e->text().trimmed();
    return {};
}

QString comboData(QTableWidget* t, int r, int c) {
    if (auto* b = qobject_cast<QComboBox*>(t->cellWidget(r, c))) return b->currentData().toString();
    return {};
}

std::pair<std::string, std::string> splitCoordinate(const QString& key) {
    const std::string s = key.toStdString();
    const auto h = s.find('#');
    if (h == std::string::npos) return {s, std::string()};
    return {s.substr(0, h), s.substr(h + 1)};
}

Json vectorJson(const QString& text) {
    const QStringList p = QString(text).replace(',', ' ').split(' ', Qt::SkipEmptyParts);
    if (p.size() != 3) return nullptr;
    return Json::array({p[0].toDouble(), p[1].toDouble(), p[2].toDouble()});
}

QString vectorText(const Json& v) {
    if (!v.is_array() || v.size() != 3) return {};
    return number(v[0].get<double>()) + " " + number(v[1].get<double>()) + " " + number(v[2].get<double>());
}

void putNumber(Json& j, const char* key, const QString& v) {
    bool ok = false;
    const double d = QString(v).replace(',', '.').toDouble(&ok);
    if (ok) j[key] = d;
}

QString numberText(const Json& j, const char* key) { return j.contains(key) ? number(j[key].get<double>()) : QString(); }

Vec3 worldOf(const api_assembly::DynamicsResult& r, const dynamics::Frame& f, const std::string& body, const Vec3& p) {
    for (size_t i = 0; i < r.bodies.size() && i < f.bodies.size(); ++i)
        if (r.bodies[i] == body) return (f.bodies[i].pose.R * p + f.bodies[i].pose.t) * 1e3;
    return p * 1e3;
}

Eigen::Matrix3d rotationOf(const api_assembly::DynamicsResult& r, const dynamics::Frame& f, const std::string& body) {
    for (size_t i = 0; i < r.bodies.size() && i < f.bodies.size(); ++i)
        if (r.bodies[i] == body) return f.bodies[i].pose.R;
    return Eigen::Matrix3d::Identity();
}

QVector3D q(const Vec3& v) { return QVector3D(float(v.x()), float(v.y()), float(v.z())); }

Vec3 across(const Vec3& d) {
    const Vec3 a = std::abs(d.x()) < 0.9 ? Vec3::UnitX() : Vec3::UnitY();
    return d.cross(a).normalized();
}

void arrow(std::vector<std::vector<QVector3D>>& out, const Vec3& to, const Vec3& d, double len) {
    if (len <= 0 || d.norm() == 0) return;
    const Vec3 u = d.normalized(), n = across(u);
    const Vec3 from = to - u * len, head = to - u * (len * ARROW_HEAD_PERCENT / 100.0);
    const double w = len * ARROW_HEAD_PERCENT / 200.0;
    out.push_back({q(from), q(to)});
    out.push_back({q(head + n * w), q(to), q(head - n * w)});
}

}

DynamicsPlot::DynamicsPlot(QWidget* parent) : QWidget(parent) {
    setObjectName("motionPlot");
    setMinimumHeight(160);
}

void DynamicsPlot::setSeries(std::vector<Series> s) {
    series_ = std::move(s);
    QStringList labels;
    for (const auto& x : series_) labels << x.label;
    setProperty("series", labels);
    update();
}

void DynamicsPlot::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().base());
    const QRectF box(48, 8, std::max(10, width() - 56), std::max(10, height() - 28 - 16 * int(series_.size())));
    p.setPen(palette().text().color());
    p.drawRect(box);
    double t0 = 0, t1 = 0, v0 = 0, v1 = 0;
    bool any = false;
    for (const auto& s : series_)
        for (size_t i = 0; i < s.t.size() && i < s.v.size(); ++i) {
            if (!std::isfinite(s.v[i])) continue;
            if (!any) {
                t0 = t1 = s.t[i];
                v0 = v1 = s.v[i];
                any = true;
            }
            t0 = std::min(t0, s.t[i]);
            t1 = std::max(t1, s.t[i]);
            v0 = std::min(v0, s.v[i]);
            v1 = std::max(v1, s.v[i]);
        }
    if (!any) return;
    if (t1 <= t0) t1 = t0 + 1;
    if (v1 <= v0) {
        v0 -= 1;
        v1 += 1;
    }
    p.drawText(QPointF(2, box.top() + 10), number(v1));
    p.drawText(QPointF(2, box.bottom()), number(v0));
    p.drawText(QPointF(box.left(), box.bottom() + 14), number(t0));
    p.drawText(QPointF(box.right() - 40, box.bottom() + 14), number(t1) + " s");
    for (size_t k = 0; k < series_.size(); ++k) {
        const auto& s = series_[k];
        const QColor c = SERIES_COLORS[k % std::size(SERIES_COLORS)];
        QPolygonF line;
        for (size_t i = 0; i < s.t.size() && i < s.v.size(); ++i)
            if (std::isfinite(s.v[i]))
                line << QPointF(box.left() + (s.t[i] - t0) / (t1 - t0) * box.width(), box.bottom() - (s.v[i] - v0) / (v1 - v0) * box.height());
        p.setPen(QPen(c, 1.5));
        p.drawPolyline(line);
        p.drawText(QPointF(box.left(), box.bottom() + 30 + 16 * double(k)), s.label);
    }
}

bool MotionPanelImpl::dynamicsMode() const { return mode_->currentData().toString() == "dynamics"; }

void MotionPanelImpl::buildDynamics(QVBoxLayout* col) {
    dynBox_ = new QWidget;
    dynBox_->setObjectName("motionDynamics");
    auto* dl = new QVBoxLayout(dynBox_);
    dl->setContentsMargins(0, 0, 0, 0);
    dynPages_ = new QTabWidget;
    dynPages_->setObjectName("motionDynamicsPages");
    dl->addWidget(dynPages_);
    col->addWidget(dynBox_);
    auto page = [this](const char* name, const char* title) {
        auto* w = new QWidget;
        w->setObjectName(name);
        auto* l = new QVBoxLayout(w);
        l->setContentsMargins(2, 2, 2, 2);
        dynPages_->addTab(w, T(title));
        return l;
    };
    auto buttons = [this](QVBoxLayout* l, const char* addName, const char* delName, QTableWidget* t, std::function<void()> add) {
        auto* row = new QHBoxLayout;
        auto* a = new QPushButton(T("ui.motion.dyn.add"));
        a->setObjectName(addName);
        auto* d = new QPushButton(T("ui.motion.dyn.remove"));
        d->setObjectName(delName);
        row->addWidget(a);
        row->addWidget(d);
        row->addStretch(1);
        l->addLayout(row);
        connect(a, &QPushButton::clicked, this, [this, add] {
            add();
            writeDynamics();
        });
        connect(d, &QPushButton::clicked, this, [this, t] {
            if (t->currentRow() >= 0) t->removeRow(t->currentRow());
            writeDynamics();
        });
    };
    {
        auto* l = page("motionPageMasses", "ui.motion.dyn.masses");
        masses_ = table("motionMasses", {T("ui.motion.dyn.part"), T("ui.motion.dyn.material"), T("ui.motion.dyn.massKg"), T("ui.motion.dyn.com"),
                                         T("ui.motion.dyn.moments")});
        l->addWidget(masses_);
        connect(masses_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* it) {
            if (loading_ || it->column() != 2) return;
            const std::string inst = masses_->item(it->row(), 0)->data(Qt::UserRole).toString().toStdString();
            bool ok = false;
            const double m = it->text().replace(',', '.').toDouble(&ok);
            if (ok && m > 0) manualMass_[inst] = m;
            else manualMass_.erase(inst);
            writeDynamics();
            fillMasses();
        });
    }
    {
        auto* l = page("motionPageLoads", "ui.motion.dyn.loads");
        loads_ = table("motionLoads", {T("ui.motion.dyn.kind"), T("ui.motion.coordinate"), T("ui.motion.point"), T("ui.motion.value"), T("ui.motion.dyn.direction")});
        l->addWidget(loads_);
        buttons(l, "motionAddLoad", "motionRemoveLoad", loads_, [this] {
            const auto cs = coordinates();
            const auto [m, c] = cs.empty() ? std::pair<std::string, std::string>() : splitCoordinate(QString::fromStdString(cs.front().first));
            addLoadRow(Json{{"kind", "coordinate"}, {"mate", m}, {"coord", c}, {"law", "constant"}, {"value", "0 N"}});
        });
    }
    {
        auto* l = page("motionPageFriction", "ui.motion.dyn.friction");
        friction_ = table("motionFriction", {T("ui.motion.coordinate"), T("ui.motion.dyn.mu"), T("ui.motion.dyn.muStatic"), T("ui.motion.dyn.viscous"),
                                             T("ui.motion.dyn.radius")});
        l->addWidget(friction_);
        buttons(l, "motionAddFriction", "motionRemoveFriction", friction_, [this] {
            const auto cs = coordinates();
            const auto [m, c] = cs.empty() ? std::pair<std::string, std::string>() : splitCoordinate(QString::fromStdString(cs.front().first));
            addFrictionRow(Json{{"mate", m}, {"coord", c}, {"mu", 0.1}});
        });
    }
    {
        auto* l = page("motionPageSprings", "ui.motion.dyn.springs");
        springs_ = table("motionSprings", {T("ui.motion.dyn.kind"), T("ui.motion.coordinate"), T("ui.motion.dyn.points"), T("ui.motion.dyn.rate"),
                                           T("ui.motion.dyn.damping"), T("ui.motion.dyn.free"), T("ui.motion.dyn.preload")});
        l->addWidget(springs_);
        buttons(l, "motionAddSpring", "motionRemoveSpring", springs_, [this] { addSpringRow(Json{{"kind", "linear"}, {"k", 1000.0}}); });
    }
    {
        auto* l = page("motionPageStops", "ui.motion.dyn.stops");
        stops_ = table("motionStops", {T("ui.motion.coordinate"), T("ui.motion.dyn.condition")});
        l->addWidget(stops_);
        buttons(l, "motionAddStop", "motionRemoveStop", stops_, [this] {
            const auto cs = coordinates();
            const auto [m, c] = cs.empty() ? std::pair<std::string, std::string>() : splitCoordinate(QString::fromStdString(cs.front().first));
            addStopRow(Json{{"mate", m}, {"coord", c}, {"expr", "q > 90 deg"}});
        });
    }
    {
        auto* l = page("motionPageSolve", "ui.motion.dyn.solvePage");
        auto* f = new QFormLayout;
        gravity_ = new QCheckBox(T("ui.motion.dyn.gravity"));
        gravity_->setObjectName("motionGravity");
        gravity_->setChecked(true);
        gravityDir_ = new QComboBox;
        gravityDir_->setObjectName("motionGravityDir");
        for (const auto& [name, d] : GRAVITY_DIRS) gravityDir_->addItem(name);
        auto* gr = new QWidget;
        auto* gl = new QHBoxLayout(gr);
        gl->setContentsMargins(0, 0, 0, 0);
        gl->addWidget(gravity_);
        gl->addWidget(gravityDir_);
        f->addRow(QString(), gr);
        gravityValue_ = cellEdit("motionGravityValue", QString());
        gravityValue_->setPlaceholderText("9.80665 m/s^2");
        f->addRow(T("ui.motion.dyn.gravityValue"), gravityValue_);
        rtol_ = cellEdit("motionRtol", QString());
        rtol_->setPlaceholderText(number(dynamics::DYN_RTOL));
        f->addRow(T("ui.motion.dyn.rtol"), rtol_);
        maxStep_ = new QDoubleSpinBox;
        maxStep_->setObjectName("motionMaxStep");
        maxStep_->setDecimals(4);
        maxStep_->setRange(0, 10);
        maxStep_->setSpecialValueText(T("ui.motion.dyn.auto"));
        f->addRow(T("ui.motion.dyn.maxStep"), maxStep_);
        l->addLayout(f);
        connect(gravity_, &QCheckBox::toggled, this, [this] { writeDynamics(); });
        connect(gravityDir_, &QComboBox::currentIndexChanged, this, [this] { writeDynamics(); });
        for (QLineEdit* e : {gravityValue_, rtol_}) connect(e, &QLineEdit::editingFinished, this, [this] { writeDynamics(); });
        connect(maxStep_, &QAbstractSpinBox::editingFinished, this, [this] { writeDynamics(); });
        summary_ = new QListWidget;
        summary_->setObjectName("motionDynSummary");
        summary_->setMaximumHeight(90);
        l->addWidget(summary_);
        l->addWidget(new QLabel(T("ui.motion.dyn.quantities")));
        quantities_ = new QListWidget;
        quantities_->setObjectName("motionQuantities");
        quantities_->setMaximumHeight(120);
        l->addWidget(quantities_);
        connect(quantities_, &QListWidget::itemChanged, this, [this] { showQuantities(); });
        plot_ = new DynamicsPlot;
        l->addWidget(plot_);
        dynTable_ = new QTableWidget;
        dynTable_->setObjectName("motionDynTable");
        dynTable_->setMaximumHeight(140);
        l->addWidget(dynTable_);
        auto* row = new QHBoxLayout;
        csvPath_ = cellEdit("motionDynCsvPath", QString());
        auto* csv = new QPushButton(T("ui.motion.saveCsv"));
        csv->setObjectName("motionDynCsv");
        row->addWidget(csvPath_, 1);
        row->addWidget(csv);
        l->addLayout(row);
        connect(csv, &QPushButton::clicked, this, [this] { saveDynamicsCsv(); });
    }
    dynBox_->setVisible(false);
}

std::vector<std::pair<std::string, QString>> MotionPanelImpl::coordinates() const {
    std::vector<std::pair<std::string, QString>> out;
    const auto d = model_.doc();
    if (!d || d->active().kind() != "assembly") return out;
    for (const auto& m : d->active().mates())
        for (const auto& c : doc::mateCoordinates(m.type(), m.kind()))
            out.push_back({m.id() + "#" + c, QString::fromStdString(m.name()) + " · " + T("ui.motion.coord." + c)});
    return out;
}

QComboBox* MotionPanelImpl::coordinateBox(const char* name, const std::string& mate, const std::string& coord, bool none) {
    auto* b = new QComboBox;
    b->setObjectName(name);
    if (none) b->addItem("—", QString());
    for (const auto& [key, label] : coordinates()) b->addItem(label, QString::fromStdString(key));
    const QString want = QString::fromStdString(mate + "#" + coord);
    int i = b->findData(want);
    if (i < 0 && coord.empty())
        for (int k = 0; k < b->count(); ++k)
            if (b->itemData(k).toString().startsWith(QString::fromStdString(mate) + "#")) {
                i = k;
                break;
            }
    b->setCurrentIndex(std::max(0, i));
    connect(b, &QComboBox::currentIndexChanged, this, [this] { writeDynamics(); });
    return b;
}

void MotionPanelImpl::addLoadRow(const Json& j) {
    const int r = loads_->rowCount();
    loads_->insertRow(r);
    auto* kind = new QComboBox;
    kind->setObjectName("motionLoadKind");
    kind->addItem(T("ui.motion.dyn.onCoordinate"), "coordinate");
    kind->addItem(T("ui.motion.dyn.atPoint"), "point");
    kind->setCurrentIndex(std::max(0, kind->findData(QString::fromStdString(j.value("kind", std::string("coordinate"))))));
    connect(kind, &QComboBox::currentIndexChanged, this, [this] { writeDynamics(); });
    loads_->setCellWidget(r, 0, kind);
    loads_->setCellWidget(r, 1, coordinateBox("motionLoadCoordinate", j.value("mate", std::string()), j.value("coord", std::string())));
    std::vector<QLineEdit*> edits = {cellEdit("motionLoadPoint", QString::fromStdString(j.value("point", std::string()))),
                                     cellEdit("motionLoadValue", QString::fromStdString(j.value("value", std::string("0 N")))),
                                     cellEdit("motionLoadDir", vectorText(j.value("dir", Json())))};
    for (size_t k = 0; k < edits.size(); ++k) {
        loads_->setCellWidget(r, int(k) + 2, edits[k]);
        connect(edits[k], &QLineEdit::editingFinished, this, [this] { writeDynamics(); });
    }
}

void MotionPanelImpl::addFrictionRow(const Json& j) {
    const int r = friction_->rowCount();
    friction_->insertRow(r);
    friction_->setCellWidget(r, 0, coordinateBox("motionFrictionCoordinate", j.value("mate", std::string()), j.value("coord", std::string())));
    const char* names[] = {"motionFrictionMu", "motionFrictionMuStatic", "motionFrictionViscous", "motionFrictionRadius"};
    const char* keys[] = {"mu", "muStatic", "viscous", "radius"};
    for (int k = 0; k < 4; ++k) {
        auto* e = cellEdit(names[k], numberText(j, keys[k]));
        friction_->setCellWidget(r, k + 1, e);
        connect(e, &QLineEdit::editingFinished, this, [this] { writeDynamics(); });
    }
}

void MotionPanelImpl::addSpringRow(const Json& j) {
    const int r = springs_->rowCount();
    springs_->insertRow(r);
    auto* kind = new QComboBox;
    kind->setObjectName("motionSpringKind");
    kind->addItem(T("ui.motion.dyn.linear"), "linear");
    kind->addItem(T("ui.motion.dyn.torsion"), "torsion");
    kind->setCurrentIndex(std::max(0, kind->findData(QString::fromStdString(j.value("kind", std::string("linear"))))));
    connect(kind, &QComboBox::currentIndexChanged, this, [this] { writeDynamics(); });
    springs_->setCellWidget(r, 0, kind);
    springs_->setCellWidget(r, 1, coordinateBox("motionSpringCoordinate", j.value("mate", std::string()), j.value("coord", std::string()), true));
    QStringList refs;
    for (const auto& x : j.value("refs", Json::array())) refs << QString::fromStdString(x.get<std::string>());
    std::vector<QLineEdit*> edits = {cellEdit("motionSpringPoints", refs.join("; ")), cellEdit("motionSpringRate", numberText(j, "k")),
                                     cellEdit("motionSpringDamping", numberText(j, "damping")), cellEdit("motionSpringFree", numberText(j, "free")),
                                     cellEdit("motionSpringPreload", numberText(j, "preload"))};
    for (size_t k = 0; k < edits.size(); ++k) {
        springs_->setCellWidget(r, int(k) + 2, edits[k]);
        connect(edits[k], &QLineEdit::editingFinished, this, [this] { writeDynamics(); });
    }
}

void MotionPanelImpl::addStopRow(const Json& j) {
    const int r = stops_->rowCount();
    stops_->insertRow(r);
    stops_->setCellWidget(r, 0, coordinateBox("motionStopCoordinate", j.value("mate", std::string()), j.value("coord", std::string())));
    auto* e = cellEdit("motionStopExpr", QString::fromStdString(j.value("expr", std::string())));
    stops_->setCellWidget(r, 1, e);
    connect(e, &QLineEdit::editingFinished, this, [this] { writeDynamics(); });
}

void MotionPanelImpl::fillDynamics(const Json& dyn) {
    const bool keep = loading_;
    loading_ = true;
    for (QTableWidget* t : {loads_, friction_, springs_, stops_}) t->setRowCount(0);
    for (const auto& j : dyn.value("loads", Json::array())) addLoadRow(j);
    for (const auto& j : dyn.value("friction", Json::array())) addFrictionRow(j);
    for (const auto& j : dyn.value("springs", Json::array())) addSpringRow(j);
    for (const auto& j : dyn.value("stops", Json::array())) addStopRow(j);
    manualMass_.clear();
    const Json masses = dyn.value("masses", Json::object());
    for (const auto& [k, v] : masses.items()) manualMass_[k] = v.value("mass", 0.0);
    const Json g = dyn.value("gravity", Json::object());
    gravity_->setChecked(!g.value("off", false));
    gravityDir_->setCurrentIndex(0);
    if (g.contains("dir"))
        for (int i = 0; i < int(std::size(GRAVITY_DIRS)); ++i)
            if (Json::array({GRAVITY_DIRS[i].second[0], GRAVITY_DIRS[i].second[1], GRAVITY_DIRS[i].second[2]}) == g["dir"]) gravityDir_->setCurrentIndex(i);
    gravityValue_->setText(QString::fromStdString(g.value("value", std::string())));
    const Json sv = dyn.value("solver", Json::object());
    rtol_->setText(numberText(sv, "rtol"));
    maxStep_->setValue(sv.value("maxStep", 0.0));
    loading_ = keep;
}

Json MotionPanelImpl::dynamicsJson() const {
    Json dyn = Json::object();
    Json g = Json::object();
    if (!gravity_->isChecked()) g["off"] = true;
    if (gravityDir_->currentIndex() > 0) {
        const auto& d = GRAVITY_DIRS[gravityDir_->currentIndex()].second;
        g["dir"] = Json::array({d[0], d[1], d[2]});
    }
    if (!gravityValue_->text().trimmed().isEmpty()) g["value"] = gravityValue_->text().trimmed().toStdString();
    if (!g.empty()) dyn["gravity"] = g;
    if (!manualMass_.empty()) {
        Json m = Json::object();
        for (const auto& [k, v] : manualMass_) m[k] = Json{{"mass", v}};
        dyn["masses"] = m;
    }
    Json loads = Json::array();
    for (int r = 0; r < loads_->rowCount(); ++r) {
        Json j = {{"kind", comboData(loads_, r, 0).toStdString()}, {"law", "constant"}};
        const QString v = cellText(loads_, r, 3);
        j["value"] = v.isEmpty() ? std::string("0 N") : v.toStdString();
        if (j["kind"] == "point") {
            if (cellText(loads_, r, 2).isEmpty()) continue;
            j["point"] = cellText(loads_, r, 2).toStdString();
            const Json d = vectorJson(cellText(loads_, r, 4));
            if (!d.is_null()) j["dir"] = d;
        } else {
            const auto [m, c] = splitCoordinate(comboData(loads_, r, 1));
            if (m.empty() || c.empty()) continue;
            j["mate"] = m;
            j["coord"] = c;
        }
        loads.push_back(j);
    }
    if (!loads.empty()) dyn["loads"] = loads;
    Json fr = Json::array();
    for (int r = 0; r < friction_->rowCount(); ++r) {
        const auto [m, c] = splitCoordinate(comboData(friction_, r, 0));
        if (m.empty() || c.empty()) continue;
        Json j = {{"mate", m}, {"coord", c}};
        putNumber(j, "mu", cellText(friction_, r, 1));
        putNumber(j, "muStatic", cellText(friction_, r, 2));
        putNumber(j, "viscous", cellText(friction_, r, 3));
        putNumber(j, "radius", cellText(friction_, r, 4));
        fr.push_back(j);
    }
    if (!fr.empty()) dyn["friction"] = fr;
    Json sp = Json::array();
    for (int r = 0; r < springs_->rowCount(); ++r) {
        Json j = {{"kind", comboData(springs_, r, 0).toStdString()}};
        if (j["kind"] == "torsion") {
            const auto [m, c] = splitCoordinate(comboData(springs_, r, 1));
            if (m.empty() || c.empty()) continue;
            j["mate"] = m;
            j["coord"] = c;
        } else {
            const QStringList refs = cellText(springs_, r, 2).split(';', Qt::SkipEmptyParts);
            if (refs.size() != 2) continue;
            j["refs"] = Json::array({refs[0].trimmed().toStdString(), refs[1].trimmed().toStdString()});
        }
        putNumber(j, "k", cellText(springs_, r, 3));
        putNumber(j, "damping", cellText(springs_, r, 4));
        putNumber(j, "free", cellText(springs_, r, 5));
        if (!j.contains("free")) putNumber(j, "preload", cellText(springs_, r, 6));
        sp.push_back(j);
    }
    if (!sp.empty()) dyn["springs"] = sp;
    Json st = Json::array();
    for (int r = 0; r < stops_->rowCount(); ++r) {
        const auto [m, c] = splitCoordinate(comboData(stops_, r, 0));
        const QString e = cellText(stops_, r, 1);
        if (m.empty() || c.empty() || e.isEmpty()) continue;
        st.push_back(Json{{"mate", m}, {"coord", c}, {"expr", e.toStdString()}});
    }
    if (!st.empty()) dyn["stops"] = st;
    Json sv = Json::object();
    putNumber(sv, "rtol", rtol_->text().trimmed());
    if (sv.contains("rtol") && !(sv["rtol"].get<double>() > 0)) sv.erase("rtol");
    if (maxStep_->value() > 0) sv["maxStep"] = maxStep_->value();
    if (!sv.empty()) dyn["solver"] = sv;
    return dyn;
}

void MotionPanelImpl::writeDynamics() {
    if (loading_ || study_.empty() || !dynamicsMode()) return;
    if (auto r = api_assembly::MotionApi(model_.session()).updateMotion(study_, Json{{"dynamics", dynamicsJson()}}); !r) summary_->addItem(app::errorText(r.error()));
    dynResult_.reset();
    result_.reset();
    showDynamics();
    showResult();
}

void MotionPanelImpl::setMode(bool dynamics) {
    const QSignalBlocker b(mode_);
    mode_->setCurrentIndex(dynamics ? 1 : 0);
    dynBox_->setVisible(dynamics);
    for (QWidget* w : {static_cast<QWidget*>(collisions_), static_cast<QWidget*>(continue_), static_cast<QWidget*>(extremes_)}) w->setVisible(!dynamics);
    if (dynamics) extremeTable_->setVisible(false);
}

void MotionPanelImpl::fillMasses() {
    const bool keep = loading_;
    loading_ = true;
    masses_->setRowCount(0);
    if (!study_.empty())
        if (auto t = api_assembly::MotionApi(model_.session()).massTable(study_)) {
            for (const auto& row : *t) {
                const int r = masses_->rowCount();
                masses_->insertRow(r);
                auto* name = new QTableWidgetItem(QString::fromStdString(row.name.empty() ? row.instance : row.name));
                name->setData(Qt::UserRole, QString::fromStdString(row.instance));
                name->setFlags(name->flags() & ~Qt::ItemIsEditable);
                auto* mat = new QTableWidgetItem(QString::fromStdString(row.material));
                mat->setFlags(mat->flags() & ~Qt::ItemIsEditable);
                auto* mass = new QTableWidgetItem(row.mass > 0 ? number(row.mass) : QString());
                if (row.manual) mass->setToolTip(T("ui.motion.dyn.manualMass"));
                auto* com = new QTableWidgetItem(row.mass > 0 ? number(row.com.x()) + ", " + number(row.com.y()) + ", " + number(row.com.z()) : QString());
                com->setFlags(com->flags() & ~Qt::ItemIsEditable);
                auto* mom = new QTableWidgetItem(row.mass > 0 ? number(row.moments[0]) + ", " + number(row.moments[1]) + ", " + number(row.moments[2]) : QString());
                mom->setFlags(mom->flags() & ~Qt::ItemIsEditable);
                masses_->setItem(r, 0, name);
                masses_->setItem(r, 1, mat);
                masses_->setItem(r, 2, mass);
                masses_->setItem(r, 3, com);
                masses_->setItem(r, 4, mom);
            }
        }
    loading_ = keep;
}

void MotionPanelImpl::solveDynamics() {
    if (study_.empty()) return;
    writeRecord();
    writeDynamics();
    play(false);
    cancel_ = false;
    solve_->setEnabled(false);
    cancelBtn_->setEnabled(true);
    progress_->setVisible(true);
    progress_->setValue(0);
    auto r = api_assembly::MotionApi(model_.session()).solveDynamics(
        study_,
        [this](double f) {
            progress_->setValue(int(std::lround(f * 1000)));
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
            QApplication::processEvents();
        },
        [this] { return cancel_; });
    solve_->setEnabled(true);
    cancelBtn_->setEnabled(false);
    progress_->setVisible(false);
    summary_->clear();
    if (!r) {
        dynResult_.reset();
        result_.reset();
        showDynamics();
        summary_->addItem(app::errorText(r.error()));
        report_->clear();
        report_->addItem(app::errorText(r.error()));
        return;
    }
    dynResult_ = *r;
    showDynamics();
}

void MotionPanelImpl::showDynamics() {
    summary_->clear();
    if (!dynResult_) {
        fillQuantities();
        return;
    }
    auto mr = std::make_shared<regen::MotionResult>();
    const auto& mo = dynResult_->motion;
    for (const auto& f : mo.frames) {
        regen::MotionFrame k;
        k.t = f.t;
        for (size_t i = 0; i < dynResult_->bodies.size() && i < f.bodies.size(); ++i) k.placements[dynResult_->bodies[i]] = {f.bodies[i].pose.R, f.bodies[i].pose.t * 1e3};
        mr->frames.push_back(std::move(k));
    }
    if (mo.stop == dynamics::Motion::Stop::Limit) {
        regen::MotionEvent e;
        e.kind = regen::MotionEvent::Kind::Limit;
        e.t = mo.stopTime;
        e.mate = mo.stopMate;
        e.coordinate = mo.stopCoordinate;
        for (const auto& c : mo.frames.empty() ? std::vector<dynamics::CoordinateFrame>() : mo.frames.back().coordinates)
            if (c.mate == mo.stopMate && c.name == mo.stopCoordinate) e.value = c.turn ? c.q : c.q * 1e3;
        mr->events.push_back(e);
    } else if (mo.stop == dynamics::Motion::Stop::Jam || mo.stop == dynamics::Motion::Stop::MinStep) {
        regen::MotionEvent e;
        e.kind = regen::MotionEvent::Kind::Jam;
        e.t = mo.stopTime;
        mr->events.push_back(e);
    }
    mr->stopped = mo.stop != dynamics::Motion::Stop::End;
    result_ = mr;
    summary_->addItem(text("ui.motion.dyn.summary", {{"t", QString::number(mo.frames.empty() ? 0 : mo.frames.back().t, 'f', 3)},
                                                     {"steps", QString::number(mo.steps)},
                                                     {"rejected", QString::number(mo.rejected)},
                                                     {"residual", QString::number(mo.energyResidual, 'g', 3)}}));
    if (mo.stop == dynamics::Motion::Stop::Condition) summary_->addItem(text("ui.motion.dyn.stopCondition", {{"t", QString::number(mo.stopTime, 'f', 4)}}));
    if (mo.stop == dynamics::Motion::Stop::Limit)
        summary_->addItem(text("ui.motion.dyn.stopLimit", {{"mate", QString::fromStdString(mo.stopMate)}, {"t", QString::number(mo.stopTime, 'f', 4)}}));
    if (dynResult_->error) summary_->addItem(app::errorText(*dynResult_->error));
    for (const auto& w : mo.warnings) summary_->addItem(app::errorText(w));
    fillQuantities();
    showResult();
    for (const auto& w : mo.warnings) report_->addItem(app::errorText(w));
    if (dynResult_->error) report_->addItem(app::errorText(*dynResult_->error));
}

void MotionPanelImpl::fillQuantities() {
    const auto chosenBefore = chosenColumns();
    const std::set<std::string> was(chosenBefore.begin(), chosenBefore.end());
    const QSignalBlocker b(quantities_);
    quantities_->clear();
    auto add = [this, &was](const std::string& column, const QString& label) {
        auto* it = new QListWidgetItem(label);
        it->setData(Qt::UserRole, QString::fromStdString(column));
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(was.count(column) ? Qt::Checked : Qt::Unchecked);
        quantities_->addItem(it);
    };
    if (dynResult_) {
        const auto d = model_.doc();
        auto mateName = [&d](const std::string& id) {
            if (d)
                for (const auto& m : d->active().mates())
                    if (m.id() == id) return QString::fromStdString(m.name());
            return QString::fromStdString(id);
        };
        const auto& frames = dynResult_->motion.frames;
        if (!frames.empty()) {
            for (const auto& c : frames.front().coordinates) {
                const QString base = mateName(c.mate) + " · " + T("ui.motion.coord." + c.name);
                const char* u[] = {c.turn ? "ui.motion.dyn.unitRad" : "ui.motion.dyn.unitM", c.turn ? "ui.motion.dyn.unitRadS" : "ui.motion.dyn.unitMS",
                                   c.turn ? "ui.motion.dyn.unitRadS2" : "ui.motion.dyn.unitMS2"};
                const char* sym[] = {"q", "v", "a"};
                for (int k = 0; k < 3; ++k) add(c.mate + "#" + c.name + "." + sym[k], base + " — " + sym[k] + ", " + T(u[k]));
            }
            for (const auto& rx : frames.front().reactions) {
                const QString base = mateName(rx.mate) + " · " + T("ui.motion.dyn.reaction");
                for (const char* s : {"F", "Fx", "Fy", "Fz"}) add(rx.mate + "." + s, base + " " + s + ", " + T("ui.motion.dyn.unitN"));
                for (const char* s : {"Mx", "My", "Mz"}) add(rx.mate + "." + s, base + " " + s + ", " + T("ui.motion.dyn.unitNm"));
            }
        }
        for (const auto& dr : dynResult_->drives) {
            const auto [m, c] = splitCoordinate(QString::fromStdString(dr));
            const QString base = mateName(m) + " · " + T("ui.motion.dyn.drive");
            add(dr + ".force", base + " — " + T("ui.motion.dyn.forceOrMoment"));
            add(dr + ".power", base + " — " + T("ui.motion.dyn.power") + ", " + T("ui.motion.dyn.unitW"));
        }
        for (const auto& s : dynResult_->springs) add(s + ".force", text("ui.motion.dyn.springForce", {{"n", QString::fromStdString(s.substr(6))}}));
        for (const char* e : {"kinetic", "gravity", "springs", "work", "dissipated"})
            add(std::string("energy.") + e, T(std::string("ui.motion.dyn.energy.") + e) + ", " + T("ui.motion.dyn.unitJ"));
        for (const auto& body : dynResult_->bodies) {
            QString name = QString::fromStdString(body);
            if (d)
                for (const auto& in : d->active().instances())
                    if (in.id() == body) name = QString::fromStdString(in.name());
            for (const char* s : {"x", "y", "z"}) add(body + "." + s, name + " — " + s + ", " + T("ui.motion.dyn.unitM"));
            for (const char* s : {"vx", "vy", "vz"}) add(body + "." + s, name + " — " + s + ", " + T("ui.motion.dyn.unitMS"));
            for (const char* s : {"ax", "ay", "az"}) add(body + "." + s, name + " — " + s + ", " + T("ui.motion.dyn.unitMS2"));
            for (const char* s : {"wx", "wy", "wz"}) add(body + "." + s, name + " — " + s + ", " + T("ui.motion.dyn.unitRadS"));
        }
    }
    showQuantities();
}

std::vector<std::string> MotionPanelImpl::chosenColumns() const {
    std::vector<std::string> out;
    for (int i = 0; i < quantities_->count(); ++i)
        if (quantities_->item(i)->checkState() == Qt::Checked) out.push_back(quantities_->item(i)->data(Qt::UserRole).toString().toStdString());
    return out;
}

void MotionPanelImpl::showQuantities() {
    std::vector<std::string> cols = {"t"};
    for (const auto& c : chosenColumns()) cols.push_back(c);
    dynTable_->setRowCount(0);
    dynTable_->setColumnCount(0);
    std::vector<DynamicsPlot::Series> series;
    if (dynResult_ && cols.size() > 1)
        if (auto csv = api_assembly::MotionApi(model_.session()).dynamicsCsv(study_, cols)) {
            const QStringList lines = QString::fromStdString(*csv).split('\n', Qt::SkipEmptyParts);
            QStringList head;
            for (const auto& c : cols) {
                QString label = QString::fromStdString(c);
                for (int i = 0; i < quantities_->count(); ++i)
                    if (quantities_->item(i)->data(Qt::UserRole).toString() == label) label = quantities_->item(i)->text();
                head << label;
            }
            dynTable_->setColumnCount(int(cols.size()));
            dynTable_->setHorizontalHeaderLabels(head);
            series.resize(cols.size() - 1);
            for (size_t k = 1; k < cols.size(); ++k) series[k - 1].label = head[int(k)];
            for (int l = 1; l < lines.size(); ++l) {
                const QStringList v = lines[l].split(',');
                const int r = dynTable_->rowCount();
                dynTable_->insertRow(r);
                for (int c = 0; c < v.size() && c < int(cols.size()); ++c) dynTable_->setItem(r, c, new QTableWidgetItem(number(v[c].toDouble())));
                for (size_t k = 1; k < cols.size() && int(k) < v.size(); ++k) {
                    series[k - 1].t.push_back(v[0].toDouble());
                    series[k - 1].v.push_back(v[int(k)].toDouble());
                }
            }
        }
    plot_->setSeries(std::move(series));
    if (frame_ >= 0) setFrame(frame_);
}

void MotionPanelImpl::saveDynamicsCsv() {
    if (!dynResult_) solveDynamics();
    if (!dynResult_) return;
    QString path = csvPath_->text().trimmed();
    if (path.isEmpty()) path = QFileDialog::getSaveFileName(this, T("ui.motion.saveCsv"), QString(), "CSV (*.csv)");
    if (path.isEmpty()) return;
    std::vector<std::string> cols = {"t"};
    const auto chosen = chosenColumns();
    if (chosen.empty())
        for (int i = 0; i < quantities_->count(); ++i) cols.push_back(quantities_->item(i)->data(Qt::UserRole).toString().toStdString());
    else
        cols.insert(cols.end(), chosen.begin(), chosen.end());
    auto csv = api_assembly::MotionApi(model_.session()).dynamicsCsv(study_, cols);
    if (!csv) {
        summary_->addItem(app::errorText(csv.error()));
        return;
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(csv->data(), qint64(csv->size())) != qint64(csv->size())) {
        summary_->addItem(app::errorText(Error("IO_WRITE").with("file", path.toStdString()).with("detail", std::string("write"))));
        return;
    }
    summary_->addItem(text("ui.motion.dyn.csvSaved", {{"file", path}, {"rows", QString::number(dynResult_->motion.frames.size())}}));
}

bool MotionPanelImpl::addDynamicsRow(const std::string& page, const std::string& mate) {
    if (study_.empty()) return false;
    std::string coord;
    for (const auto& [key, label] : coordinates())
        if (key.rfind(mate + "#", 0) == 0) {
            coord = key.substr(mate.size() + 1);
            break;
        }
    if (coord.empty()) return false;
    if (!dynamicsMode()) {
        setMode(true);
        writeDynamics();
    }
    if (page == "friction") {
        addFrictionRow(Json{{"mate", mate}, {"coord", coord}, {"mu", 0.1}});
        dynPages_->setCurrentWidget(dynPages_->findChild<QWidget*>("motionPageFriction"));
    } else {
        addSpringRow(Json{{"kind", coord.rfind("angle", 0) == 0 ? "torsion" : "linear"}, {"mate", mate}, {"coord", coord}, {"k", 1000.0}});
        dynPages_->setCurrentWidget(dynPages_->findChild<QWidget*>("motionPageSprings"));
    }
    writeDynamics();
    return true;
}

MotionGlyphs MotionPanelImpl::glyphs() const {
    MotionGlyphs out;
    if (!dynResult_ || !dynamicsMode() || frame_ < 0 || frame_ >= int(dynResult_->motion.frames.size())) return out;
    const auto& r = *dynResult_;
    const auto& f = r.motion.frames[size_t(frame_)];
    for (const auto& g : r.glyphs) {
        const Vec3 a = worldOf(r, f, g.bodyA, g.a);
        if (g.kind == api_assembly::DynamicsGlyph::Kind::Spring) {
            const Vec3 b = worldOf(r, f, g.bodyB, g.b), d = b - a;
            const double len = d.norm();
            if (len <= 0) continue;
            const Vec3 n = across(d / len) * std::min(SPRING_SIGN_MM, len / 10);
            std::vector<QVector3D> line = {q(a)};
            for (int k = 0; k < 2 * SPRING_COILS; ++k) line.push_back(q(a + d * ((k + 0.5) / (2 * SPRING_COILS)) + n * (k % 2 ? -1 : 1)));
            line.push_back(q(b));
            out.springs.push_back(std::move(line));
        } else if (g.kind == api_assembly::DynamicsGlyph::Kind::Torsion) {
            const Vec3 w = rotationOf(r, f, g.bodyA) * g.dir;
            if (w.norm() == 0) continue;
            const Vec3 u = across(w.normalized()), v = w.normalized().cross(u);
            std::vector<QVector3D> line;
            for (int k = 0; k <= 48; ++k) {
                const double s = k / 48.0, ang = s * 4 * std::numbers::pi, rad = TORSION_SIGN_MM * (0.3 + 0.7 * s);
                line.push_back(q(a + (u * std::cos(ang) + v * std::sin(ang)) * rad));
            }
            out.springs.push_back(std::move(line));
        } else {
            const Vec3 d = g.bodyFixed ? Vec3(rotationOf(r, f, g.bodyA) * g.dir) : g.dir;
            arrow(out.forces, a, d, ARROW_MM);
        }
    }
    std::set<std::string> chosen;
    for (const auto& c : chosenColumns()) {
        const auto dot = c.rfind('.');
        if (dot != std::string::npos && c[dot + 1] == 'F') chosen.insert(c.substr(0, dot));
    }
    for (const auto& mate : chosen) {
        const auto mp = r.matePoints.find(mate);
        if (mp == r.matePoints.end()) continue;
        double top = 0;
        Vec3 now = Vec3::Zero();
        for (size_t k = 0; k < r.motion.frames.size(); ++k)
            for (const auto& rx : r.motion.frames[k].reactions)
                if (rx.mate == mate)
                    if (const auto it = rx.onBody.find(mp->second.first); it != rx.onBody.end()) {
                        top = std::max(top, it->second.first.norm());
                        if (int(k) == frame_) now = it->second.first;
                    }
        if (top > 0) arrow(out.forces, worldOf(r, f, mp->second.first, mp->second.second), now, ARROW_MM * now.norm() / top);
    }
    return out;
}

MotionGlyphs motionGlyphs(const MotionStudyPanel& p) {
    const auto* m = dynamic_cast<const MotionPanelImpl*>(&p);
    return m ? m->glyphs() : MotionGlyphs();
}

bool motionAddDynamicsRow(MotionStudyPanel& p, const std::string& page, const std::string& mate) {
    auto* m = dynamic_cast<MotionPanelImpl*>(&p);
    return m && m->addDynamicsRow(page, mate);
}

}
