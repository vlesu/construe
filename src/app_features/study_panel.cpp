// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/study_panel.h"

#include "app_features/measure_panel_api.h"
#include "app_features/panel_model.h"
#include "app_view/view.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"

#include "api/core.h"
#include "api_analysis/analysis.h"
#include "doc/model.h"
#include "expr/quantity.h"
#include "regen/part_queries.h"
#include "regen/tables.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>
#include <cstdio>
#include <set>

namespace construe::app {

namespace {

const char* const QUANTITIES[] = {"vonMises", "displacement", "displacementX", "displacementY", "displacementZ",
                                  "principal1", "principal2", "principal3", "stressXX", "stressYY", "stressZZ",
                                  "stressXY", "stressYZ", "stressZX", "safety"};

bool isStress(const std::string& q) { return q != "safety" && q.rfind("displacement", 0) != 0; }

struct Unit {
    double factor;
    const char* key;
};
const Unit STRESS_UNITS[] = {{1e6, "ui.study.unit.Pa"}, {1e3, "ui.study.unit.kPa"}, {1, "ui.study.unit.MPa"}, {1e-3, "ui.study.unit.GPa"}};
const Unit FORCE_UNITS[] = {{1, "ui.study.unit.N"}, {1e-3, "ui.study.unit.kN"}};

QString sig(double v) {
    if (!std::isfinite(v)) return QStringLiteral("—");
    if (v == 0) return formatNumber(0);
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*g", STUDY_VALUE_DIGITS, v);
    const double r = std::strtod(buf, nullptr);
    const int dec = std::max(0, STUDY_VALUE_DIGITS - 1 - int(std::floor(std::log10(std::abs(r)))));
    QString t = QString::number(r, 'f', std::min(dec, 9));
    if (t.contains('.')) {
        while (t.endsWith('0')) t.chop(1);
        if (t.endsWith('.')) t.chop(1);
    }
    return formatNumber(0).contains(',') ? t.replace('.', ',') : t;
}

double norm3(const Json& v) {
    if (!v.is_array() || v.size() != 3) return 0;
    return std::sqrt(v[0].get<double>() * v[0].get<double>() + v[1].get<double>() * v[1].get<double>() + v[2].get<double>() * v[2].get<double>());
}

QString errorWithLink(const Error& e, const doc::Document* d) {
    QString t = errorText(e, d).toHtmlEscaped();
    if (e.code == "STUDY_NO_MATERIAL")
        if (const auto* part = e.stringParam("part"))
            t += QString(" <a href=\"part:%1\">%2</a>").arg(QString::fromStdString(*part).toHtmlEscaped(), txt("ui.study.assignMaterial"));
    return t;
}

Error errorOf(const Json& j) {
    Error e(j.value("code", std::string("INTERNAL")));
    if (j.contains("params") && j["params"].is_object())
        for (const auto& [k, v] : j["params"].items()) {
            if (v.is_string()) e.with(k, v.get<std::string>());
            else if (v.is_number()) e.with(k, v.get<double>());
            else if (v.is_array()) {
                std::vector<std::string> list;
                for (const auto& x : v)
                    if (x.is_string()) list.push_back(x.get<std::string>());
                e.with(k, list);
            }
        }
    return e;
}

const doc::Element* studyElement(const doc::Document& d, const std::string& id, Json* rec = nullptr) {
    for (const auto& el : d.elements())
        for (const auto& st : el.studies())
            if (st.value("id", std::string()) == id) {
                if (rec) *rec = st;
                return &el;
            }
    return nullptr;
}

std::string elementName(const doc::Document& d, const std::string& id) {
    for (const auto& el : d.elements())
        if (el.id() == id) return el.name();
    return {};
}

QLabel* hint(const QString& text, QWidget* parent) {
    auto* l = new QLabel(text, parent);
    l->setWordWrap(true);
    return l;
}

class StudyOverlay : public QWidget {
public:
    StudyOverlay(View* view, std::function<void(QPainter&)> paint) : QWidget(view), view_(view), paint_(std::move(paint)) {
        setObjectName("studyOverlay");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_TranslucentBackground);
        hide();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        paint_(p);
    }

private:
    View* view_;
    std::function<void(QPainter&)> paint_;
};

}

StudyPanelImpl::StudyPanelImpl(PanelModel& model, View* view) : QFrame(view), model_(model), view_(view) {
    setObjectName("studyPanel");
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    setFixedWidth(STUDY_PANEL_WIDTH_PX);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(6, 4, 4, 6);
    auto* head = new QHBoxLayout;
    title_ = new QLabel(this);
    title_->setObjectName("studyTitle");
    QFont f = title_->font();
    f.setBold(true);
    title_->setFont(f);
    head->addWidget(title_, 1);
    close_ = new QToolButton(this);
    close_->setObjectName("studyClose");
    close_->setText(QString::fromUtf8("✕"));
    close_->setToolTip(txt("ui.study.close"));
    close_->setAutoRaise(true);
    head->addWidget(close_);
    outer->addLayout(head);
    connect(close_, &QToolButton::clicked, this, [this] { close(); });

    tabs_ = new QTabWidget(this);
    tabs_->setObjectName("studyTabs");
    outer->addWidget(tabs_, 1);

    auto* defScroll = new QScrollArea;
    defScroll->setWidgetResizable(true);
    defScroll->setFrameShape(QFrame::NoFrame);
    auto* def = new QWidget;
    auto* dl = new QVBoxLayout(def);
    dl->setContentsMargins(2, 2, 2, 2);
    auto* matBox = new QGroupBox(txt("ui.study.materials"), def);
    auto* ml = new QVBoxLayout(matBox);
    materials_ = new QLabel(matBox);
    materials_->setObjectName("studyMaterials");
    materials_->setWordWrap(true);
    materials_->setTextFormat(Qt::RichText);
    ml->addWidget(materials_);
    dl->addWidget(matBox);
    auto onLink = [this](const QString& link) {
        if (link.startsWith("material:")) emit materialRequested(link.mid(9));
        if (link.startsWith("part:")) {
            const std::string name = link.mid(5).toStdString();
            const auto d = model_.doc();
            for (const auto& e : d->elements())
                if (e.name() == name) return emit materialRequested(QString::fromStdString(e.id()));
            for (const auto& e : d->elements())
                for (const auto& in : e.instances())
                    if (in.name() == name || in.id() == name) return emit materialRequested(QString::fromStdString(in.refElement()));
        }
    };
    connect(materials_, &QLabel::linkActivated, this, onLink);

    auto* meshBox = new QGroupBox(txt("ui.study.mesh"), def);
    auto* mf = new QFormLayout(meshBox);
    meshSize_ = new QComboBox(meshBox);
    meshSize_->setObjectName("studyMeshSize");
    meshSize_->addItem(txt("ui.study.meshCoarse"), "coarse");
    meshSize_->addItem(txt("ui.study.meshMedium"), "medium");
    meshSize_->addItem(txt("ui.study.meshFine"), "fine");
    meshSize_->addItem(txt("ui.study.meshLength"), "length");
    mf->addRow(txt("ui.study.meshSize"), meshSize_);
    meshLength_ = new QLineEdit(meshBox);
    meshLength_->setObjectName("studyMeshLength");
    mf->addRow(txt("ui.study.meshLength"), meshLength_);
    meshInfo_ = hint({}, meshBox);
    meshInfo_->setObjectName("studyMeshInfo");
    mf->addRow(meshInfo_);
    dl->addWidget(meshBox);
    auto applyMesh = [this] {
        const QString k = meshSize_->currentData().toString();
        meshLength_->setEnabled(k == "length");
        const std::string size = k == "length" ? meshLength_->text().trimmed().toStdString() : k.toStdString();
        if (size.empty()) return;
        Json mesh = record().value("mesh", Json::object());
        if (mesh.value("size", std::string()) == size) return;
        mesh["size"] = size;
        update({{"mesh", mesh}});
    };
    connect(meshSize_, &QComboBox::activated, this, applyMesh);
    connect(meshLength_, &QLineEdit::editingFinished, this, applyMesh);

    auto* fixBox = new QGroupBox(txt("ui.study.fixtures"), def);
    auto* fl = new QVBoxLayout(fixBox);
    fl->addWidget(hint(txt("ui.study.facesHint"), fixBox));
    auto* fb = new QHBoxLayout;
    for (const auto& [kind, key] : {std::pair<const char*, const char*>{"fixed", "ui.study.fixed"}, {"slider", "ui.study.slider"}, {"pin", "ui.study.pin"}}) {
        auto* b = new QPushButton(txt(key), fixBox);
        b->setObjectName(QString("studyAdd_") + kind);
        fb->addWidget(b);
        const std::string k = kind;
        connect(b, &QPushButton::clicked, this, [this, k] { addFixture(k); });
    }
    fl->addLayout(fb);
    pinAxial_ = new QCheckBox(txt("ui.study.pinAxial"), fixBox);
    pinAxial_->setObjectName("studyPinAxial");
    pinRotation_ = new QCheckBox(txt("ui.study.pinRotation"), fixBox);
    pinRotation_->setObjectName("studyPinRotation");
    fl->addWidget(pinAxial_);
    fl->addWidget(pinRotation_);
    fixtures_ = new QListWidget(fixBox);
    fixtures_->setObjectName("studyFixtureList");
    fixtures_->setMaximumHeight(90);
    fl->addWidget(fixtures_);
    auto* rmFix = new QPushButton(txt("ui.study.remove"), fixBox);
    rmFix->setObjectName("studyRemoveFixture");
    fl->addWidget(rmFix, 0, Qt::AlignRight);
    connect(rmFix, &QPushButton::clicked, this, [this] {
        const int row = fixtures_->currentRow();
        Json list = record().value("fixtures", Json::array());
        if (row < 0 || row >= int(list.size())) return;
        list.erase(list.begin() + row);
        update({{"fixtures", list}});
    });
    dl->addWidget(fixBox);

    auto* loadBox = new QGroupBox(txt("ui.study.loads"), def);
    auto* lf = new QFormLayout(loadBox);
    loadKind_ = new QComboBox(loadBox);
    loadKind_->setObjectName("studyLoadKind");
    for (const auto& [kind, key] : {std::pair<const char*, const char*>{"force", "ui.study.force"}, {"pressure", "ui.study.pressure"},
                                    {"torque", "ui.study.torque"}, {"gravity", "ui.study.gravity"}, {"remote", "ui.study.remote"}})
        loadKind_->addItem(txt(key), kind);
    lf->addRow(txt("ui.study.loadKind"), loadKind_);
    loadValue_ = new QLineEdit("500 N", loadBox);
    loadValue_->setObjectName("studyLoadValue");
    lf->addRow(txt("ui.study.loadValue"), loadValue_);
    loadDir_ = new QComboBox(loadBox);
    loadDir_->setObjectName("studyLoadDir");
    loadDir_->addItem(txt("ui.study.dirNormal"), "normal");
    loadDir_->addItem("X", "x");
    loadDir_->addItem("Y", "y");
    loadDir_->addItem("Z", "z");
    lf->addRow(txt("ui.study.loadDir"), loadDir_);
    loadReverse_ = new QCheckBox(txt("ui.study.reverse"), loadBox);
    loadReverse_->setObjectName("studyLoadReverse");
    lf->addRow(loadReverse_);
    loadPoint_ = new QLineEdit(loadBox);
    loadPoint_->setObjectName("studyLoadPoint");
    loadPoint_->setPlaceholderText("x; y; z");
    lf->addRow(txt("ui.study.loadPoint"), loadPoint_);
    auto kindChanged = [this] {
        const QString k = loadKind_->currentData().toString();
        loadDir_->setEnabled(k == "force" || k == "remote");
        loadPoint_->setEnabled(k == "remote");
        const char* dflt = k == "pressure" ? "1 MPa" : k == "torque" ? "10 N*m" : k == "gravity" ? "1" : "500 N";
        loadValue_->setText(dflt);
    };
    connect(loadKind_, &QComboBox::activated, this, kindChanged);
    loadPoint_->setEnabled(false);
    auto* addLoadB = new QPushButton(txt("ui.study.addLoad"), loadBox);
    addLoadB->setObjectName("studyAddLoad");
    lf->addRow(addLoadB);
    connect(addLoadB, &QPushButton::clicked, this, [this] { addLoad(); });
    loads_ = new QListWidget(loadBox);
    loads_->setObjectName("studyLoadList");
    loads_->setMaximumHeight(90);
    lf->addRow(loads_);
    auto* rmLoad = new QPushButton(txt("ui.study.remove"), loadBox);
    rmLoad->setObjectName("studyRemoveLoad");
    lf->addRow(rmLoad);
    connect(rmLoad, &QPushButton::clicked, this, [this] {
        const int row = loads_->currentRow();
        Json list = record().value("loads", Json::array());
        if (row < 0 || row >= int(list.size())) return;
        list.erase(list.begin() + row);
        update({{"loads", list}});
    });
    dl->addWidget(loadBox);

    auto* conBox = new QGroupBox(txt("ui.study.contacts"), def);
    auto* cl = new QVBoxLayout(conBox);
    auto* findCon = new QPushButton(txt("ui.study.findContacts"), conBox);
    findCon->setObjectName("studyFindContacts");
    cl->addWidget(findCon);
    contacts_ = new QListWidget(conBox);
    contacts_->setObjectName("studyContactList");
    contacts_->setMaximumHeight(90);
    cl->addWidget(contacts_);
    dl->addWidget(conBox);
    connect(findCon, &QPushButton::clicked, this, [this] {
        contacts_->clear();
        auto c = api_analysis::of(model_.session()).studyContacts(id_);
        if (!c) return showError(errorWithLink(c.error(), model_.doc().get()));
        for (const auto& p : *c) {
            const std::string a = p.value("a", std::string()), b = p.value("b", std::string());
            auto* it = new QListWidgetItem(text("ui.study.contactRow", {{"a", QString::fromStdString(a)}, {"b", QString::fromStdString(b)},
                                                                         {"area", sig(p.value("area", 0.0))}}),
                                           contacts_);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(p.value("excluded", false) ? Qt::Unchecked : Qt::Checked);
            it->setData(Qt::UserRole, QString::fromStdString(a));
            it->setData(Qt::UserRole + 1, QString::fromStdString(b));
        }
        if (contacts_->count() == 0) new QListWidgetItem(txt("ui.study.noContacts"), contacts_);
    });
    connect(contacts_, &QListWidget::itemChanged, this, [this](QListWidgetItem* it) {
        if (!(it->flags() & Qt::ItemIsUserCheckable)) return;
        const std::string a = it->data(Qt::UserRole).toString().toStdString(), b = it->data(Qt::UserRole + 1).toString().toStdString();
        Json con = record().value("contacts", Json::object());
        Json ex = Json::array();
        for (const auto& pr : con.value("exclude", Json::array()))
            if (!(pr.size() == 2 && ((pr[0] == a && pr[1] == b) || (pr[0] == b && pr[1] == a)))) ex.push_back(pr);
        if (it->checkState() == Qt::Unchecked) ex.push_back({a, b});
        if (ex.empty()) con.erase("exclude");
        else con["exclude"] = ex;
        update({{"contacts", con.empty() ? Json(nullptr) : con}});
    });

    auto* runRow = new QHBoxLayout;
    run_ = new QPushButton(txt("ui.study.run"), def);
    run_->setObjectName("studyRun");
    cancel_ = new QPushButton(txt("ui.study.cancel"), def);
    cancel_->setObjectName("studyCancel");
    runRow->addWidget(run_);
    runRow->addWidget(cancel_);
    dl->addLayout(runRow);
    progress_ = new QProgressBar(def);
    progress_->setObjectName("studyProgress");
    progress_->setRange(0, 100);
    dl->addWidget(progress_);
    state_ = hint({}, def);
    state_->setObjectName("studyStateText");
    dl->addWidget(state_);
    error_ = hint({}, def);
    error_->setObjectName("studyError");
    error_->setTextFormat(Qt::RichText);
    error_->setStyleSheet(QString("color: %1").arg(COLOR_ERROR_TEXT.color.name()));
    connect(error_, &QLabel::linkActivated, this, onLink);
    dl->addWidget(error_);
    dl->addStretch(1);
    defScroll->setWidget(def);
    tabs_->addTab(defScroll, txt("ui.study.definition"));
    connect(run_, &QPushButton::clicked, this, [this] {
        error_->clear();
        if (auto r = api_analysis::of(model_.session()).runStudy(id_); !r) return showError(errorWithLink(r.error(), model_.doc().get()));
        refreshState();
        poll_.start();
        emit stateChanged();
    });
    connect(cancel_, &QPushButton::clicked, this, [this] {
        (void)api_analysis::of(model_.session()).cancelStudy(id_);
        api_analysis::of(model_.session()).waitStudies(5000);
        refreshState();
    });

    auto* resScroll = new QScrollArea;
    resScroll->setWidgetResizable(true);
    resScroll->setFrameShape(QFrame::NoFrame);
    auto* res = new QWidget;
    auto* rl = new QFormLayout(res);
    quantity_ = new QComboBox(res);
    quantity_->setObjectName("studyQuantity");
    for (const char* q : QUANTITIES) quantity_->addItem(txt((std::string("ui.study.q.") + q).c_str()), q);
    rl->addRow(txt("ui.study.quantity"), quantity_);
    stressUnit_ = new QComboBox(res);
    stressUnit_->setObjectName("studyStressUnit");
    for (const auto& u : STRESS_UNITS) stressUnit_->addItem(txt(u.key));
    stressUnit_->setCurrentIndex(2);
    rl->addRow(txt("ui.study.stressUnit"), stressUnit_);
    forceUnit_ = new QComboBox(res);
    forceUnit_->setObjectName("studyForceUnit");
    for (const auto& u : FORCE_UNITS) forceUnit_->addItem(txt(u.key));
    rl->addRow(txt("ui.study.forceUnit"), forceUnit_);
    bands_ = new QCheckBox(txt("ui.study.bands"), res);
    bands_->setObjectName("studyBands");
    rl->addRow(bands_);
    min_ = new QLineEdit(res);
    min_->setObjectName("studyMin");
    min_->setPlaceholderText(txt("ui.study.auto"));
    max_ = new QLineEdit(res);
    max_->setObjectName("studyMax");
    max_->setPlaceholderText(txt("ui.study.auto"));
    rl->addRow(txt("ui.study.min"), min_);
    rl->addRow(txt("ui.study.max"), max_);
    deform_ = new QComboBox(res);
    deform_->setObjectName("studyDeform");
    deform_->addItem(txt("ui.study.deformAuto"), "auto");
    deform_->addItem(txt("ui.study.deformNone"), "none");
    deform_->addItem(QStringLiteral("1:1"), "true");
    deform_->addItem(txt("ui.study.deformManual"), "manual");
    rl->addRow(txt("ui.study.deform"), deform_);
    deformScale_ = new QLineEdit("10", res);
    deformScale_->setObjectName("studyDeformScale");
    deformScale_->setEnabled(false);
    rl->addRow(txt("ui.study.deformScale"), deformScale_);
    showMesh_ = new QCheckBox(txt("ui.study.showMesh"), res);
    showMesh_->setObjectName("studyShowMesh");
    rl->addRow(showMesh_);
    outline_ = new QCheckBox(txt("ui.study.outline"), res);
    outline_->setObjectName("studyOutline");
    outline_->setChecked(true);
    rl->addRow(outline_);
    section_ = new QCheckBox(txt("ui.study.section"), res);
    section_->setObjectName("studySection");
    rl->addRow(section_);
    sectionAxis_ = new QComboBox(res);
    sectionAxis_->setObjectName("studySectionAxis");
    sectionAxis_->addItems({"X", "Y", "Z"});
    rl->addRow(txt("ui.study.sectionAxis"), sectionAxis_);
    sectionOffset_ = new QLineEdit("0", res);
    sectionOffset_->setObjectName("studySectionOffset");
    rl->addRow(txt("ui.study.sectionOffset"), sectionOffset_);
    rl->addRow(hint(txt("ui.study.probeHint"), res));
    probes_ = new QListWidget(res);
    probes_->setObjectName("studyProbeList");
    probes_->setMaximumHeight(90);
    rl->addRow(probes_);
    auto* probeRow = new QHBoxLayout;
    auto* copyProbes = new QPushButton(txt("ui.study.copyProbes"), res);
    copyProbes->setObjectName("studyCopyProbes");
    auto* clearProbes = new QPushButton(txt("ui.study.clearProbes"), res);
    clearProbes->setObjectName("studyClearProbes");
    probeRow->addWidget(copyProbes);
    probeRow->addWidget(clearProbes);
    rl->addRow(probeRow);
    connect(copyProbes, &QPushButton::clicked, this, [this] {
        QStringList lines;
        for (int i = 0; i < probes_->count(); ++i) lines << probes_->item(i)->text();
        QApplication::clipboard()->setText(lines.join('\n'));
    });
    connect(clearProbes, &QPushButton::clicked, this, [this] {
        probePoints_.clear();
        probes_->clear();
        overlay_->update();
    });
    summary_ = hint({}, res);
    summary_->setObjectName("studySummary");
    summary_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rl->addRow(summary_);
    report_ = new QTableWidget(0, 3, res);
    report_->setObjectName("studyReport");
    report_->horizontalHeader()->setVisible(false);
    report_->verticalHeader()->setVisible(false);
    report_->horizontalHeader()->setStretchLastSection(true);
    report_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    report_->setMinimumHeight(160);
    rl->addRow(report_);
    auto* conv = new QPushButton(txt("ui.study.convergence"), res);
    conv->setObjectName("studyConvergence");
    rl->addRow(conv);
    connect(conv, &QPushButton::clicked, this, [this] {
        if (auto r = api_analysis::of(model_.session()).studyConvergence(id_, probePoints_); !r)
            return showError(errorWithLink(r.error(), model_.doc().get()));
        tabs_->setCurrentIndex(0);
        refreshState();
        poll_.start();
        emit stateChanged();
    });
    auto* saveRow = new QHBoxLayout;
    auto* csv = new QPushButton(txt("ui.study.saveCsv"), res);
    csv->setObjectName("studySaveCsv");
    auto* img = new QPushButton(txt("ui.study.saveImage"), res);
    img->setObjectName("studySaveImage");
    saveRow->addWidget(csv);
    saveRow->addWidget(img);
    rl->addRow(saveRow);
    connect(csv, &QPushButton::clicked, this, [this] { saveCsv(); });
    connect(img, &QPushButton::clicked, this, [this] { saveImage(); });
    resultError_ = hint({}, res);
    resultError_->setObjectName("studyResultError");
    resultError_->setStyleSheet(QString("color: %1").arg(COLOR_ERROR_TEXT.color.name()));
    rl->addRow(resultError_);
    auto* disclaimer = hint(txt("ui.study.disclaimer"), res);
    disclaimer->setObjectName("studyDisclaimer");
    rl->addRow(disclaimer);
    resScroll->setWidget(res);
    tabs_->addTab(resScroll, txt("ui.study.results"));

    auto remap = [this] { rebuildMap(); };
    connect(quantity_, &QComboBox::activated, this, [this] {
        min_->clear(), max_->clear();
        rebuildMap();
    });
    connect(stressUnit_, &QComboBox::activated, this, remap);
    connect(forceUnit_, &QComboBox::activated, this, [this] { refreshResults(); });
    connect(bands_, &QCheckBox::toggled, this, remap);
    connect(min_, &QLineEdit::editingFinished, this, remap);
    connect(max_, &QLineEdit::editingFinished, this, remap);
    connect(deform_, &QComboBox::activated, this, [this] {
        deformScale_->setEnabled(deform_->currentData().toString() == "manual");
        rebuildMap();
    });
    connect(deformScale_, &QLineEdit::editingFinished, this, remap);
    connect(showMesh_, &QCheckBox::toggled, this, remap);
    connect(outline_, &QCheckBox::toggled, this, remap);
    connect(section_, &QCheckBox::toggled, this, remap);
    connect(sectionAxis_, &QComboBox::activated, this, remap);
    connect(sectionOffset_, &QLineEdit::editingFinished, this, remap);
    connect(tabs_, &QTabWidget::currentChanged, this, [this](int i) {
        if (i == 1) refreshResults();
        else if (!bodies_.empty()) {
            bodies_.clear(), scene_.reset();
            emit sceneChanged();
        }
        overlay_->update();
    });

    overlay_ = new StudyOverlay(view_, [this](QPainter& p) { paintOverlay(p); });
    connect(view_, &View::cameraChanged, overlay_, [this] {
        overlay_->setGeometry(view_->rect());
        overlay_->update();
    });
    connect(view_, &View::bodiesSet, this, [this] {
        if (!isVisible()) return;
        if (bodies_.empty()) defMarks_ = studyMarks(view_->bodies(), record());
        overlay_->setGeometry(view_->rect());
        overlay_->update();
    });
    connect(view_, &View::clicked, this, [this](const QPoint& at, Qt::MouseButton b) {
        if (isVisible() && b == Qt::LeftButton && tabs_->currentIndex() == 1 && scene_) probeAt(at);
    });
    model_.onRegenerated(this, [this] {
        if (!isVisible()) return;
        if (record().is_null()) return close();
        refreshDefinition();
        refreshState();
    });
    poll_.setInterval(STUDY_POLL_MS);
    connect(&poll_, &QTimer::timeout, this, [this] { refreshState(); });
    hide();
}

void StudyPanelImpl::open(const std::string& id, bool results) {
    id_ = id;
    probePoints_.clear();
    probes_->clear();
    error_->clear();
    contacts_->clear();
    move(STUDY_PANEL_MARGIN_PX, STUDY_PANEL_MARGIN_PX);
    setFixedHeight(std::max(200, view_->height() - 2 * STUDY_PANEL_MARGIN_PX));
    show();
    raise();
    overlay_->setGeometry(view_->rect());
    overlay_->show();
    overlay_->raise();
    raise();
    defMarks_ = studyMarks(view_->bodies(), record());
    refreshDefinition();
    refreshState();
    if (results && tabs_->currentIndex() == 1) refreshResults();
    tabs_->setCurrentIndex(results ? 1 : 0);
}

void StudyPanelImpl::close() {
    poll_.stop();
    hide();
}

void StudyPanelImpl::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape) close();
    e->accept();
}

void StudyPanelImpl::hideEvent(QHideEvent* e) {
    QFrame::hideEvent(e);
    overlay_->hide();
    poll_.stop();
    if (!bodies_.empty()) {
        bodies_.clear(), scene_.reset();
        emit sceneChanged();
    }
}

Json StudyPanelImpl::record() const {
    Json rec;
    if (!studyElement(*model_.doc(), id_, &rec)) return nullptr;
    return rec;
}

bool StudyPanelImpl::update(const Json& patch) {
    error_->clear();
    if (auto r = api_analysis::of(model_.session()).updateStudy(id_, patch); !r) {
        showError(errorWithLink(r.error(), model_.doc().get()));
        return false;
    }
    return true;
}

void StudyPanelImpl::showError(const QString& text) {
    error_->setText(text);
    resultError_->setText(QString(text).remove(QRegularExpression("<[^>]*>")));
}

std::vector<std::string> StudyPanelImpl::selectedFaces() const {
    std::vector<std::string> out;
    const auto d = model_.doc();
    const auto* el = studyElement(*d, id_);
    for (const auto& t : view_->selectionOrder())
        if (t.kind == PickTarget::Kind::Face)
            if (auto r = measureRefOf(t, el && el->isAssembly())) out.push_back(*r);
    return out;
}

void StudyPanelImpl::addFixture(const std::string& kind) {
    const auto faces = selectedFaces();
    if (faces.empty()) return showError(txt("ui.study.selectFaces"));
    Json fx = {{"kind", kind}, {"refs", faces}};
    if (kind == "pin") {
        if (pinAxial_->isChecked()) fx["axial"] = true;
        if (pinRotation_->isChecked()) fx["rotation"] = true;
    }
    Json list = record().value("fixtures", Json::array());
    list.push_back(fx);
    if (update({{"fixtures", list}})) view_->setSelection({});
}

void StudyPanelImpl::addLoad() {
    const std::string kind = loadKind_->currentData().toString().toStdString();
    const auto faces = selectedFaces();
    if (kind != "gravity" && faces.empty()) return showError(txt("ui.study.selectFaces"));
    Json ld = {{"kind", kind}, {"value", loadValue_->text().trimmed().toStdString()}};
    if (kind != "gravity") ld["refs"] = faces;
    const std::string dir = loadDir_->currentData().toString().toStdString();
    if ((kind == "force" || kind == "remote") && dir != "normal")
        ld["dir"] = {{"kind", "vector"}, {"vector", {dir == "x" ? "1" : "0", dir == "y" ? "1" : "0", dir == "z" ? "1" : "0"}}};
    else if (kind == "force") ld["dir"] = {{"kind", "normal"}};
    if (loadReverse_->isChecked() && ld.contains("dir")) ld["dir"]["reverse"] = true;
    if (kind == "remote") {
        const QStringList xyz = loadPoint_->text().split(';');
        if (xyz.size() != 3) return showError(txt("ui.study.pointFormat"));
        ld["point"] = {{"xyz", {xyz[0].trimmed().toStdString(), xyz[1].trimmed().toStdString(), xyz[2].trimmed().toStdString()}}};
    }
    Json list = record().value("loads", Json::array());
    list.push_back(ld);
    if (update({{"loads", list}})) view_->setSelection({});
}

void StudyPanelImpl::refreshDefinition() {
    const auto d = model_.doc();
    Json rec;
    const auto* el = studyElement(*d, id_, &rec);
    if (!el) return;
    title_->setText(QString::fromStdString(rec.value("name", std::string())));
    std::vector<const doc::Element*> parts;
    if (el->isAssembly()) {
        std::set<std::string> seen;
        for (const auto& in : el->instances())
            if (in.refFile().empty() && seen.insert(in.refElement()).second)
                for (const auto& e : d->elements())
                    if (e.id() == in.refElement() && !e.isAssembly()) parts.push_back(&e);
    } else {
        parts.push_back(el);
    }
    QStringList rows;
    for (const auto* p : parts) {
        const QString name = QString::fromStdString(p->name()).toHtmlEscaped();
        const QString id = QString::fromStdString(p->id()).toHtmlEscaped();
        if (p->material() && p->material()->contains("youngModulus")) {
            QString row = text("ui.study.materialRow", {{"part", name}, {"material", QString::fromStdString(p->material()->value("name", std::string())).toHtmlEscaped()}});
            row += QString(" <a href=\"material:%1\">%2</a>").arg(id, txt("ui.study.changeMaterial"));
            if (!p->material()->contains("yieldStrength") || !(*p->material())["yieldStrength"].is_number())
                row += "<br>" + text("ui.study.noYield", {{"material", QString::fromStdString(p->material()->value("name", std::string())).toHtmlEscaped()}});
            if (auto a = regen::materialStrengthAnalog(*p->material())) row += "<br>" + text("ui.study.approximate", {{"analog", QString::fromStdString(*a).toHtmlEscaped()}});
            rows << row;
        } else {
            rows << text("ui.study.noMaterialRow", {{"part", name}}) + QString(" <a href=\"material:%1\">%2</a>").arg(id, txt("ui.study.assignMaterial"));
        }
    }
    materials_->setText(rows.join("<br>"));
    const std::string size = rec.value("mesh", Json::object()).value("size", std::string("medium"));
    const int mi = meshSize_->findData(QString::fromStdString(size));
    meshSize_->setCurrentIndex(mi >= 0 ? mi : 3);
    meshLength_->setEnabled(mi < 0);
    if (mi < 0) meshLength_->setText(QString::fromStdString(size));
    auto refsText = [](const Json& r) {
        QStringList names;
        for (const auto& x : r) names << topologyDisplay(x.get<std::string>());
        return QString::number(r.size()) + " × " + (names.isEmpty() ? QString() : names.first());
    };
    fixtures_->clear();
    for (const auto& f : rec.value("fixtures", Json::array()))
        fixtures_->addItem(QString("%1 — %2").arg(txt(("ui.study." + f.value("kind", std::string())).c_str()), refsText(f.value("refs", Json::array()))));
    loads_->clear();
    for (const auto& l : rec.value("loads", Json::array()))
        loads_->addItem(QString("%1 %2 — %3").arg(txt(("ui.study." + l.value("kind", std::string())).c_str()),
                                                  QString::fromStdString(l.value("value", std::string())), refsText(l.value("refs", Json::array()))));
    if (bodies_.empty()) defMarks_ = studyMarks(view_->bodies(), rec);
    overlay_->update();
}

void StudyPanelImpl::refreshState() {
    auto st = api_analysis::of(model_.session()).studyState(id_);
    if (!st) return;
    const std::string s = (*st)["state"].get<std::string>();
    const bool running = s == "running";
    run_->setEnabled(!running);
    cancel_->setEnabled(running);
    progress_->setVisible(running);
    QString t;
    if (running) {
        const std::string stage = st->value("stage", std::string("prepare"));
        progress_->setValue(int(std::lround(100 * st->value("progress", 0.0))));
        t = text("ui.study.running", {{"stage", txt(("ui.study.stage." + stage).c_str())}});
    } else {
        poll_.stop();
        t = txt(("ui.study.state." + s).c_str());
        if (s == "error" && st->contains("error")) showError(errorWithLink(errorOf((*st)["error"]), model_.doc().get()));
    }
    state_->setText(t);
    if (s != lastState_) {
        const bool finished = lastState_ == "running" && (s == "ready" || s == "outdated");
        lastState_ = s;
        emit stateChanged();
        if (finished) {
            tabs_->setCurrentIndex(1);
            refreshResults();
        } else if (tabs_->currentIndex() == 1) {
            refreshResults();
        }
    }
}

double StudyPanelImpl::shownFactor() const {
    const std::string q = quantity_->currentData().toString().toStdString();
    if (q == "safety") return 1;
    if (isStress(q)) return STRESS_UNITS[std::clamp(stressUnit_->currentIndex(), 0, 3)].factor;
    return 1.0 / expr::lengthFactor(regen::documentUnits(*model_.doc()).length);
}

QString StudyPanelImpl::shownUnit() const {
    const std::string q = quantity_->currentData().toString().toStdString();
    if (q == "safety") return {};
    if (isStress(q)) return txt(STRESS_UNITS[std::clamp(stressUnit_->currentIndex(), 0, 3)].key);
    return txt((std::string("ui.study.unit.") + expr::lengthUnitName(regen::documentUnits(*model_.doc()).length)).c_str());
}

QString StudyPanelImpl::valueText(double v) const {
    const QString u = shownUnit();
    return u.isEmpty() ? sig(v * shownFactor()) : sig(v * shownFactor()) + " " + u;
}

void StudyPanelImpl::rebuildMap() {
    if (tabs_->currentIndex() != 1) return;
    resultError_->clear();
    ResultViewOptions o;
    o.quantity = quantity_->currentData().toString().toStdString();
    o.bands = bands_->isChecked();
    o.mesh = showMesh_->isChecked();
    o.outline = outline_->isChecked();
    o.reversed = o.quantity == "safety";
    auto read = [](const QLineEdit* e) -> std::optional<double> {
        bool ok = false;
        const double v = e->text().trimmed().replace(',', '.').toDouble(&ok);
        return ok ? std::optional<double>(v) : std::nullopt;
    };
    const double f = shownFactor();
    if (auto v = read(min_)) o.min = *v / f;
    if (auto v = read(max_)) o.max = *v / f;
    if (o.quantity == "safety" && !o.min && !o.max) {
        o.min = 0;
        if (auto r = api_analysis::of(model_.session()).studyResult(id_)) o.max = 2 * (*r)["summary"].value("requiredSafety", 1.0);
    }
    const QString dk = deform_->currentData().toString();
    if (dk == "none") o.deform = 0;
    else if (dk == "true") o.deform = 1;
    else if (dk == "manual") o.deform = read(deformScale_).value_or(1);
    if (section_->isChecked()) {
        const int ax = sectionAxis_->currentIndex();
        const double off = read(sectionOffset_).value_or(0) * expr::lengthFactor(regen::documentUnits(*model_.doc()).length);
        Json origin = {0.0, 0.0, 0.0}, normal = {0.0, 0.0, 0.0};
        origin[size_t(ax)] = off;
        normal[size_t(ax)] = 1.0;
        o.section = Json{{"origin", origin}, {"normal", normal}};
    }
    auto sc = buildResultScene(model_.session(), id_, o);
    if (!sc) {
        bodies_.clear(), scene_.reset();
        resultError_->setText(errorText(sc.error(), model_.doc().get()));
    } else {
        scene_ = std::move(*sc);
        bodies_ = scene_->bodies;
    }
    emit sceneChanged();
    overlay_->update();
}

void StudyPanelImpl::refreshResults() {
    auto an = api_analysis::of(model_.session());
    auto r = an.studyResult(id_);
    report_->setRowCount(0);
    if (!r) {
        summary_->setText(txt("ui.study.noResult"));
        bodies_.clear(), scene_.reset();
        emit sceneChanged();
        overlay_->update();
        return;
    }
    const Json& sm = (*r)["summary"];
    const auto units = regen::documentUnits(*model_.doc());
    const double lf = 1.0 / expr::lengthFactor(units.length);
    const QString lu = txt((std::string("ui.study.unit.") + expr::lengthUnitName(units.length)).c_str());
    const auto& fu = FORCE_UNITS[std::clamp(forceUnit_->currentIndex(), 0, 1)];
    const auto& su = STRESS_UNITS[std::clamp(stressUnit_->currentIndex(), 0, 3)];
    QStringList lines;
    if ((*r).value("outdated", false)) lines << "<b>" + QString(txt("ui.study.state.outdated")).toHtmlEscaped() + "</b>";
    if (sm["maxVonMises"].is_object())
        lines << text("ui.study.sumStress", {{"value", sig(sm["maxVonMises"]["value"].get<double>() * su.factor) + " " + txt(su.key)},
                                             {"part", QString::fromStdString(sm["maxVonMises"].value("part", std::string()))}});
    if (sm["maxDisplacement"].is_object())
        lines << text("ui.study.sumDisplacement", {{"value", sig(sm["maxDisplacement"]["value"].get<double>() * lf) + " " + lu},
                                                   {"part", QString::fromStdString(sm["maxDisplacement"].value("part", std::string()))}});
    if (sm["minSafety"].is_object())
        lines << text("ui.study.sumSafety", {{"value", sig(sm["minSafety"]["value"].get<double>())},
                                             {"part", QString::fromStdString(sm["minSafety"].value("part", std::string()))}});
    lines << text("ui.study.sumReactions", {{"reactions", sig(norm3(sm["reactionSum"]) * fu.factor) + " " + txt(fu.key)},
                                            {"loads", sig(norm3(sm["loadSum"]) * fu.factor) + " " + txt(fu.key)}});
    lines << text("ui.study.sumMass", {{"value", sig(sm.value("mass", 0.0))}});
    lines << text("ui.study.sumMesh", {{"nodes", QString::number(sm.value("nodes", 0))}, {"elements", QString::number(sm.value("elements", 0))},
                                       {"seconds", sig(sm.value("seconds", 0.0))}});
    for (const auto& w : (*r)["warnings"]) {
        Error e(w.value("code", std::string()));
        if (w.contains("part")) e.with("part", w["part"].get<std::string>());
        if (w.contains("analog")) e.with("analog", w["analog"].get<std::string>());
        if (w.contains("value") && w["value"].is_number()) e.with("value", w["value"].get<double>());
        lines << errorText(e, model_.doc().get()).toHtmlEscaped();
    }
    for (const auto& x : (*r)["reactions"])
        lines << text("ui.study.reactionRow", {{"fixture", QString::fromStdString(x.value("id", std::string()))},
                                               {"force", sig(norm3(x["force"]) * fu.factor) + " " + txt(fu.key)}});
    summary_->setText(lines.join("<br>"));
    for (const auto& row : (*r)["report"]) {
        const int n = report_->rowCount();
        report_->insertRow(n);
        for (int c = 0; c < 3 && c < int(row.size()); ++c)
            report_->setItem(n, c, new QTableWidgetItem(QString::fromStdString(row[size_t(c)].is_string() ? row[size_t(c)].get<std::string>() : row[size_t(c)].dump())));
    }
    bool yield = false;
    const auto d = model_.doc();
    if (const auto* el = studyElement(*d, id_)) {
        auto has = [](const doc::Element& e) { return e.material() && e.material()->contains("yieldStrength") && (*e.material())["yieldStrength"].is_number(); };
        if (el->isAssembly()) {
            for (const auto& in : el->instances())
                for (const auto& e : d->elements())
                    if (e.id() == in.refElement() && has(e)) yield = true;
        } else {
            yield = has(*el);
        }
    }
    if (auto* m = qobject_cast<QStandardItemModel*>(quantity_->model()))
        if (auto* it = m->item(quantity_->count() - 1)) it->setEnabled(yield);
    if (!yield && quantity_->currentData().toString() == "safety") quantity_->setCurrentIndex(0);
    rebuildMap();
}

void StudyPanelImpl::probeAt(const QPoint& at) {
    const auto pt = resultPointAt(*scene_, view_->camera(), QPointF(at));
    if (!pt) return;
    auto v = api_analysis::of(model_.session()).studyProbe(id_, *pt);
    if (!v) return showError(errorText(v.error(), model_.doc().get()));
    probePoints_.push_back(*pt);
    const std::string q = quantity_->currentData().toString().toStdString();
    const double val = (*v)["values"][q].is_number() ? (*v)["values"][q].get<double>() : std::nan("");
    const double lf = 1.0 / expr::lengthFactor(regen::documentUnits(*model_.doc()).length);
    probes_->addItem(text("ui.study.probeRow", {{"n", QString::number(probePoints_.size())},
                                                {"x", sig(pt->x() * lf)}, {"y", sig(pt->y() * lf)}, {"z", sig(pt->z() * lf)},
                                                {"value", valueText(val)}}));
    overlay_->update();
}

void StudyPanelImpl::paintOverlay(QPainter& p) {
    if (!isVisible()) return;
    if (scene_ && !bodies_.empty()) {
        const QString title = quantity_->currentText() + (shownUnit().isEmpty() ? QString() : ", " + shownUnit());
        ResultViewOptions o;
        o.bands = bands_->isChecked();
        o.reversed = quantity_->currentData().toString() == "safety";
        auto fmt = [this](double v) { return sig(v * shownFactor()); };
        paintResultLegend(p, view_->rect(), title, scene_->min, scene_->max, o, fmt);
        auto marks = extremeMarks(*scene_, [this](double v) { return valueText(v); });
        for (size_t i = 0; i < probePoints_.size(); ++i) {
            const auto& x = probePoints_[i];
            marks.push_back({ResultMark::Kind::Probe, QVector3D(float(x.x()), float(x.y()), float(x.z())), {}, QString::number(i + 1)});
        }
        paintResultMarks(p, view_->camera(), marks);
        return;
    }
    paintResultMarks(p, view_->camera(), defMarks_);
}

void StudyPanelImpl::saveCsv() {
    if (!chooser_) return;
    auto an = api_analysis::of(model_.session());
    auto report = an.studyReportCsv(id_);
    if (!report) return showError(errorText(report.error(), model_.doc().get()));
    auto nodes = an.studyNodesCsv(id_);
    if (!nodes) return showError(errorText(nodes.error(), model_.doc().get()));
    QString path = chooser_(txt("ui.study.saveCsv"), title_->text() + ".csv", "CSV (*.csv)");
    if (path.isEmpty()) return;
    if (!path.endsWith(".csv")) path += ".csv";
    const QString nodesPath = path.chopped(4) + txt("ui.study.nodesSuffix") + ".csv";
    for (const auto& [file, data] : {std::pair<QString, const std::string*>{path, &*report}, {nodesPath, &*nodes}}) {
        QFile f(file);
        if (!f.open(QIODevice::WriteOnly) || f.write(QByteArray::fromStdString(*data)) < 0)
            return showError(errorText(Error("IO_WRITE").with("file", file.toStdString())));
    }
}

void StudyPanelImpl::saveImage() {
    if (!chooser_ || !scene_) return;
    QString path = chooser_(txt("ui.study.saveImage"), title_->text() + ".png", "PNG (*.png)");
    if (path.isEmpty()) return;
    if (!path.endsWith(".png")) path += ".png";
    const QString caption = text("ui.study.caption", {{"study", title_->text()}, {"quantity", quantity_->currentText()},
                                                      {"unit", shownUnit().isEmpty() ? QStringLiteral("—") : shownUnit()}});
    const QImage img = resultImage(*view_, caption, [this](QPainter& p) {
        const QString title = quantity_->currentText() + (shownUnit().isEmpty() ? QString() : ", " + shownUnit());
        ResultViewOptions o;
        o.bands = bands_->isChecked();
        o.reversed = quantity_->currentData().toString() == "safety";
        paintResultLegend(p, view_->rect(), title, scene_->min, scene_->max, o, [this](double v) { return sig(v * shownFactor()); });
        paintResultMarks(p, view_->camera(), extremeMarks(*scene_, [this](double v) { return valueText(v); }));
    });
    if (!img.save(path, "PNG")) showError(errorText(Error("IO_WRITE").with("file", path.toStdString())));
}

}
