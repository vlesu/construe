// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_cam/machining_mode.h"

#include "api/core.h"
#include "api_cam/cam.h"
#include "app_view/view.h"
#include "app_widgets/messages.h"
#include "base_geom/constants.h"
#include "doc/model.h"

#include <QComboBox>
#include <QVector3D>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <array>
#include <functional>
#include <map>

namespace construe::app_cam {

using app::errorText;
using app::language;
using app::txt;

namespace {

constexpr int CAM_POLL_MS = 100;
constexpr int CAM_PLAYER_MS = 400;
constexpr int CAM_DEFAULT_SPEED = 200;
constexpr double CAM_SIM_STEP = 1.0;
constexpr double CAM_SIM_TOLERANCE = 0.1;
constexpr double CAM_PART_CHORD = 0.1;
constexpr int CAM_TOOL_SEGMENTS = 24;
const QColor COLOR_CAM_WARNING(232, 176, 32);
const QColor COLOR_CAM_BAD(214, 48, 39);
const QColor COLOR_CAM_UNDERCUT(48, 104, 214);
const QColor COLOR_CAM_OK(64, 170, 72);
const QColor COLOR_CAM_GOUGE(214, 48, 39);
const QColor COLOR_CAM_PART(180, 184, 190);
const QColor COLOR_CAM_TOOL(120, 120, 128);
const QColor COLOR_CAM_FEED(32, 96, 200);
const QColor COLOR_CAM_RAPID(200, 64, 48);

QString tr(const char* key) { return QString::fromUtf8(txt(key)); }

QString fill(QString s, const std::map<QString, QString>& v) {
    for (const auto& [k, x] : v) s.replace("{" + k + "}", x);
    return s;
}

QString number(double v) { return QString::number(std::round(v * 100) / 100, 'g', 6); }

QVector3D q(const Point3& p) { return QVector3D(float(p.x()), float(p.y()), float(p.z())); }

struct MeshBuilder {
    exchange::BodyMesh m;
    void face(const std::string& name, const std::vector<std::array<QVector3D, 3>>& tris) {
        if (tris.empty()) return;
        exchange::FaceRange fr;
        fr.name = name;
        fr.firstTriangle = uint32_t(m.triangles.size() / 3);
        fr.count = uint32_t(tris.size());
        for (const auto& t : tris) {
            const QVector3D n = QVector3D::crossProduct(t[1] - t[0], t[2] - t[0]).normalized();
            for (const auto& v : t) {
                const uint32_t i = uint32_t(m.positions.size() / 3);
                m.positions.insert(m.positions.end(), {v.x(), v.y(), v.z()});
                m.normals.insert(m.normals.end(), {n.x(), n.y(), n.z()});
                m.triangles.push_back(i);
            }
        }
        m.faceRanges.push_back(fr);
    }
};

}

struct MachiningMode::Impl {
    api::Session* s = nullptr;
    app::View* view = nullptr;
    MachiningMode* self = nullptr;
    std::string id;
    QWidget* tab = nullptr;
    QWidget* panel = nullptr;
    QComboBox* machine = nullptr;
    QComboBox* stockKind = nullptr;
    QComboBox* group = nullptr;
    QDoubleSpinBox* margin = nullptr;
    QListWidget* remarks = nullptr;
    QTreeWidget* operations = nullptr;
    QLabel* legend = nullptr;
    QLabel* status = nullptr;
    QSpinBox* speed = nullptr;
    QTimer poll, player;
    api_cam::CamCheck check;
    api_cam::CamPaths paths;
    std::optional<api_cam::CamSimulation> sim;
    int limit = 0;
    uint64_t revision = 0;

    api_cam::Cam cam() { return api_cam::of(*s); }
    void say(const QString& t) { status->setText(t); }
    void fail(const Error& e) { status->setText(errorText(e)); }

    void fillMachine() {
        const QSignalBlocker b(machine);
        machine->clear();
        for (const auto& m : cam().machines()) machine->addItem(QString::fromStdString(m.name), QString::fromStdString(m.id));
        auto rec = cam().machining(id);
        if (rec) {
            const int i = machine->findData(QString::fromStdString(rec->value("machine", api::Json::object()).value("id", std::string())));
            if (i >= 0) machine->setCurrentIndex(i);
            const QSignalBlocker bg(group);
            const int gi = group->findData(QString::fromStdString(rec->value("materialGroup", std::string())));
            group->setCurrentIndex(gi < 0 ? 0 : gi);
            const api::Json st = rec->value("stock", api::Json::object());
            const QSignalBlocker b2(stockKind), b3(margin);
            stockKind->setCurrentIndex(st.value("kind", std::string("box")) == "box" ? 0 : 1);
            const api::Json mg = st.value("margins", api::Json::array());
            double v = 1.0;
            if (mg.is_array() && mg.size() == 6) {
                if (mg[1].is_number()) v = mg[1].get<double>();
                else if (mg[1].is_string()) v = QString::fromStdString(mg[1].get<std::string>()).section(' ', 0, 0).toDouble();
            }
            margin->setValue(v);
        }
    }
    void fillOperations() {
        operations->clear();
        for (const auto& p : paths.operations) {
            auto* it = new QTreeWidgetItem(operations);
            it->setText(0, fill(tr("ui.cam.opTime"), {{"name", QString::fromStdString(p.name)}, {"time", number(p.time / 60)}}));
            QStringList w;
            if (p.error) w << errorText(*p.error);
            for (const auto& x : p.warnings) w << tr(("ui.cam.warning." + x).c_str());
            it->setText(1, w.join("; "));
        }
    }
    void fillRemarks() {
        remarks->clear();
        if (check.remarks.empty()) remarks->addItem(tr("ui.cam.noRemarks"));
        for (const auto& r : check.remarks) remarks->addItem(remarkText(r));
    }
    void showLines() {
        std::vector<app::DrawPolyline> lines;
        for (const auto& p : paths.operations) {
            for (size_t i = 1; i < p.points.size();) {
                const bool rapid = p.rapid[i];
                app::DrawPolyline l;
                l.color = rapid ? COLOR_CAM_RAPID : COLOR_CAM_FEED;
                l.dashed = rapid;
                l.width = rapid ? 1.0f : 1.5f;
                l.points.push_back(q(p.points[i - 1]));
                while (i < p.points.size() && p.rapid[i] == rapid) l.points.push_back(q(p.points[i++]));
                lines.push_back(std::move(l));
            }
        }
        view->setTemporaryLines(std::move(lines));
    }
    void pollPaths() {
        if (id.empty()) return;
        auto r = cam().requestPaths(id);
        if (!r) {
            poll.stop();
            fail(r.error());
            return;
        }
        paths = *r;
        if (r->ready) {
            poll.stop();
            say(QString());
        } else {
            say(tr("ui.cam.calculating"));
        }
        fillOperations();
        showLines();
        emit self->sceneChanged();
    }
    void runSimulation(int segments) {
        auto r = cam().simulate(id, segments, CAM_SIM_STEP, CAM_SIM_TOLERANCE);
        if (!r) {
            fail(r.error());
            return;
        }
        sim = *r;
        legend->setText(fill(tr("ui.cam.legend"), {{"undercut", number(r->maxUndercut)}, {"gouge", number(r->maxGouge)}}) + "\n" +
                        fill(tr("ui.cam.collisions"), {{"count", QString::number(r->collisions.size())}}));
        say(fill(tr("ui.cam.progress"), {{"done", QString::number(r->segments)}, {"total", QString::number(r->total)}}));
        emit self->sceneChanged();
    }
    void tick() {
        if (!sim) return;
        limit = std::min(sim->total, limit + speed->value());
        runSimulation(limit);
        if (limit >= sim->total) player.stop();
    }
    std::pair<double, double> toolOf(const std::string& op) {
        auto rec = cam().machining(id);
        if (!rec) return {5, 30};
        std::string tool;
        for (const auto& st : rec->value("setups", api::Json::array()))
            for (const auto& o : st.value("operations", api::Json::array()))
                if (o.value("id", std::string()) == op) tool = o.value("tool", std::string());
        for (const auto& t : rec->value("tools", api::Json::array()))
            if (t.value("id", std::string()) == tool) {
                const api::Json p = t.value("params", api::Json::object());
                const double d = p.value("diameter", 10.0);
                return {d / 2, p.value("stickout", 3 * d)};
            }
        return {5, 30};
    }
};

MachiningMode::MachiningMode(api::Session& s, app::View& view, QWidget* parent) : QObject(parent), d_(std::make_unique<Impl>()) {
    Impl& d = *d_;
    d.s = &s;
    d.view = &view;
    d.self = this;
    setObjectName("camMode");
    d.tab = new QWidget(parent);
    d.tab->setObjectName("camTab");
    auto* tl = new QHBoxLayout(d.tab);
    auto button = [&](const char* name, const char* key, std::function<void()> f) {
        auto* b = new QToolButton(d.tab);
        b->setObjectName(name);
        b->setText(tr(key));
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        connect(b, &QToolButton::clicked, this, [f] { f(); });
        tl->addWidget(b);
        return b;
    };
    button("camCheck", "ui.cam.check", [this] { check(); });
    button("camSuggest", "ui.cam.suggest", [this] { suggest(); });
    button("camCalculate", "ui.cam.calculate", [this] { calculate(); });
    button("camSimulate", "ui.cam.simulate", [this] { simulate(); });
    button("camPlay", "ui.cam.play", [this] { play(); });
    button("camPause", "ui.cam.pause", [this] { pause(); });
    button("camStep", "ui.cam.step", [this] { stepForward(); });
    tl->addWidget(new QLabel(tr("ui.cam.speed"), d.tab));
    d.speed = new QSpinBox(d.tab);
    d.speed->setObjectName("camSpeed");
    d.speed->setRange(1, 1000000);
    d.speed->setValue(CAM_DEFAULT_SPEED);
    tl->addWidget(d.speed);
    button("camExportFanuc", "ui.cam.exportFanuc", [this] { exportPrograms("fanuc"); });
    button("camExportLinuxcnc", "ui.cam.exportLinuxcnc", [this] { exportPrograms("linuxcnc"); });
    button("camSheet", "ui.cam.sheet", [this] { exportSheet(); });
    tl->addStretch(1);

    d.panel = new QWidget(parent);
    d.panel->setObjectName("camPanel");
    auto* pl = new QVBoxLayout(d.panel);
    pl->addWidget(new QLabel(tr("ui.cam.machine"), d.panel));
    d.machine = new QComboBox(d.panel);
    d.machine->setObjectName("camMachine");
    pl->addWidget(d.machine);
    connect(d.machine, &QComboBox::currentIndexChanged, this, [this](int) {
        Impl& d = *d_;
        if (auto st = d.cam().setMachine(d.id, d.machine->currentData().toString().toStdString()); !st) d.fail(st.error());
        sync();
    });
    pl->addWidget(new QLabel(tr("ui.cam.material"), d.panel));
    d.group = new QComboBox(d.panel);
    d.group->setObjectName("camMaterialGroup");
    d.group->addItem(tr("ui.cam.groupByPart"), QString());
    for (const char* g : {"steel", "stainless", "castIron", "aluminum", "copper"}) d.group->addItem(tr((std::string("ui.cam.group.") + g).c_str()), QString::fromLatin1(g));
    pl->addWidget(d.group);
    connect(d.group, &QComboBox::currentIndexChanged, this, [this](int) {
        Impl& d = *d_;
        auto rec = d.cam().machining(d.id);
        if (!rec) return;
        const std::string g = d.group->currentData().toString().toStdString();
        if (g.empty()) rec->erase("materialGroup");
        else (*rec)["materialGroup"] = g;
        if (auto s2 = d.cam().setMachining(d.id, *rec); !s2) d.fail(s2.error());
        sync();
    });
    pl->addWidget(new QLabel(tr("ui.cam.stock"), d.panel));
    d.stockKind = new QComboBox(d.panel);
    d.stockKind->setObjectName("camStockKind");
    d.stockKind->addItem(tr("ui.cam.stockBox"), "box");
    d.stockKind->addItem(tr("ui.cam.stockCylinder"), "cylinder");
    pl->addWidget(d.stockKind);
    auto* ml = new QHBoxLayout;
    ml->addWidget(new QLabel(tr("ui.cam.stockMargin"), d.panel));
    d.margin = new QDoubleSpinBox(d.panel);
    d.margin->setObjectName("camStockMargin");
    d.margin->setRange(0, 1000);
    d.margin->setDecimals(2);
    ml->addWidget(d.margin);
    pl->addLayout(ml);
    auto stockChanged = [this] {
        Impl& d = *d_;
        auto rec = d.cam().machining(d.id);
        if (!rec) return;
        api::Json st = rec->value("stock", api::Json::object());
        const std::string kind = d.stockKind->currentData().toString().toStdString();
        const std::string m = QString::number(d.margin->value(), 'g', 6).toStdString() + " mm";
        if (kind == "box") {
            st = api::Json{{"kind", "box"}, {"margins", {m, m, m, m, "0 mm", m}}};
        } else {
            st = api::Json{{"kind", "cylinder"}, {"axis", "z"}, {"diameter", "0 mm"}, {"length", "0 mm"}, {"faceMargins", {m, m}}};
        }
        (*rec)["stock"] = st;
        if (auto s2 = d.cam().setMachining(d.id, *rec); !s2) d.fail(s2.error());
        sync();
    };
    connect(d.stockKind, &QComboBox::currentIndexChanged, this, [stockChanged](int) { stockChanged(); });
    connect(d.margin, &QDoubleSpinBox::editingFinished, this, stockChanged);
    pl->addWidget(new QLabel(tr("ui.cam.remarks"), d.panel));
    d.remarks = new QListWidget(d.panel);
    d.remarks->setObjectName("camRemarks");
    pl->addWidget(d.remarks, 1);
    pl->addWidget(new QLabel(tr("ui.cam.operations"), d.panel));
    d.operations = new QTreeWidget(d.panel);
    d.operations->setObjectName("camOperations");
    d.operations->setColumnCount(2);
    d.operations->setHeaderHidden(true);
    pl->addWidget(d.operations, 1);
    d.legend = new QLabel(d.panel);
    d.legend->setObjectName("camLegend");
    d.legend->setWordWrap(true);
    pl->addWidget(d.legend);
    d.status = new QLabel(d.panel);
    d.status->setObjectName("camStatus");
    d.status->setWordWrap(true);
    pl->addWidget(d.status);
    d.poll.setInterval(CAM_POLL_MS);
    connect(&d.poll, &QTimer::timeout, this, [this] { d_->pollPaths(); });
    d.player.setInterval(CAM_PLAYER_MS);
    connect(&d.player, &QTimer::timeout, this, [this] { d_->tick(); });
}

MachiningMode::~MachiningMode() = default;

QWidget* MachiningMode::ribbonTab() const { return d_->tab; }
QWidget* MachiningMode::panel() const { return d_->panel; }
bool MachiningMode::active() const { return !d_->id.empty(); }
const std::string& MachiningMode::machining() const { return d_->id; }
const api_cam::CamCheck& MachiningMode::lastCheck() const { return d_->check; }
const api_cam::CamPaths& MachiningMode::lastPaths() const { return d_->paths; }
const std::optional<api_cam::CamSimulation>& MachiningMode::lastSimulation() const { return d_->sim; }
bool MachiningMode::playing() const { return d_->player.isActive(); }

void MachiningMode::sync() {
    Impl& d = *d_;
    const auto held = api::core(*d.s).document().document;
    const doc::Element& el = held->active();
    const uint64_t rev = api::core(*d.s).revision();
    if (!el.isMachining()) {
        if (d.id.empty()) return;
        d.id.clear();
        d.check = {};
        d.paths = {};
        d.sim.reset();
        d.poll.stop();
        d.player.stop();
        d.view->setTemporaryLines({});
        return;
    }
    if (d.id == el.id() && d.revision == rev) return;
    if (d.id != el.id()) {
        d.check = {};
        d.paths = {};
    }
    d.id = el.id();
    d.revision = rev;
    d.sim.reset();
    d.limit = 0;
    d.player.stop();
    d.legend->clear();
    d.fillMachine();
    d.fillRemarks();
    d.pollPaths();
    if (!d.paths.ready) d.poll.start();
}

std::vector<app::DrawBody> MachiningMode::bodies() {
    Impl& d = *d_;
    std::vector<app::DrawBody> out;
    if (d.id.empty()) return out;
    if (d.sim && !d.sim->triangles.empty()) {
        std::vector<std::array<QVector3D, 3>> cls[3];
        const auto& V = d.sim->vertices;
        const auto& C = d.sim->colors;
        for (const auto& t : d.sim->triangles) {
            float r = 0, g = 0, b = 0;
            std::array<QVector3D, 3> tri;
            for (int k = 0; k < 3; ++k) {
                const size_t i = size_t(t[size_t(k)]);
                tri[size_t(k)] = QVector3D(V[i][0], V[i][1], V[i][2]);
                r += C[i][0], g += C[i][1], b += C[i][2];
            }
            cls[r >= g && r >= b ? 2 : b > g ? 0 : 1].push_back(tri);
        }
        MeshBuilder mb;
        mb.face("undercut", cls[0]);
        mb.face("ok", cls[1]);
        mb.face("gouge", cls[2]);
        app::DrawBody rest;
        rest.key = "cam-rest-" + std::to_string(d.revision) + "-" + std::to_string(d.sim->segments);
        rest.mesh = std::move(mb.m);
        rest.color = COLOR_CAM_OK;
        rest.pickable = false;
        rest.faceColors = {{"undercut", COLOR_CAM_UNDERCUT}, {"ok", COLOR_CAM_OK}, {"gouge", COLOR_CAM_GOUGE}};
        out.push_back(std::move(rest));
        if (d.sim->segments < d.sim->total) {
            const auto [r, h] = d.toolOf(d.sim->operation);
            const QVector3D tip = q(d.sim->tool);
            std::vector<std::array<QVector3D, 3>> tris;
            for (int i = 0; i < CAM_TOOL_SEGMENTS; ++i) {
                const double a0 = 2 * PI * i / CAM_TOOL_SEGMENTS, a1 = 2 * PI * (i + 1) / CAM_TOOL_SEGMENTS;
                const QVector3D p0(float(r * std::cos(a0)), float(r * std::sin(a0)), 0), p1(float(r * std::cos(a1)), float(r * std::sin(a1)), 0);
                const QVector3D up(0, 0, float(h));
                tris.push_back({tip + p0, tip + p1, tip + p1 + up});
                tris.push_back({tip + p0, tip + p1 + up, tip + p0 + up});
                tris.push_back({tip, tip + p1, tip + p0});
            }
            MeshBuilder tb;
            tb.face("tool", tris);
            app::DrawBody tool;
            tool.key = "cam-tool-" + std::to_string(d.sim->segments);
            tool.mesh = std::move(tb.m);
            tool.color = COLOR_CAM_TOOL;
            tool.pickable = false;
            out.push_back(std::move(tool));
        }
        return out;
    }
    auto m = d.cam().partMesh(d.id, CAM_PART_CHORD);
    if (!m) {
        d.fail(m.error());
        return out;
    }
    app::DrawBody part;
    part.key = "cam-part-" + std::to_string(d.revision);
    part.mesh = std::move(*m);
    part.color = COLOR_CAM_PART;
    part.pickable = false;
    for (const auto& f : d.check.warningFaces) part.faceColors[f] = COLOR_CAM_WARNING;
    for (const auto& f : d.check.badFaces) part.faceColors[f] = COLOR_CAM_BAD;
    out.push_back(std::move(part));
    return out;
}

void MachiningMode::check() {
    Impl& d = *d_;
    auto r = d.cam().check(d.id);
    if (!r) {
        d.fail(r.error());
        return;
    }
    d.check = *r;
    d.sim.reset();
    d.fillRemarks();
    emit sceneChanged();
}

void MachiningMode::suggest() {
    Impl& d = *d_;
    if (auto s = d.cam().suggest(d.id); !s) d.fail(s.error());
    sync();
}

void MachiningMode::calculate() {
    Impl& d = *d_;
    d.sim.reset();
    d.pollPaths();
    if (!d.paths.ready) d.poll.start();
}

void MachiningMode::simulate(int segments) {
    Impl& d = *d_;
    d.player.stop();
    d.limit = segments;
    d.runSimulation(segments);
}

void MachiningMode::play() {
    Impl& d = *d_;
    if (!d.sim) {
        d.limit = 0;
        d.runSimulation(1);
        if (!d.sim) return;
    }
    if (d.limit >= d.sim->total || d.limit == 0) d.limit = 0;
    d.player.start();
}

void MachiningMode::pause() { d_->player.stop(); }

void MachiningMode::stepForward() {
    Impl& d = *d_;
    d.player.stop();
    if (!d.sim) d.runSimulation(1);
    d.tick();
}

void MachiningMode::setSpeed(int segmentsPerTick) { d_->speed->setValue(segmentsPerTick); }

Status MachiningMode::exportPrograms(const std::string& post) {
    Impl& d = *d_;
    auto r = d.cam().exportPrograms(d.id, ".", post);
    if (!r) {
        d.fail(r.error());
        return r.error();
    }
    QStringList files;
    for (const auto& f : *r) files << QString::fromStdString(f);
    d.say(fill(tr("ui.cam.exported"), {{"path", files.join(", ")}}));
    return okStatus();
}

Status MachiningMode::exportSheet() {
    Impl& d = *d_;
    const auto held = api::core(*d.s).document().document;
    const int i = held->elementIndex(d.id);
    const std::string name = (i >= 0 ? held->elements()[size_t(i)].name() : d.id) + ".html";
    auto s = d.cam().exportSetupSheet(d.id, name, language().toStdString());
    if (!s) {
        d.fail(s.error());
        return s;
    }
    d.say(fill(tr("ui.cam.exported"), {{"path", QString::fromStdString(name)}}));
    return okStatus();
}

QString remarkText(const api_cam::CamRemark& r) {
    std::map<QString, QString> v;
    for (auto it = r.values.begin(); it != r.values.end(); ++it)
        v[QString::fromStdString(it.key())] = it.value().is_number() ? number(it.value().get<double>()) : QString::fromStdString(it.value().dump());
    return fill(tr(("ui.cam.remark." + r.code).c_str()), v);
}

}
