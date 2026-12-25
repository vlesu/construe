// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/motion_panel.h"

#include "api_assembly/assembly_state.h"
#include "api_assembly/motion.h"
#include "app_features/panel_model.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_header_api.h"
#include "doc/model.h"
#include "doc/model.h"
#include "io_mesh/png_encode.h"
#include "io_video/video.h"

#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPainter>
#include <QScrollArea>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace construe::app_assembly {

using app::text;

MotionStudyPanel::~MotionStudyPanel() = default;

namespace {

QString T(const char* key) { return QString::fromUtf8(app::txt(key)); }
constexpr double DEG = 180 / std::numbers::pi;
enum DriveCol { COL_MATE, COL_COORD, COL_LAW, COL_UNIT, COL_VALUE, COL_BOUNCE, COL_REPEAT, COL_COUNT };
const char* const LAWS[] = {"speed", "table", "expression"};

const doc::Mate* findMate(const doc::Document& d, const std::string& key) {
    const auto slash = key.find('/');
    const doc::Element* el = &d.active();
    std::string id = key;
    if (slash != std::string::npos) {
        el = nullptr;
        for (const auto& in : d.active().instances())
            if (in.id() == key.substr(0, slash) && in.refFile().empty())
                if (const int k = d.elementIndex(in.refElement()); k >= 0) el = &d.elements()[size_t(k)];
        id = key.substr(slash + 1);
    }
    if (!el) return nullptr;
    for (const auto& m : el->mates())
        if (m.id() == id) return &m;
    return nullptr;
}
const std::pair<const char*, const char*> UNITS[] = {{"deg/s", "ui.motion.unitDegS"}, {"rpm", "ui.motion.unitRpm"}, {"mm/s", "ui.motion.unitMmS"}};
const double SPEEDS[] = {0.25, 0.5, 1, 2, 4};

QString number(double v) { return QString::number(v, 'g', 6); }

QString valueText(const Json& d) {
    const std::string law = d.value("law", std::string("speed"));
    if (law == "table") {
        QStringList pts;
        for (const auto& p : d.value("points", Json::array())) pts << number(p[0].get<double>()) + ":" + number(p[1].get<double>());
        return pts.join("; ");
    }
    if (law == "expression") return QString::fromStdString(d.value("expression", std::string()));
    QString s = number(d.value("start", 0.0));
    if (d.contains("end")) s += "…" + number(d["end"].get<double>());
    return s;
}

}

MotionMarks::MotionMarks(QWidget* parent) : QWidget(parent) {
    setObjectName("motionMarks");
    setFixedHeight(8);
}

void MotionMarks::setMarks(std::vector<std::pair<double, int>> marks, double duration) {
    marks_ = std::move(marks);
    duration_ = duration > 0 ? duration : 1;
    update();
}

void MotionMarks::paintEvent(QPaintEvent*) {
    QPainter p(this);
    for (const auto& [t, kind] : marks_) {
        const int x = int(std::lround(t / duration_ * (width() - 1)));
        p.setPen(QPen(kind == 2 ? QColor(220, 40, 40) : kind == 1 ? QColor(230, 150, 0) : QColor(40, 120, 220), 2));
        p.drawLine(x, 0, x, height());
    }
}

MotionPanelImpl::MotionPanelImpl(app::PanelModel& model, QWidget* parent) : app::CommandPanel(parent), model_(model) {
    setObjectName("motionPanel");
    auto* col = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(T("ui.motion.study"), app::PanelHeaderCommandButtons{"motionOk", "motionCancel"});
    setAcceptButton(head->okButton());
    col->addWidget(head->widget());
    {
        auto* scroll = new QScrollArea;
        scroll->setObjectName("motionScroll");
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto* body = new QWidget;
        scroll->setWidget(body);
        col->addWidget(scroll, 1);
        col = new QVBoxLayout(body);
        col->setContentsMargins(0, 0, 0, 0);
    }
    connect(head->okButton(), &QAbstractButton::clicked, this, [this] {
        writeRecord();
        start({});
        emit closed();
    });
    if (auto* c = head->cancelButton())
        connect(c, &QAbstractButton::clicked, this, [this] {
            start({});
            emit closed();
        });
    auto* form = new QFormLayout;
    col->addLayout(form);
    name_ = new QLineEdit;
    name_->setObjectName("motionName");
    form->addRow(T("ui.common.name"), name_);
    connect(name_, &QLineEdit::editingFinished, this, [this] {
        if (study_.empty() || name_->text().trimmed().isEmpty()) return;
        (void)api_assembly::MotionApi(model_.session()).renameMotion(study_, name_->text().toStdString());
    });
    duration_ = new QDoubleSpinBox;
    duration_->setObjectName("motionDuration");
    duration_->setRange(0.01, 3600);
    duration_->setDecimals(2);
    form->addRow(T("ui.motion.duration"), duration_);
    fps_ = new QSpinBox;
    fps_->setObjectName("motionFps");
    fps_->setRange(1, 240);
    form->addRow(T("ui.motion.fps"), fps_);
    mode_ = new QComboBox;
    mode_->setObjectName("motionMode");
    mode_->addItem(T("ui.motion.kinematics"), "kinematics");
    mode_->addItem(T("ui.motion.dynamics"), "dynamics");
    form->addRow(T("ui.motion.mode"), mode_);
    for (auto* w : {static_cast<QWidget*>(duration_), static_cast<QWidget*>(fps_)}) {
        if (auto* sb = qobject_cast<QAbstractSpinBox*>(w)) connect(sb, &QAbstractSpinBox::editingFinished, this, [this] { writeRecord(); });
    }
    col->addWidget(new QLabel(T("ui.motion.drives")));
    drives_ = new QTableWidget(0, COL_COUNT);
    drives_->setObjectName("motionDrives");
    drives_->setHorizontalHeaderLabels({T("ui.motion.mate"), T("ui.motion.coordinate"), T("ui.motion.law"), T("ui.motion.unit"),
                                        T("ui.motion.value"), T("ui.motion.bounce"), T("ui.motion.repeat")});
    drives_->horizontalHeader()->setStretchLastSection(true);
    drives_->setMinimumHeight(110);
    col->addWidget(drives_);
    {
        auto* row = new QHBoxLayout;
        auto* add = new QPushButton(T("ui.motion.addDrive"));
        add->setObjectName("motionAddDrive");
        auto* del = new QPushButton(T("ui.motion.removeDrive"));
        del->setObjectName("motionRemoveDrive");
        row->addWidget(add);
        row->addWidget(del);
        row->addStretch(1);
        col->addLayout(row);
        connect(add, &QPushButton::clicked, this, [this] {
            const auto ms = mates();
            addDriveRow(Json{{"mate", ms.empty() ? std::string() : ms.front().first}, {"law", "speed"}, {"unit", "deg/s"}, {"start", 30.0}});
            writeRecord();
        });
        connect(del, &QPushButton::clicked, this, [this] {
            if (drives_->currentRow() >= 0) drives_->removeRow(drives_->currentRow());
            writeRecord();
        });
    }
    collisions_ = new QCheckBox(T("ui.motion.checkCollisions"));
    collisions_->setObjectName("motionCollisions");
    col->addWidget(collisions_);
    connect(collisions_, &QCheckBox::toggled, this, [this] { writeRecord(); });
    buildDynamics(col);
    connect(mode_, &QComboBox::currentIndexChanged, this, [this] {
        const bool dyn = dynamicsMode();
        setMode(dyn);
        if (loading_ || study_.empty()) return;
        if (dyn) {
            writeDynamics();
            fillMasses();
        } else {
            if (auto r = api_assembly::MotionApi(model_.session()).updateMotion(study_, Json{{"dynamics", nullptr}}); !r) report_->addItem(app::errorText(r.error()));
            dynResult_.reset();
            result_ = api_assembly::MotionApi(model_.session()).motionFrames(study_);
            showDynamics();
            showResult();
        }
    });
    {
        auto* row = new QHBoxLayout;
        solve_ = new QPushButton(T("ui.motion.solve"));
        solve_->setObjectName("motionSolve");
        cancelBtn_ = new QPushButton(T("ui.motion.stopButton"));
        cancelBtn_->setObjectName("motionStop");
        cancelBtn_->setEnabled(false);
        row->addWidget(solve_);
        row->addWidget(cancelBtn_);
        col->addLayout(row);
        progress_ = new QProgressBar;
        progress_->setObjectName("motionProgress");
        progress_->setRange(0, 1000);
        progress_->setVisible(false);
        col->addWidget(progress_);
        connect(solve_, &QPushButton::clicked, this, [this] {
            if (dynamicsMode()) solveDynamics();
            else solve(false);
        });
        connect(cancelBtn_, &QPushButton::clicked, this, [this] { cancel_ = true; });
    }
    report_ = new QListWidget;
    report_->setObjectName("motionReport");
    report_->setMaximumHeight(90);
    col->addWidget(report_);
    {
        auto* row = new QHBoxLayout;
        continue_ = new QPushButton(T("ui.motion.continue"));
        continue_->setObjectName("motionContinue");
        continue_->setEnabled(false);
        keep_ = new QPushButton(T("ui.motion.keepFrame"));
        keep_->setObjectName("motionKeepFrame");
        row->addWidget(continue_);
        row->addWidget(keep_);
        col->addLayout(row);
        connect(continue_, &QPushButton::clicked, this, [this] { solve(true); });
        connect(keep_, &QPushButton::clicked, this, [this] {
            if (frame_ < 0) return;
            if (auto r = api_assembly::MotionApi(model_.session()).applyMotionFrame(study_, frame_); !r) report_->addItem(app::errorText(r.error()));
        });
    }
    extremes_ = new QPushButton(T("ui.motion.checkExtremes"));
    extremes_->setObjectName("motionExtremes");
    col->addWidget(extremes_);
    connect(extremes_, &QPushButton::clicked, this, [this] { checkExtremes(); });
    extremeTable_ = new QTableWidget(0, 3);
    extremeTable_->setObjectName("motionExtremeTable");
    extremeTable_->setHorizontalHeaderLabels({T("ui.motion.position"), T("ui.motion.pairs"), T("ui.motion.volume")});
    extremeTable_->horizontalHeader()->setStretchLastSection(true);
    extremeTable_->setVisible(false);
    col->addWidget(extremeTable_);
    col->addWidget(new QLabel(T("ui.motion.video")));
    {
        auto* vf = new QFormLayout;
        videoFormat_ = new QComboBox;
        videoFormat_->setObjectName("motionVideoFormat");
        videoFormat_->addItem("MP4", "mp4");
        videoFormat_->addItem("GIF", "gif");
        videoFormat_->addItem(T("ui.motion.pngFrames"), "png");
        vf->addRow(T("ui.motion.format"), videoFormat_);
        videoSize_ = new QComboBox;
        videoSize_->setObjectName("motionVideoSize");
        videoSize_->addItem(T("ui.motion.sizeAsView"), QSize());
        videoSize_->addItem("1280 × 720", QSize(1280, 720));
        videoSize_->addItem("1920 × 1080", QSize(1920, 1080));
        videoSize_->addItem(T("ui.motion.sizeOwn"), QSize(-1, -1));
        vf->addRow(T("ui.motion.frameSize"), videoSize_);
        videoWidth_ = new QSpinBox;
        videoWidth_->setObjectName("motionVideoWidth");
        videoWidth_->setRange(16, video::VIDEO_MAX_SIZE);
        videoWidth_->setValue(800);
        videoHeight_ = new QSpinBox;
        videoHeight_->setObjectName("motionVideoHeight");
        videoHeight_->setRange(16, video::VIDEO_MAX_SIZE);
        videoHeight_->setValue(600);
        auto* own = new QWidget;
        auto* ol = new QHBoxLayout(own);
        ol->setContentsMargins(0, 0, 0, 0);
        ol->addWidget(videoWidth_);
        ol->addWidget(new QLabel("×"));
        ol->addWidget(videoHeight_);
        vf->addRow(QString(), own);
        own->setEnabled(false);
        connect(videoSize_, &QComboBox::currentIndexChanged, this, [this, own] { own->setEnabled(videoSize_->currentData().toSize() == QSize(-1, -1)); });
        videoPath_ = new QLineEdit;
        videoPath_->setObjectName("motionVideoPath");
        auto* browse = new QPushButton(T("ui.common.browse"));
        browse->setObjectName("motionVideoBrowse");
        auto* pr = new QWidget;
        auto* pl = new QHBoxLayout(pr);
        pl->setContentsMargins(0, 0, 0, 0);
        pl->addWidget(videoPath_, 1);
        pl->addWidget(browse);
        vf->addRow(T("ui.motion.file"), pr);
        col->addLayout(vf);
        connect(browse, &QPushButton::clicked, this, [this] { browseVideo(); });
        video_ = new QPushButton(T("ui.motion.recordVideo"));
        video_->setObjectName("motionVideo");
        col->addWidget(video_);
        connect(video_, &QPushButton::clicked, this, [this] { recordVideo(); });
    }
    col->addWidget(new QLabel(T("ui.motion.trace")));
    {
        auto* tf = new QFormLayout;
        tracePoint_ = new QLineEdit;
        tracePoint_->setObjectName("motionTracePoint");
        tracePoint_->setPlaceholderText(T("ui.motion.tracePointHint"));
        tf->addRow(T("ui.motion.point"), tracePoint_);
        traceRelative_ = new QComboBox;
        traceRelative_->setObjectName("motionTraceRelative");
        tf->addRow(T("ui.motion.relative"), traceRelative_);
        col->addLayout(tf);
        auto* row = new QHBoxLayout;
        traceBtn_ = new QPushButton(T("ui.motion.showTrace"));
        traceBtn_->setObjectName("motionTrace");
        traceCsv_ = new QPushButton(T("ui.motion.saveCsv"));
        traceCsv_->setObjectName("motionTraceCsv");
        traceCurve_ = new QPushButton(T("ui.motion.traceCurve"));
        traceCurve_->setObjectName("motionTraceCurve");
        row->addWidget(traceBtn_);
        row->addWidget(traceCsv_);
        row->addWidget(traceCurve_);
        col->addLayout(row);
        traceTable_ = new QTableWidget(0, 4);
        traceTable_->setObjectName("motionTraceTable");
        traceTable_->setHorizontalHeaderLabels({"t, " + T("ui.motion.seconds"), "x", "y", "z"});
        traceTable_->setMaximumHeight(120);
        col->addWidget(traceTable_);
        connect(traceBtn_, &QPushButton::clicked, this, [this] { trace(); });
        connect(traceCsv_, &QPushButton::clicked, this, [this] { saveTraceCsv(); });
        connect(traceCurve_, &QPushButton::clicked, this, [this] { traceCurve(); });
    }
    col->addStretch(1);
    timeline_ = new QWidget;
    timeline_->setObjectName("motionTimeline");
    auto* tl = new QVBoxLayout(timeline_);
    tl->setContentsMargins(4, 2, 4, 2);
    auto* bar = new QHBoxLayout;
    auto tool = [&](const char* name, const QString& glyph, const char* tip) {
        auto* b = new QToolButton;
        b->setObjectName(name);
        b->setText(glyph);
        b->setToolTip(T(tip));
        bar->addWidget(b);
        return b;
    };
    toStart_ = tool("motionToStart", "⏮", "ui.motion.toStart");
    stepBack_ = tool("motionStepBack", "◀", "ui.motion.stepBack");
    play_ = tool("motionPlay", "▶", "ui.motion.play");
    play_->setCheckable(true);
    stepFwd_ = tool("motionStepForward", "▶|", "ui.motion.stepForward");
    toEnd_ = tool("motionToEnd", "⏭", "ui.motion.toEnd");
    slider_ = new QSlider(Qt::Horizontal);
    slider_->setObjectName("motionSlider");
    slider_->setRange(0, 0);
    auto* sliderCol = new QVBoxLayout;
    sliderCol->setSpacing(0);
    sliderCol->addWidget(slider_);
    marks_ = new MotionMarks;
    sliderCol->addWidget(marks_);
    bar->addLayout(sliderCol, 1);
    time_ = new QLabel("0.00 " + T("ui.motion.seconds"));
    time_->setObjectName("motionTime");
    bar->addWidget(time_);
    speed_ = new QComboBox;
    speed_->setObjectName("motionSpeed");
    for (double s : SPEEDS) speed_->addItem("×" + QString::number(s), s);
    speed_->setCurrentIndex(2);
    bar->addWidget(speed_);
    loop_ = new QCheckBox(T("ui.motion.loop"));
    loop_->setObjectName("motionLoop");
    bounce_ = new QCheckBox(T("ui.motion.pingPong"));
    bounce_->setObjectName("motionPingPong");
    bar->addWidget(loop_);
    bar->addWidget(bounce_);
    tl->addLayout(bar);
    timeline_->setVisible(false);
    connect(toStart_, &QToolButton::clicked, this, [this] { setFrame(0); });
    connect(toEnd_, &QToolButton::clicked, this, [this] { setFrame(result_ ? int(result_->frames.size()) - 1 : -1); });
    connect(stepBack_, &QToolButton::clicked, this, [this] { setFrame(std::max(0, frame_ - 1)); });
    connect(stepFwd_, &QToolButton::clicked, this, [this] { setFrame(frame_ + 1); });
    connect(play_, &QToolButton::toggled, this, [this](bool on) { play(on); });
    connect(slider_, &QSlider::valueChanged, this, [this](int v) {
        if (v != frame_) setFrame(v);
    });
    connect(&timer_, &QTimer::timeout, this, [this] { tick(); });
    if (parent) {
        timeline_->setParent(parent);
        parent->installEventFilter(this);
        setAutoFillBackground(true);
        timeline_->setAutoFillBackground(true);
    }
    hide();
}

bool MotionPanelImpl::eventFilter(QObject* o, QEvent* e) {
    if (o == parentWidget() && e->type() == QEvent::Resize) place();
    return app::CommandPanel::eventFilter(o, e);
}

void MotionPanelImpl::place() {
    QWidget* p = parentWidget();
    if (!p) return;
    const int th = timeline_->sizeHint().height();
    timeline_->setGeometry(0, p->height() - th, p->width(), th);
    setGeometry(0, 0, std::min(420, p->width() / 2), std::max(0, p->height() - th));
}

QString MotionPanelImpl::prompt() const { return T("ui.motion.prompt"); }

std::vector<std::pair<std::string, QString>> MotionPanelImpl::mates() const {
    std::vector<std::pair<std::string, QString>> out;
    const auto d = model_.doc();
    if (!d || d->active().kind() != "assembly") return out;
    const auto drivable = [](const doc::Mate& m) {
        return !doc::mateCoordinates(m.type(), m.kind()).empty() || m.type() == "gear" || m.type() == "screw" || m.type() == "cam";
    };
    for (const auto& m : d->active().mates())
        if (drivable(m)) out.push_back({m.id(), QString::fromStdString(m.name())});
    for (const auto& in : d->active().instances()) {
        if (!in.refFile().empty() || in.suppressed()) continue;
        const int k = d->elementIndex(in.refElement());
        if (k < 0 || d->elements()[size_t(k)].kind() != "assembly") continue;
        for (const auto& m : d->elements()[size_t(k)].mates())
            if (drivable(m)) out.push_back({in.id() + "/" + m.id(), QString::fromStdString(in.name() + " / " + m.name())});
    }
    return out;
}

void MotionPanelImpl::addDriveRow(const Json& d) {
    const int r = drives_->rowCount();
    drives_->insertRow(r);
    auto* mate = new QComboBox;
    mate->setObjectName("motionDriveMate");
    for (const auto& [id, name] : mates()) mate->addItem(name, QString::fromStdString(id));
    mate->setCurrentIndex(std::max(0, mate->findData(QString::fromStdString(d.value("mate", std::string())))));
    auto* coord = new QComboBox;
    coord->setObjectName("motionDriveCoordinate");
    auto fillCoords = [this, mate, coord] {
        const std::string id = mate->currentData().toString().toStdString();
        const QString keep = coord->currentData().toString();
        coord->clear();
        coord->addItem(T("ui.motion.mainCoordinate"), QString());
        if (const auto d = model_.doc())
            if (const doc::Mate* m = findMate(*d, id))
                for (const auto& c : doc::mateCoordinates(m->type(), m->kind())) coord->addItem(T(("ui.motion.coord." + c).c_str()), QString::fromStdString(c));
        coord->setCurrentIndex(std::max(0, coord->findData(keep)));
    };
    fillCoords();
    coord->setCurrentIndex(std::max(0, coord->findData(QString::fromStdString(d.value("coord", std::string())))));
    auto* law = new QComboBox;
    law->setObjectName("motionDriveLaw");
    for (const char* l : LAWS) law->addItem(T((std::string("ui.motion.law.") + l).c_str()), l);
    law->setCurrentIndex(std::max(0, law->findData(QString::fromStdString(d.value("law", std::string("speed"))))));
    auto* unit = new QComboBox;
    unit->setObjectName("motionDriveUnit");
    for (const auto& [u, key] : UNITS) unit->addItem(T(key), u);
    unit->setCurrentIndex(std::max(0, unit->findData(QString::fromStdString(d.value("unit", std::string("deg/s"))))));
    auto* value = new QLineEdit(valueText(d));
    value->setObjectName("motionDriveValue");
    auto* bounce = new QCheckBox;
    bounce->setObjectName("motionDriveBounce");
    bounce->setChecked(d.value("bounce", false));
    auto* repeat = new QCheckBox;
    repeat->setObjectName("motionDriveRepeat");
    repeat->setChecked(d.value("repeat", false));
    drives_->setCellWidget(r, COL_MATE, mate);
    drives_->setCellWidget(r, COL_COORD, coord);
    drives_->setCellWidget(r, COL_LAW, law);
    drives_->setCellWidget(r, COL_UNIT, unit);
    drives_->setCellWidget(r, COL_VALUE, value);
    drives_->setCellWidget(r, COL_BOUNCE, bounce);
    drives_->setCellWidget(r, COL_REPEAT, repeat);
    auto write = [this] { writeRecord(); };
    connect(mate, &QComboBox::currentIndexChanged, this, [fillCoords, write] {
        fillCoords();
        write();
    });
    for (QComboBox* c : {coord, law, unit}) connect(c, &QComboBox::currentIndexChanged, this, write);
    connect(value, &QLineEdit::editingFinished, this, write);
    for (QCheckBox* c : {bounce, repeat}) connect(c, &QCheckBox::toggled, this, write);
}

Json MotionPanelImpl::drivesJson() const {
    Json out = Json::array();
    for (int r = 0; r < drives_->rowCount(); ++r) {
        auto* mate = qobject_cast<QComboBox*>(drives_->cellWidget(r, COL_MATE));
        auto* coord = qobject_cast<QComboBox*>(drives_->cellWidget(r, COL_COORD));
        auto* law = qobject_cast<QComboBox*>(drives_->cellWidget(r, COL_LAW));
        auto* unit = qobject_cast<QComboBox*>(drives_->cellWidget(r, COL_UNIT));
        auto* value = qobject_cast<QLineEdit*>(drives_->cellWidget(r, COL_VALUE));
        auto* bounce = qobject_cast<QCheckBox*>(drives_->cellWidget(r, COL_BOUNCE));
        auto* repeat = qobject_cast<QCheckBox*>(drives_->cellWidget(r, COL_REPEAT));
        if (!mate || mate->currentData().toString().isEmpty()) continue;
        Json d = {{"mate", mate->currentData().toString().toStdString()}};
        if (!coord->currentData().toString().isEmpty()) d["coord"] = coord->currentData().toString().toStdString();
        const std::string l = law->currentData().toString().toStdString();
        d["law"] = l;
        const QString v = value->text().trimmed();
        if (l == "speed") {
            d["unit"] = unit->currentData().toString().toStdString();
            const QStringList se = QString(v).replace("...", "…").split("…");
            d["start"] = se.value(0).toDouble();
            if (se.size() > 1) d["end"] = se.value(1).toDouble();
        } else if (l == "table") {
            Json pts = Json::array();
            for (const QString& p : v.split(';', Qt::SkipEmptyParts)) {
                const QStringList tv = p.split(':');
                if (tv.size() == 2) pts.push_back(Json::array({tv[0].trimmed().toDouble(), tv[1].trimmed().toDouble()}));
            }
            if (pts.size() < 2) pts = Json::array({Json::array({0.0, 0.0}), Json::array({1.0, 0.0})});
            d["points"] = pts;
        } else {
            d["expression"] = v.isEmpty() ? std::string("0") : v.toStdString();
        }
        if (bounce->isChecked()) d["bounce"] = true;
        if (repeat->isChecked()) d["repeat"] = true;
        out.push_back(d);
    }
    return out;
}

void MotionPanelImpl::fillDrives(const Json& def) {
    drives_->setRowCount(0);
    for (const auto& d : def.value("drives", Json::array())) addDriveRow(d);
}

void MotionPanelImpl::start(const std::string& id) {
    play(false);
    study_ = id;
    result_.reset();
    frame_ = -1;
    report_->clear();
    extremeTable_->setVisible(false);
    traceTable_->setRowCount(0);
    timeline_->setVisible(!id.empty());
    setVisible(!id.empty());
    place();
    if (!id.empty()) {
        raise();
        timeline_->raise();
    }
    if (id.empty()) {
        emit showFrame({});
        return;
    }
    loading_ = true;
    const auto d = model_.doc();
    for (const auto& m : d->active().motions())
        if (m.id() == id) {
            name_->setText(QString::fromStdString(m.name()));
            duration_->setValue(m.def().value("duration", 1.0));
            fps_->setValue(m.def().value("fps", regen::MOTION_DEFAULT_FPS));
            collisions_->setChecked(!m.def().value("collisions", Json::object()).value("off", false));
            fillDrives(m.def());
            setMode(m.def().contains("dynamics"));
            fillDynamics(m.def().value("dynamics", Json::object()));
        }
    traceRelative_->clear();
    traceRelative_->addItem(T("ui.motion.assemblyFrame"), QString());
    for (const auto& in : d->active().instances()) traceRelative_->addItem(QString::fromStdString(in.name()), QString::fromStdString(in.id()));
    loading_ = false;
    dynResult_.reset();
    if (dynamicsMode()) {
        fillMasses();
        dynResult_ = api_assembly::MotionApi(model_.session()).dynamicsResult(id);
        showDynamics();
        if (!dynResult_) showResult();
        return;
    }
    result_ = api_assembly::MotionApi(model_.session()).motionFrames(id);
    showDynamics();
    showResult();
}

void MotionPanelImpl::writeRecord() {
    if (loading_ || study_.empty()) return;
    Json def = {{"duration", duration_->value()}, {"fps", fps_->value()}, {"drives", drivesJson()}};
    def["collisions"] = collisions_->isChecked() ? Json(nullptr) : Json{{"off", true}};
    if (auto r = api_assembly::MotionApi(model_.session()).updateMotion(study_, def); !r) report_->addItem(app::errorText(r.error()));
    result_.reset();
    if (dynResult_) {
        dynResult_.reset();
        showDynamics();
    }
    showResult();
}

void MotionPanelImpl::solve(bool continueAfterCollision) {
    if (study_.empty()) return;
    writeRecord();
    play(false);
    cancel_ = false;
    solve_->setEnabled(false);
    cancelBtn_->setEnabled(true);
    progress_->setVisible(true);
    progress_->setValue(0);
    auto r = api_assembly::MotionApi(model_.session()).solveMotion(
        study_, continueAfterCollision,
        [this](double f) {
            progress_->setValue(int(std::lround(f * 1000)));
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
            QApplication::processEvents();
        },
        [this] { return cancel_; });
    solve_->setEnabled(true);
    cancelBtn_->setEnabled(false);
    progress_->setVisible(false);
    report_->clear();
    if (!r) {
        report_->addItem(app::errorText(r.error()));
        result_.reset();
    } else {
        result_ = *r;
    }
    showResult();
}

void MotionPanelImpl::showResult() {
    report_->clear();
    std::vector<std::pair<double, int>> marks;
    bool collided = false;
    if (result_) {
        for (const auto& e : result_->driveErrors) report_->addItem(app::errorText(e));
        for (const auto& ev : result_->events) {
            const QString t = QString::number(ev.t, 'f', 3);
            if (ev.kind == regen::MotionEvent::Kind::Limit) {
                QString mate = QString::fromStdString(ev.mate);
                for (const auto& [id, name] : mates())
                    if (id == ev.mate) mate = name;
                const bool angle = ev.coordinate.rfind("angle", 0) == 0;
                report_->addItem(text("ui.motion.stop", {{"mate", mate}, {"value", angle ? number(ev.value * DEG) + "°" : number(ev.value) + " mm"}, {"t", t}}));
                marks.push_back({ev.t, 0});
            } else if (ev.kind == regen::MotionEvent::Kind::Jam) {
                QStringList ms;
                for (const auto& m : ev.mates) ms << QString::fromStdString(m);
                report_->addItem(text("ui.motion.jam", {{"t", t}, {"mates", ms.join(", ")}}));
                marks.push_back({ev.t, 1});
            } else {
                report_->addItem(text("ui.motion.collision", {{"a", QString::fromStdString(ev.collision.pair[0])}, {"b", QString::fromStdString(ev.collision.pair[1])}, {"t", t},
                                                               {"x", number(ev.collision.point.x())}, {"y", number(ev.collision.point.y())}, {"z", number(ev.collision.point.z())}}));
                marks.push_back({ev.t, 2});
                collided = true;
            }
        }
        if (result_->events.empty() && result_->driveErrors.empty()) report_->addItem(text("ui.motion.done", {{"frames", QString::number(result_->frames.size())}}));
    }
    continue_->setEnabled(collided && result_ && result_->stopped);
    marks_->setMarks(marks, duration_->value());
    const int n = result_ ? int(result_->frames.size()) : 0;
    {
        const QSignalBlocker b(slider_);
        slider_->setRange(0, std::max(0, n - 1));
    }
    for (QWidget* w : {static_cast<QWidget*>(toStart_), static_cast<QWidget*>(stepBack_), static_cast<QWidget*>(play_), static_cast<QWidget*>(stepFwd_),
                       static_cast<QWidget*>(toEnd_), static_cast<QWidget*>(slider_), static_cast<QWidget*>(keep_), static_cast<QWidget*>(traceBtn_)})
        w->setEnabled(n > 0);
    setFrame(n > 0 ? 0 : -1);
}

void MotionPanelImpl::setFrame(int k) {
    const int n = result_ ? int(result_->frames.size()) : 0;
    if (n == 0) {
        frame_ = -1;
        time_->setText("0.00 " + T("ui.motion.seconds"));
        emit showFrame({});
        return;
    }
    frame_ = std::clamp(k, 0, n - 1);
    {
        const QSignalBlocker b(slider_);
        slider_->setValue(frame_);
    }
    time_->setText(QString::number(result_->frames[size_t(frame_)].t, 'f', 2) + " " + T("ui.motion.seconds"));
    emit showFrame(result_->frames[size_t(frame_)].placements);
}

void MotionPanelImpl::play(bool on) {
    if (!on) {
        timer_.stop();
        if (play_->isChecked()) {
            const QSignalBlocker b(play_);
            play_->setChecked(false);
        }
        play_->setText("▶");
        return;
    }
    if (!result_ || result_->frames.empty()) {
        const QSignalBlocker b(play_);
        play_->setChecked(false);
        return;
    }
    dir_ = 1;
    if (frame_ >= int(result_->frames.size()) - 1) setFrame(0);
    play_->setText("⏸");
    const double fps = std::max(1, fps_->value()) * speed_->currentData().toDouble();
    timer_.start(std::max(1, int(std::lround(1000 / fps))));
}

void MotionPanelImpl::tick() {
    const int n = result_ ? int(result_->frames.size()) : 0;
    if (n == 0) return play(false);
    int next = frame_ + dir_;
    if (next >= n || next < 0) {
        if (bounce_->isChecked()) {
            dir_ = -dir_;
            next = frame_ + dir_;
            if (next < 0 || next >= n) next = frame_;
            if (dir_ > 0 && !loop_->isChecked()) return play(false);
        } else if (loop_->isChecked()) {
            next = 0;
        } else {
            return play(false);
        }
    }
    setFrame(next);
}

void MotionPanelImpl::checkExtremes() {
    auto r = api_assembly::MotionApi(model_.session()).checkExtremePositions(study_);
    extremeTable_->setRowCount(0);
    extremeTable_->setVisible(true);
    if (!r) {
        report_->addItem(app::errorText(r.error()));
        return;
    }
    for (const auto& row : r->rows) {
        const int i = extremeTable_->rowCount();
        extremeTable_->insertRow(i);
        QStringList pos, pairs;
        double vol = 0;
        for (const auto& [k, v] : row.coordinates) pos << QString::fromStdString(k) + " = " + (k.find("#angle") != std::string::npos ? number(v * DEG) + "°" : number(v));
        for (const auto& p : row.pairs) pairs << QString::fromStdString(p.pair[0] + " — " + p.pair[1]);
        for (double v : row.volumes) vol += v;
        extremeTable_->setItem(i, 0, new QTableWidgetItem(pos.join(", ")));
        extremeTable_->setItem(i, 1, new QTableWidgetItem(row.solved ? (pairs.isEmpty() ? T("ui.motion.noCollisions") : pairs.join("; ")) : T("ui.motion.notSolved")));
        extremeTable_->setItem(i, 2, new QTableWidgetItem(pairs.isEmpty() ? QString() : number(vol) + " mm³"));
    }
}

bool MotionPanelImpl::pickTracePoint(const std::string& ref) {
    if (study_.empty()) return false;
    tracePoint_->setText(QString::fromStdString(ref));
    return true;
}

void MotionPanelImpl::trace() {
    traceTable_->setRowCount(0);
    auto r = api_assembly::MotionApi(model_.session()).motionTrace(study_, tracePoint_->text().trimmed().toStdString(),
                                                                   traceRelative_->currentData().toString().toStdString());
    if (!r) {
        report_->addItem(app::errorText(r.error()));
        return;
    }
    for (const auto& p : *r) {
        const int i = traceTable_->rowCount();
        traceTable_->insertRow(i);
        traceTable_->setItem(i, 0, new QTableWidgetItem(QString::number(p.t, 'f', 3)));
        for (int c = 0; c < 3; ++c) traceTable_->setItem(i, c + 1, new QTableWidgetItem(QString::number(p.p[c], 'f', 4)));
    }
}

void MotionPanelImpl::saveTraceCsv() {
    if (traceTable_->rowCount() == 0) trace();
    const QString path = QFileDialog::getSaveFileName(this, T("ui.motion.saveCsv"), QString(), "CSV (*.csv)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        report_->addItem(app::errorText(Error("IO_WRITE").with("file", path.toStdString()).with("detail", std::string("open"))));
        return;
    }
    QTextStream out(&f);
    out << "t,x,y,z\n";
    for (int i = 0; i < traceTable_->rowCount(); ++i) {
        QStringList row;
        for (int c = 0; c < 4; ++c) row << traceTable_->item(i, c)->text();
        out << row.join(",") << "\n";
    }
}

void MotionPanelImpl::traceCurve() {
    auto r = api_assembly::MotionApi(model_.session()).traceToSketch(study_, tracePoint_->text().trimmed().toStdString(),
                                                                     traceRelative_->currentData().toString().toStdString());
    if (!r) report_->addItem(app::errorText(r.error()));
    else report_->addItem(text("ui.motion.curveMade", {{"id", QString::fromStdString(*r)}}));
}

void MotionPanelImpl::browseVideo() {
    const QString f = videoFormat_->currentData().toString();
    const QString p = f == "png" ? QFileDialog::getExistingDirectory(this, T("ui.motion.recordVideo"))
                                 : QFileDialog::getSaveFileName(this, T("ui.motion.recordVideo"), QString(), f == "mp4" ? "MP4 (*.mp4)" : "GIF (*.gif)");
    if (!p.isEmpty()) videoPath_->setText(p);
}

void MotionPanelImpl::recordVideo() {
    if (study_.empty() || !renderer_) return;
    if (videoPath_->text().trimmed().isEmpty()) browseVideo();
    if (videoPath_->text().trimmed().isEmpty()) return;
    if (!result_ || result_->frames.empty()) {
        if (dynamicsMode()) solveDynamics();
        else solve(false);
    }
    if (!result_ || result_->frames.empty()) return;
    QLineEdit* path = videoPath_;
    const QString fmt = videoFormat_->currentData().toString();
    QSize sz = videoSize_->currentData().toSize();
    if (sz == QSize(-1, -1)) sz = QSize(videoWidth_->value(), videoHeight_->value());
    const doc::MotionStudy* st = nullptr;
    const auto d = model_.doc();
    for (const auto& m : d->active().motions())
        if (m.id() == study_) st = &m;
    if (!st) return;
    const double fps = std::max(1, fps_->value());
    std::unique_ptr<video::VideoWriter> writer;
    cancel_ = false;
    cancelBtn_->setEnabled(true);
    progress_->setVisible(true);
    progress_->setValue(0);
    struct Done {
        MotionPanelImpl* p;
        ~Done() {
            p->cancelBtn_->setEnabled(false);
            p->progress_->setVisible(false);
        }
    } done{this};
    const size_t n = result_->frames.size();
    size_t written = 0;
    for (size_t k = 0; k < n; ++k) {
        progress_->setValue(int(k * 1000 / n));
        QApplication::processEvents();
        if (cancel_) break;
        const auto& f = result_->frames[k];
        const auto keys = regen::motionKeysAt(*st, f.t);
        QImage img = renderer_(f.placements, keys.camera, sz.isValid() ? sz.width() : 0, sz.isValid() ? sz.height() : 0);
        if (img.isNull()) {
            report_->addItem(T("ui.motion.noFrame"));
            return;
        }
        img = img.convertToFormat(QImage::Format_RGBA8888);
        video::Frame fr{img.width(), img.height(), std::vector<uint8_t>(size_t(img.width()) * img.height() * 4)};
        for (int y = 0; y < img.height(); ++y) std::memcpy(&fr.rgba[size_t(y) * img.width() * 4], img.constScanLine(y), size_t(img.width()) * 4);
        if (fmt == "png") {
            const QString file = QDir(path->text()).filePath(QString("frame_%1.png").arg(k + 1, 4, 10, QChar('0')));
            const std::string bytes = exchange::encodePng(fr.width, fr.height, fr.rgba);
            QFile out(file);
            if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(bytes.data(), qint64(bytes.size())) != qint64(bytes.size())) {
                report_->addItem(app::errorText(Error("IO_WRITE").with("file", file.toStdString()).with("detail", std::string("write"))));
                return;
            }
            ++written;
            continue;
        }
        if (!writer) {
            video::VideoOptions o;
            o.fps = fps;
            auto wr = video::openVideo(path->text().toStdString(), fmt == "gif" ? video::VideoFormat::Gif : video::VideoFormat::Mp4, fr.width, fr.height, o);
            if (!wr) {
                report_->addItem(app::errorText(wr.error()));
                return;
            }
            writer = std::move(*wr);
        }
        if (auto r = writer->add(fr); !r) {
            report_->addItem(app::errorText(r.error()));
            return;
        }
        ++written;
    }
    if (writer)
        if (auto r = writer->finish(); !r) {
            report_->addItem(app::errorText(r.error()));
            return;
        }
    report_->addItem(text("ui.motion.recorded", {{"file", path->text()}, {"frames", QString::number(written)}}));
    setFrame(frame_);
}

std::set<std::string> MotionPanelImpl::collidingAtFrame() const {
    std::set<std::string> out;
    if (!result_ || frame_ < 0 || frame_ >= int(result_->frames.size())) return out;
    const double t = result_->frames[size_t(frame_)].t, half = 0.5 / std::max(1, fps_->value());
    for (const auto& ev : result_->events)
        if (ev.kind == regen::MotionEvent::Kind::Collision && std::abs(ev.t - t) <= half + 1e-9) out.insert(ev.collision.pair.begin(), ev.collision.pair.end());
    return out;
}

MotionStudyPanel* createMotionStudyPanel(app::PanelModel& model, QWidget* parent) { return new MotionPanelImpl(model, parent); }

std::set<std::string> motionCollidingParts(const MotionStudyPanel& p) {
    const auto* m = dynamic_cast<const MotionPanelImpl*>(&p);
    return m ? m->collidingAtFrame() : std::set<std::string>();
}

}
