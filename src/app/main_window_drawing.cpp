// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_agent/access.h"
#include "app/changes_editor.h"
#include "app_widgets/choice_box.h"
#include "app_widgets/command_menu.h"
#include "app_drawing/panels.h"

#include "app_widgets/icons.h"
#include "app_features/measure_panel_api.h"
#include "app_drawing/sheet_snap.h"
#include "app_drawing/sign_commands.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_header_api.h"
#include "app_widgets/symbol_field_api.h"
#include "drawing_cut/cutting.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/frame.h"
#include "drawing_views/graphics.h"
#include "drawing_views/standards.h"
#include "drawing_views/view_edit.h"
#include "api/core.h"
#include "api_drawing/drawings.h"
#include "api_elements/elements.h"
#include "api_exchange_mesh/mesh.h"
#include "api_links/links.h"

#include <QInputDialog>
#include <QTimer>
#include <QCheckBox>
#include <QFile>
#include <QFileDialog>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QToolButton>
#include <QStandardItemModel>
#include <QHeaderView>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <type_traits>

namespace construe::app {

namespace {

constexpr double HOLE_PICK_MM = 1.5;
const char* const ORIENTATIONS[][2] = {{"landscape", "ui.drawing.landscape"}, {"portrait", "ui.drawing.portrait"}};
const char* const VIEW_ORIENTATIONS[][2] = {{"front", "ui.common.front"}, {"back", "ui.common.back"}, {"top", "ui.common.top"},    {"bottom", "ui.common.bottom"},
                                            {"left", "ui.common.left"},    {"right", "ui.common.right"}, {"iso", "ui.common.isometric"}};

const doc::DrawingView* findView(const doc::Sheet& sh, const std::string& id) {
    const int vi = sh.viewIndex(id);
    return vi < 0 ? nullptr : &sh.views()[size_t(vi)];
}
bool verticalDirection(const std::string& d) { return d == "top" || d == "bottom"; }

bool segmentHitsBox(const Point2& a, const Point2& b, const Eigen::AlignedBox2d& box) {
    if (box.isEmpty()) return false;
    double t0 = 0, t1 = 1;
    const Point2 d = b - a;
    for (int k = 0; k < 2; ++k) {
        const double lo = box.min()[k], hi = box.max()[k];
        if (std::abs(d[k]) < 1e-12) {
            if (a[k] < lo || a[k] > hi) return false;
            continue;
        }
        double ta = (lo - a[k]) / d[k], tb = (hi - a[k]) / d[k];
        if (ta > tb) std::swap(ta, tb);
        t0 = std::max(t0, ta);
        t1 = std::min(t1, tb);
        if (t0 > t1) return false;
    }
    return true;
}
}

bool MainWindow::drawingActive() const { return model_->doc()->active().isDrawing(); }

std::vector<std::string> MainWindow::contextViews() const {
    if (!drawingView_) return {};
    const auto pick = currentSheetPick();
    auto r = api_drawing::drawingsOf(model_->session()).contextViews(currentSheet_, drawingView_->selectedViews(),
                                            pick && pick->kind != "view" ? pick->id : std::string());
    return r ? *r : std::vector<std::string>();
}

std::string MainWindow::selectedView() const { return drawingView_ ? drawingView_->selectedView() : std::string(); }

QWidget* MainWindow::buildDrawingPage() {
    drawingPage_ = new QWidget;
    drawingPage_->setObjectName("drawingPage");
    auto* v = new QVBoxLayout(drawingPage_);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    drawingProps_ = new QWidget;
    drawingProps_->setObjectName("drawingProps");
    auto* pf = new QFormLayout(drawingProps_);
    pf->setContentsMargins(0, 0, 0, 0);
    drawingStandard_ = new ChoiceBox({{"gost", txt("ui.common.gost"), "drawingStandard_gost"}, {"iso", "ISO", "drawingStandard_iso"},
                                      {"ansi", "ANSI", "drawingStandard_ansi"}, {"gb", "GB", "drawingStandard_gb"},
                                      {"cut", txt("ui.drawing.cutPlan"), "drawingStandard_cut"}});
    drawingStandard_->setObjectName("drawingStandard");
    pf->addRow(txt("ui.common.standard"), drawingStandard_);
    drawingProjection_ = new ChoiceBox({{"first", txt("ui.common.firstAngle"), "drawingProjection_first"},
                                        {"third", txt("ui.common.thirdAngle"), "drawingProjection_third"}});
    drawingProjection_->setObjectName("drawingProjection");
    pf->addRow(txt("ui.drawing.projectionMethod"), drawingProjection_);
    drawingSameWelds_ = new QCheckBox(txt("ui.drawing.sameWelds"));
    drawingSameWelds_->setObjectName("drawingSameWelds");
    pf->addRow(drawingSameWelds_);
    drawingWeldStandard_ = new QCheckBox(txt("ui.drawing.weldStandardInNotes"));
    drawingWeldStandard_->setObjectName("drawingWeldStandard");
    pf->addRow(drawingWeldStandard_);
    drawingWeldMass_ = new QCheckBox(txt("ui.drawing.weldMassInNotes"));
    drawingWeldMass_->setObjectName("drawingWeldMass");
    pf->addRow(drawingWeldMass_);
    drawingBlackNarrow_ = new QCheckBox(txt("ui.drawing.hatchNarrow"));
    drawingBlackNarrow_->setObjectName("drawingBlackNarrow");
    pf->addRow(drawingBlackNarrow_);
    drawingHatchEdges_ = new QCheckBox(txt("ui.drawing.hatchEdges"));
    drawingHatchEdges_->setObjectName("drawingHatchEdges");
    pf->addRow(drawingHatchEdges_);
    drawingWeldedSeparate_ = new QCheckBox(txt("ui.drawing.weldedSeparate"));
    drawingWeldedSeparate_->setObjectName("drawingWeldedSeparate");
    pf->addRow(drawingWeldedSeparate_);
    drawingCutSubassemblies_ = new QCheckBox(txt("ui.drawing.cutSubassemblies"));
    drawingCutSubassemblies_->setObjectName("drawingCutSubassemblies");
    pf->addRow(drawingCutSubassemblies_);
    drawingBearingsFull_ = new QCheckBox(txt("ui.drawing.bearingsFull"));
    drawingBearingsFull_->setObjectName("drawingBearingsFull");
    pf->addRow(drawingBearingsFull_);
    drawingWeldsInNotes_ = new QCheckBox(txt("ui.drawing.weldsInNotes"));
    drawingWeldsInNotes_->setObjectName("drawingWeldsInNotes");
    pf->addRow(drawingWeldsInNotes_);
    drawingWeldsUnnumbered_ = new QCheckBox(txt("ui.drawing.weldsUnnumbered"));
    drawingWeldsUnnumbered_->setObjectName("drawingWeldsUnnumbered");
    pf->addRow(drawingWeldsUnnumbered_);
    drawingThreadToStop_ = new QCheckBox(txt("ui.drawing.threadToStop"));
    drawingThreadToStop_->setObjectName("drawingThreadToStop");
    pf->addRow(drawingThreadToStop_);
    drawingZones_ = new QCheckBox(txt("ui.drawing.zones"));
    drawingZones_->setObjectName("drawingZones");
    pf->addRow(drawingZones_);
    drawingBinding_ = new ChoiceBox({{"with", txt("ui.drawing.bindingWith"), "drawingBinding_with"},
                                     {"without", txt("ui.drawing.bindingWithout"), "drawingBinding_without"}});
    drawingBinding_->setObjectName("drawingBinding");
    pf->addRow(txt("ui.drawing.binding"), drawingBinding_);
    sheetFormat_ = new QComboBox;
    sheetFormat_->setObjectName("sheetFormat");
    for (const auto& f : drawing::sheetFormats()) sheetFormat_->addItem(QString::fromStdString(f).replace('x', QChar(0x00D7)), QString::fromStdString(f));
    pf->addRow(txt("ui.drawing.sheetSize"), sheetFormat_);
    {
        std::vector<ChoiceBox::Option> opts;
        for (const auto& o : ORIENTATIONS) opts.push_back({QString(o[0]), QString::fromUtf8(txt(o[1])), QString("sheetOrientation_") + o[0]});
        sheetOrientation_ = new ChoiceBox(opts);
    }
    sheetOrientation_->setObjectName("sheetOrientation");
    pf->addRow(txt("ui.drawing.orientation"), sheetOrientation_);
    sheetScale_ = new QComboBox;
    sheetScale_->setObjectName("sheetScale");
    sheetScale_->setEditable(true);
    sheetScale_->setInsertPolicy(QComboBox::NoInsert);
    for (const auto& s : drawing::standardScales()) sheetScale_->addItem(QString::fromStdString(s));
    pf->addRow(txt("ui.drawing.sheetScale"), sheetScale_);
    viewBar_ = new QWidget;
    viewBar_->setObjectName("viewBar");
    auto* vf = new QFormLayout(viewBar_);
    vf->setContentsMargins(0, 6, 0, 0);
    {
        auto* hdr = new QLabel(txt("ui.common.view"));
        hdr->setObjectName("viewPropsHeader");
        QFont f = hdr->font();
        f.setBold(true);
        hdr->setFont(f);
        vf->addRow(hdr);
    }
    viewOrientation_ = new QComboBox;
    viewOrientation_->setObjectName("viewOrientation");
    for (const auto& o : VIEW_ORIENTATIONS) viewOrientation_->addItem(QString::fromUtf8(txt(o[1])), QString(o[0]));
    viewOrientation_->addItem(txt("ui.drawing.byPlane"), QString("plane"));
    vf->addRow(txt("ui.drawing.viewOrientation"), viewOrientation_);
    viewScale_ = new QComboBox;
    viewScale_->setObjectName("viewScale");
    viewScale_->addItem(txt("ui.drawing.fromSheet"), QString());
    for (const auto& s : drawing::standardScales()) viewScale_->addItem(QString::fromStdString(s), QString::fromStdString(s));
    vf->addRow(txt("ui.drawing.viewScale"), viewScale_);
    viewSource_ = new QComboBox;
    viewSource_->setObjectName("viewSource");
    vf->addRow(txt("ui.drawing.model"), viewSource_);
    viewPlane_ = new QComboBox;
    viewPlane_->setObjectName("viewPlane");
    vf->addRow(txt("ui.drawing.projectionPlane"), viewPlane_);
    viewDisplay_ = new ChoiceBox({{"standard", txt("ui.drawing.standardDrawing"), "viewDisplay_standard"},
                                  {"render", txt("ui.drawing.render"), "viewDisplay_render"},
                                  {"textured", txt("ui.drawing.renderTextured"), "viewDisplay_textured"}});
    viewDisplay_->setObjectName("viewDisplay");
    vf->addRow(txt("ui.common.display"), viewDisplay_);
    viewFlat_ = new ChoiceBox({{"folded", txt("ui.drawing.folded"), "viewFlat_folded"}, {"flat", txt("ui.drawing.flatPattern"), "viewFlat_flat"}});
    viewFlat_->setObjectName("viewFlat");
    vf->addRow(txt("ui.common.sheetMetalPart"), viewFlat_);
    viewExploded_ = new ChoiceBox({{"assembled", txt("ui.drawing.assembled"), "viewExploded_assembled"},
                                   {"exploded", txt("ui.drawing.exploded"), "viewExploded_exploded"}});
    viewExploded_->setObjectName("viewExploded");
    vf->addRow(txt("ui.common.assembly"), viewExploded_);
    viewExplodedView_ = new QComboBox;
    viewExplodedView_->setObjectName("viewExplodedView");
    vf->addRow(txt("ui.drawing.explodedView"), viewExplodedView_);
    viewFrameScheme_ = new QCheckBox(txt("ui.drawing.frameScheme"));
    viewFrameScheme_->setObjectName("viewFrameScheme");
    vf->addRow(viewFrameScheme_);
    viewKinematicScheme_ = new QCheckBox(txt("ui.drawing.kinematicScheme"));
    viewKinematicScheme_->setObjectName("viewKinematicScheme");
    vf->addRow(viewKinematicScheme_);
    viewSimplified_ = new QCheckBox(txt("ui.drawing.simplified"));
    viewSimplified_->setObjectName("viewSimplified");
    vf->addRow(viewSimplified_);
    viewInstances_ = new QWidget;
    viewInstances_->setObjectName("viewInstances");
    auto* insl = new QVBoxLayout(viewInstances_);
    insl->setContentsMargins(0, 0, 0, 0);
    insl->setSpacing(2);
    vf->addRow(txt("ui.drawing.instances"), viewInstances_);
    viewExtremeMate_ = new QComboBox;
    viewExtremeMate_->setObjectName("viewExtremeMate");
    vf->addRow(txt("ui.drawing.extremeMate"), viewExtremeMate_);
    viewExtremeValue_ = new QLineEdit;
    viewExtremeValue_->setObjectName("viewExtremeValue");
    vf->addRow(txt("ui.drawing.extremeValue"), viewExtremeValue_);
    viewCutQuantity_ = new ChoiceBox({{"copies", txt("ui.drawing.cutQuantityCopies"), "viewCutQuantity_copies"},
                                      {"label", txt("ui.drawing.cutQuantityLabel"), "viewCutQuantity_label"}});
    viewCutQuantity_->setObjectName("viewCutQuantity");
    vf->addRow(txt("ui.drawing.cutQuantity"), viewCutQuantity_);
    viewCutSkipped_ = new QLabel;
    viewCutSkipped_->setObjectName("viewCutSkipped");
    viewCutSkipped_->setWordWrap(true);
    vf->addRow(viewCutSkipped_);
    viewCutAddSheets_ = new QWidget;
    viewCutAddSheets_->setObjectName("viewCutAddSheets");
    auto* addl = new QVBoxLayout(viewCutAddSheets_);
    addl->setContentsMargins(0, 0, 0, 0);
    addl->setSpacing(2);
    vf->addRow(viewCutAddSheets_);
    viewSections_ = new QWidget;
    viewSections_->setObjectName("viewSections");
    auto* secl = new QVBoxLayout(viewSections_);
    secl->setContentsMargins(0, 0, 0, 0);
    secl->setSpacing(2);
    vf->addRow(txt("ui.common.sections"), viewSections_);
    viewLetter_ = new QLineEdit;
    viewLetter_->setObjectName("viewLetter");
    vf->addRow(txt("ui.drawing.viewLetter"), viewLetter_);
    viewLocalDepth_ = new QLineEdit;
    viewLocalDepth_->setObjectName("viewLocalDepth");
    vf->addRow(txt("ui.drawing.localDepth"), viewLocalDepth_);
    viewBar_->hide();
    drawingView_ = app_drawing::createSheetCanvas();
    if (appSettings_) drawingView_->setInvertWheel(appSettings_->invertWheel());
    auto host = [this] {
        app_drawing::SheetHost h;
        h.session = [this]() -> api::Session& { return model_->session(); };
        h.currentSheet = [this] { return currentSheet_; };
        h.toast = [this](const std::string& t, bool error) { showToast(QString::fromStdString(t), error); };
        h.fail = [this](const Error& e) { feedback_->fail(e); };
        h.status = [this](const std::string& t) { setPrompt(QString::fromStdString(t)); };
        h.contextViews = [this] { return contextViews(); };
        return h;
    };
    auto selectedBy = [this](std::function<app_drawing::SheetObjects*()> who) {
        return [this, who = std::move(who)] {
            drawingView_->setSelectedView({});
            dropSheetSelection(who());
            refreshDrawing();
        };
    };
    cutNest_ = app_drawing::createCutNestPanel(host(), [this](const std::string& sheet) {
        currentSheet_ = sheet;
        refreshDrawing();
    });
    cutNest_->widget()->hide();
    app_drawing::SheetHost dh = host();
    dh.selected = selectedBy([this]() -> app_drawing::SheetObjects* { return dims_; });
    dims_ = app_drawing::createDimensionObjects(*drawingView_, std::move(dh), [this](bool on) {
        const bool measuring = on && dims_ && dims_->measuring();
        if (auto* b = buttons_["drawingDimension"]) b->setChecked(on && !measuring);
        if (auto* b = buttons_["drawingMeasure"]) b->setChecked(measuring);
        if (on && texts_) texts_->setPlacing(false);
        if (on && cons_) cons_->setPlacing({});
        if (on && tables_) tables_->setPlacing(false);
    }, this);
    dims_->setMeasureChanged([this] { refreshSheetMeasure(); });
    app_drawing::SheetHost th = host();
    th.selected = selectedBy([this]() -> app_drawing::SheetObjects* { return texts_; });
    texts_ = app_drawing::createTextObjects(*drawingView_, std::move(th), [this](bool on) {
        if (auto* b = buttons_["sheetText"]) b->setChecked(on);
        if (on) {
            dims_->setActive(false);
            if (cons_) cons_->setPlacing({});
            if (tables_) tables_->setPlacing(false);
            setDrawingTool(DrawingTool::None);
        }
    }, this);
    app_drawing::SheetHost mh = host();
    mh.selected = selectedBy([this]() -> app_drawing::SheetObjects* { return marks_; });
    marks_ = app_drawing::createMarkObjects(*drawingView_, std::move(mh), this);
    marks_->setEditing(
        [this](const std::string& id, std::string* why) {
            QString w;
            const bool ok = sheetMarkEditable(id, why ? &w : nullptr);
            if (why) *why = w.toStdString();
            return ok;
        },
                       [this](const std::string& id) { return editSheetMarkId(id); });
    app_drawing::SheetHost ch = host();
    ch.selected = selectedBy([this]() -> app_drawing::SheetObjects* { return cons_; });
    cons_ = app_drawing::createConstructionObjects(*drawingView_, std::move(ch), [this](bool on) {
        if (auto* b = buttons_["drawingConsGroup"]) b->setChecked(on);
        if (on) {
            dims_->setActive(false);
            texts_->setPlacing(false);
            if (tables_) tables_->setPlacing(false);
            setDrawingTool(DrawingTool::None);
        }
    }, [this] { return dims_->active(); }, this);
    app_drawing::SheetHost tbh = host();
    tbh.selected = selectedBy([this]() -> app_drawing::SheetObjects* { return tables_; });
    tables_ = app_drawing::createTableObjects(*drawingView_, std::move(tbh), [this](bool on) {
        if (auto* b = buttons_["sheetTable"]) b->setChecked(on);
        if (on) {
            dims_->setActive(false);
            texts_->setPlacing(false);
            cons_->setPlacing({});
            setDrawingTool(DrawingTool::None);
        }
    }, this);
    tables_->setExportCsv([this](const std::string& id) { cmdCutTableCsv(id); });
    sheetObjects_ = {cons_, dims_, texts_, marks_, tables_};
    auto groupPick = [this](const Point2& at) -> std::optional<app_drawing::SheetObjectPick> {
        if (!drawingActive() || drawingTool_ != DrawingTool::None || drawingView_->toolActive()) return std::nullopt;
        if (app_drawing::sheetSelectionSize(sheetObjects_, *drawingView_) < 2) return std::nullopt;
        for (const auto& p : sheetCandidates(at))
            if (app_drawing::SheetObjects* t = sheetObjectTool(p.kind)) {
                const auto sel = t->selection();
                if (std::find(sel.begin(), sel.end(), p.id) == sel.end()) return std::nullopt;
                return app_drawing::SheetObjectPick{t, p.id};
            }
        return std::nullopt;
    };
    drawingView_->setTools(sheetObjects_, app_drawing::SheetGroupDragHooks{
        [groupPick](const Point2& at) { return groupPick(at).has_value(); },
        [this](const Point2& d) { moveSheetObjects(drawingView_->selectedViews(), d); },
        [this, groupPick](const Point2& at) {
            if (const auto p = groupPick(at)) p->tool->select(p->id);
        }});
    auto* row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    row->addWidget(drawingView_->widget(), 1);
    drawingRow_ = row;
    row->addWidget(buildDrawingPickPanel());
    row->addWidget(buildTitleBlockPanel());
    v->addLayout(row, 1);
    connect(drawingStandard_, &ChoiceBox::chosen, this, [this](const QString& id) { applyDrawingField("standard", id == "gost" ? QString() : id); });
    connect(drawingProjection_, &ChoiceBox::chosen, this,
            [this](const QString& id) {
                const bool ansi = drawingActive() && drawing::drawingKind(api::core(model_->session()).document().document->active()) == drawing::DrawingKind::Ansi;
                applyDrawingField("projection", id == (ansi ? "first" : "third") ? id : QString());
            });
    connect(drawingSameWelds_, &QCheckBox::toggled, this, [this](bool on) {
        if (!drawingActive()) return;
        auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{"sameWelds", on ? api::Json(true) : api::Json()}});
        if (!s) feedback_->fail(s.error());
        refreshDrawing();
    });
    connect(drawingZones_, &QCheckBox::toggled, this, [this](bool on) {
        if (!drawingActive()) return;
        auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{"zones", on ? api::Json(true) : api::Json()}});
        if (!s) feedback_->fail(s.error());
        refreshDrawing();
    });
    connect(drawingBlackNarrow_, &QCheckBox::toggled, this, [this](bool on) {
        if (!drawingActive()) return;
        auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{"hatchNarrow", on ? api::Json() : api::Json(true)}});
        if (!s) feedback_->fail(s.error());
        refreshDrawing();
    });
    connect(drawingWeldedSeparate_, &QCheckBox::toggled, this, [this](bool on) {
        if (!drawingActive()) return;
        auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{"weldedSeparate", on ? api::Json(true) : api::Json()}});
        if (!s) feedback_->fail(s.error());
        refreshDrawing();
    });
    connect(drawingCutSubassemblies_, &QCheckBox::toggled, this, [this](bool on) {
        if (!drawingActive()) return;
        auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{"cutSubassemblies", on ? api::Json(true) : api::Json()}});
        if (!s) feedback_->fail(s.error());
        refreshDrawing();
    });
    for (auto [box, field] : {std::pair{drawingWeldsInNotes_, "weldsInNotes"}, std::pair{drawingWeldsUnnumbered_, "weldsUnnumbered"},
                              std::pair{drawingThreadToStop_, "threadToStop"}})
        connect(box, &QCheckBox::toggled, this, [this, field](bool on) {
            if (!drawingActive()) return;
            auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{field, on ? api::Json(true) : api::Json()}});
            if (!s) feedback_->fail(s.error());
            refreshDrawing();
        });
    connect(drawingBearingsFull_, &QCheckBox::toggled, this, [this](bool on) {
        if (!drawingActive()) return;
        auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{"bearingsFull", on ? api::Json(true) : api::Json()}});
        if (!s) feedback_->fail(s.error());
        refreshDrawing();
    });
    connect(drawingHatchEdges_, &QCheckBox::toggled, this, [this](bool on) {
        if (!drawingActive()) return;
        auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{"hatchEdges", on ? api::Json(true) : api::Json()}});
        if (!s) feedback_->fail(s.error());
        refreshDrawing();
    });
    connect(drawingWeldMass_, &QCheckBox::toggled, this, [this](bool on) {
        if (!drawingActive()) return;
        auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{"weldMassInNotes", on ? api::Json(true) : api::Json()}});
        if (!s) feedback_->fail(s.error());
        refreshDrawing();
    });
    connect(drawingWeldStandard_, &QCheckBox::toggled, this, [this](bool on) {
        if (!drawingActive()) return;
        auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{"weldStandardInNotes", on ? api::Json(true) : api::Json()}});
        if (!s) feedback_->fail(s.error());
        refreshDrawing();
    });
    connect(drawingBinding_, &ChoiceBox::chosen, this, [this](const QString& id) { applyDrawingFlag("binding", id == "without"); });
    connect(sheetFormat_, &QComboBox::activated, this, [this] { applySheetField("format", sheetFormat_->currentData().toString()); });
    connect(sheetOrientation_, &ChoiceBox::chosen, this, [this](const QString& id) { applySheetField("orientation", id); });
    connect(sheetScale_, &QComboBox::activated, this, [this] { applySheetField("scale", sheetScale_->currentText().trimmed()); });
    connect(sheetScale_->lineEdit(), &QLineEdit::editingFinished, this, [this] {
        if (!sheetScale_->lineEdit()->isModified()) return;
        sheetScale_->lineEdit()->setModified(false);
        const QString t = sheetScale_->currentText().trimmed();
        if (drawingActive() && !currentSheet_.empty()) {
            const auto d = api::core(model_->session()).document().document;
            const int si = d->active().sheetIndex(currentSheet_);
            if (si >= 0 && t != QString::fromStdString(d->active().sheets()[size_t(si)].scale())) applySheetField("scale", t);
        }
    });
    connect(viewOrientation_, &QComboBox::activated, this, [this] {
        const std::string o = viewOrientation_->currentData().toString().toStdString();
        if (o == "plane") applyViewFields(drawingView_->selectedViews(), api::Json{{"plane", {{"datum", "plane:front"}}}});
        else applyViewFields(drawingView_->selectedViews(), api::Json{{"orientation", o}});
    });
    connect(viewScale_, &QComboBox::activated, this, [this] {
        const QString s = viewScale_->currentData().toString();
        if (s.isEmpty() && !viewScale_->model()->flags(viewScale_->model()->index(0, 0)).testFlag(Qt::ItemIsEnabled)) {
            refreshDrawing();
            return;
        }
        applyViewFields(drawingView_->selectedViews(), s.isEmpty() ? api::Json{{"scale", nullptr}} : api::Json{{"scale", s.toStdString()}});
    });
    connect(viewSource_, &QComboBox::activated, this, [this] {
        applyViewFields(drawingView_->selectedViews(), api::Json{{"ref", {{"element", viewSource_->currentData().toString().toStdString()}}}});
    });
    connect(viewPlane_, &QComboBox::activated, this, [this] {
        const QString ref = viewPlane_->currentData().toString();
        if (ref == "pick") {
            startViewPlanePick();
            return;
        }
        if (ref.isEmpty() || ref == "picked") {
            refreshDrawing();
            return;
        }
        applyViewFields(drawingView_->selectedViews(), api::Json{{"plane", api::Json::parse(ref.toStdString())}});
    });
    connect(viewDisplay_, &ChoiceBox::chosen, this, [this](const QString& id) {
        const bool render = id == "render" || id == "textured";
        applyViewFields(drawingView_->selectedViews(), api::Json{{"display", render ? api::Json("render") : api::Json(nullptr)},
                                                                 {"textures", id == "textured" ? api::Json(true) : api::Json(nullptr)}});
    });
    connect(viewFlat_, &ChoiceBox::chosen, this, [this](const QString& id) {
        applyViewFields(drawingView_->selectedViews(), id == "flat" ? api::Json{{"flat", true}} : api::Json{{"flat", nullptr}});
    });
    connect(viewLetter_, &QLineEdit::editingFinished, this, [this] {
        const std::string viewId = selectedView();
        const auto d = api::core(model_->session()).document().document;
        const doc::DrawingView* v = nullptr;
        for (const auto& sh : d->active().sheets())
            if ((v = findView(sh, viewId))) break;
        if (!v) return;
        const std::string l = viewLetter_->text().trimmed().toStdString();
        if (l == v->letter()) return;
        applyViewField(viewId, l.empty() ? api::Json{{"letter", nullptr}} : api::Json{{"letter", l}});
    });
    connect(viewLocalDepth_, &QLineEdit::editingFinished, this, [this] {
        const std::string viewId = selectedView();
        const auto d = api::core(model_->session()).document().document;
        const doc::DrawingView* v = nullptr;
        for (const auto& sh : d->active().sheets())
            if ((v = findView(sh, viewId))) break;
        if (!v || v->localSections().empty()) return;
        bool ok = false;
        const double off = QString(viewLocalDepth_->text()).replace(',', '.').trimmed().toDouble(&ok);
        if (!ok || !std::isfinite(off)) {
            refreshDrawing();
            return;
        }
        api::Json list = api_drawing::drawingsOf(model_->session()).viewDefinition(viewId)["localSections"];
        if (off == v->localSections().back().offset()) return;
        if (off == 0) list.back().erase("offset");
        else list.back()["offset"] = off;
        applyViewField(viewId, api::Json{{"localSections", list}});
    });
    connect(viewCutQuantity_, &ChoiceBox::chosen, this, [this](const QString& id) {
        applyViewFields(drawingView_->selectedViews(), id == "label" ? api::Json{{"cutQuantity", "label"}} : api::Json{{"cutQuantity", nullptr}});
    });
    connect(viewExploded_, &ChoiceBox::chosen, this, [this](const QString& id) {
        applyViewFields(drawingView_->selectedViews(), id == "exploded" ? api::Json{{"exploded", true}} : api::Json{{"exploded", nullptr}});
    });
    connect(viewExplodedView_, qOverload<int>(&QComboBox::activated), this, [this](int i) {
        const QString id = viewExplodedView_->itemData(i).toString();
        if (!id.isEmpty()) applyViewFields(drawingView_->selectedViews(), api::Json{{"explodedView", id.toStdString()}});
    });
    connect(viewSimplified_, &QCheckBox::toggled, this, [this](bool on) {
        applyViewFields(drawingView_->selectedViews(), on ? api::Json{{"simplified", true}} : api::Json{{"simplified", nullptr}});
    });
    auto applyExtreme = [this] {
        const QString mate = viewExtremeMate_->currentData().toString();
        const QString value = viewExtremeValue_->text().trimmed();
        applyViewFields(drawingView_->selectedViews(),
                        mate.isEmpty() ? api::Json{{"extreme", nullptr}}
                                       : api::Json{{"extreme", {{"mate", mate.toStdString()}, {"value", value.isEmpty() ? std::string("0") : value.toStdString()}}}});
    };
    connect(viewExtremeMate_, &QComboBox::activated, this, applyExtreme);
    connect(viewExtremeValue_, &QLineEdit::editingFinished, this, [this, applyExtreme] {
        if (!viewExtremeMate_->currentData().toString().isEmpty()) applyExtreme();
    });
    connect(viewFrameScheme_, &QCheckBox::toggled, this, [this](bool on) {
        applyViewFields(drawingView_->selectedViews(), on ? api::Json{{"frameScheme", true}} : api::Json{{"frameScheme", nullptr}});
    });
    connect(viewKinematicScheme_, &QCheckBox::toggled, this, [this](bool on) {
        applyViewFields(drawingView_->selectedViews(), on ? api::Json{{"kinematicScheme", true}} : api::Json{{"kinematicScheme", nullptr}});
    });
    app_drawing::SheetCanvasEvents events;
    events.clicked = [this](const Point2& at) { sheetClicked(at); };
    events.viewDragged = [this](const std::string& id, const Point2& d) { viewDragged(id, d); };
    events.viewsSelected = [this] {
        app_drawing::selectSheetObjects(sheetObjects_, app_drawing::sheetObjectsInside(sheetObjects_, *drawingView_, drawingView_->lastBand()),
                                        drawingView_->lastBandAdds());
        refreshDrawing();
    };
    events.cutItemDragged = [this](const std::string& id, const std::string& key, const Point2& d) { cutItemDragged(id, key, d); };
    drawingView_->setPressFilter([this](const app_drawing::SheetPress& p) {
        return sheetPressCycle(p.at, QPoint(p.x, p.y), Qt::KeyboardModifiers(int(p.modifiers)));
    });
    events.contextRequested = [this](const Point2& at, int globalX, int globalY) {
        const QPoint global(globalX, globalY);
        bool other = false;
        const bool several = sheetCandidates(at).size() >= 2;
        const auto extra = [&other, several](QMenu& m) {
            if (!several) return;
            m.addSeparator();
            addCommandItem(m, "actionPickOther", [&other] { other = true; });
        };
        const auto afterMenu = [&] {
            if (other) showSheetPickOther(at, global);
        };
        for (app_drawing::SheetObjects* t : sheetObjects_) {
            if (t->placing()) continue;
            const auto ids = t->objectsAt(at);
            if (ids.empty()) continue;
            t->select(ids.front());
            QMenu menu(drawingView_->widget());
            menu.setObjectName(QString::fromStdString(t->menuName()));
            t->fillMenu(ids.front(), menu);
            extra(menu);
            menu.exec(global);
            return afterMenu();
        }
        const std::string id = drawingView_->viewAt(at);
        if (id.empty()) {
            if (!several) return;
            QMenu menu(drawingView_->widget());
            menu.setObjectName("viewPickMenu");
            extra(menu);
            menu.exec(global);
            return afterMenu();
        }
        if (viewTargets(id).size() == 1) selectView(id);
        showViewMenu(id, global, extra);
        afterMenu();
    };
    events.escapePressed = [this] { drawingEscape(); };
    drawingView_->setDoubleClickHandler([this](const Point2& at) {
        if (drawingTool_ != DrawingTool::None) return false;
        for (app_drawing::SheetObjects* t : sheetObjects_) {
            if (t->placing() || !t->hasEditing()) continue;
            const auto ids = t->objectsAt(at);
            if (!ids.empty() && t->swallowsDoubleClick(ids.front())) return true;
            if (!ids.empty() && t->canEdit(ids.front(), nullptr) && t->edit(ids.front())) return true;
        }
        return dims_->adoptUndimensioned(at);
    });
    events.hovered = [this](const Point2& at) { updateToolOverlay(at); };
    drawingView_->setEvents(std::move(events));
    drawingView_->setDragGroup([this](const std::string& id) {
        auto r = api_drawing::drawingsOf(model_->session()).viewDragGroup(currentSheet_, viewTargets(id));
        return r ? *r : std::vector<std::string>{id};
    });
    drawingView_->setDragConstraint([this](const std::string& id, const Point2& d) {
        const auto doc = api::core(model_->session()).document().document;
        const int si = doc->active().isDrawing() ? doc->active().sheetIndex(currentSheet_) : -1;
        const doc::DrawingView* v = si >= 0 ? findView(doc->active().sheets()[size_t(si)], id) : nullptr;
        if (!v || v->kind() != "projected" || viewTargets(id).size() > 1) return d;
        return verticalDirection(v->direction()) ? Point2(0, d.y()) : Point2(d.x(), 0);
    });
    return drawingPage_;
}

void MainWindow::applySheetField(const char* field, const QString& value) {
    if (!drawingActive() || currentSheet_.empty()) return;
    auto s = api_drawing::drawingsOf(model_->session()).updateSheet(currentSheet_, api::Json{{field, value.toStdString()}});
    if (!s) {
        feedback_->fail(s.error());
        refreshDrawing();
    }
}

void MainWindow::applyDrawingField(const char* field, const QString& value) {
    if (!drawingActive()) return;
    auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{field, value.isEmpty() ? api::Json() : api::Json(value.toStdString())}});
    if (!s) feedback_->fail(s.error());
    refreshDrawing();
}

void MainWindow::applyDrawingFlag(const char* field, bool off) {
    if (!drawingActive()) return;
    auto s = api_drawing::drawingsOf(model_->session()).updateDrawing(api::Json{{field, off ? api::Json(false) : api::Json()}});
    if (!s) feedback_->fail(s.error());
    refreshDrawing();
}

void MainWindow::applyViewField(const std::string& viewId, const api::Json& def) {
    if (!drawingActive() || viewId.empty()) return;
    auto s = api_drawing::drawingsOf(model_->session()).updateView(viewId, def);
    if (!s) {
        feedback_->fail(s.error());
        refreshDrawing();
    }
}

void MainWindow::selectSheet(const std::string& sheetId) {
    if (sheetId != currentSheet_) drawingView_->setSelectedView({});
    currentSheet_ = sheetId;
    refreshDrawing();
    updateAvailability();
}

void MainWindow::refreshDrawing() {
    if (!center_) return;
    queueTreeSheetSync();
    const BusyScope busy;
    const auto info = api::core(model_->session()).document();
    const auto& el = info.document->active();
    if (el.isSpecification()) {
        if (drawingTool_ != DrawingTool::None) setDrawingTool(DrawingTool::None);
        refreshSpecification();
        return;
    }
    if (!el.isDrawing()) {
        center_->setCurrentWidget(view_);
        drawingView_->setSelectedView({});
        if (drawingTool_ != DrawingTool::None) setDrawingTool(DrawingTool::None);
        dims_->setActive(false);
        texts_->escape();
        tables_->escape();
        dropSheetSelection();
        if (drawingPickPanel_) drawingPickPanel_->hide();
        return;
    }
    if (el.sheetIndex(currentSheet_) < 0) currentSheet_ = el.sheets().front().id();
    rebuildBaseViewMenu();
    const auto& sh = el.sheets()[size_t(el.sheetIndex(currentSheet_))];
    {
        const QSignalBlocker b1(sheetFormat_), b2(sheetOrientation_), b3(sheetScale_);
        sheetFormat_->setCurrentIndex(sheetFormat_->findData(QString::fromStdString(sh.format())));
        const auto fixed = drawing::fixedOrientation(el, sh);
        const bool locked = fixed.has_value();
        const QString effective = locked ? QString::fromStdString(*fixed) : QString::fromStdString(sh.orientation());
        sheetOrientation_->setCurrentIndex(sheetOrientation_->findData(effective));
        sheetOrientation_->setEnabled(!locked);
        sheetOrientation_->setToolTip(!locked ? QString() : QString::fromUtf8(txt(sh.format() == "A5" ? "ui.drawing.gostA5Landscape" : "ui.drawing.gostR21042023")));
        const QString scale = QString::fromStdString(sh.scale());
        sheetScale_->setCurrentIndex(sheetScale_->findText(scale));
        sheetScale_->setEditText(scale);
    }
    {
        const QSignalBlocker b1(drawingStandard_), b2(drawingProjection_), b3(drawingSameWelds_), b4(drawingBinding_), b5(drawingWeldStandard_), b6(drawingZones_), b7(drawingWeldMass_), b8(drawingBlackNarrow_), b9(drawingHatchEdges_), b10(drawingWeldedSeparate_), b11(drawingCutSubassemblies_), b12(drawingBearingsFull_), b13(drawingWeldsInNotes_), b14(drawingWeldsUnnumbered_), b15(drawingThreadToStop_);
        drawingSameWelds_->setChecked(el.sameWelds());
        drawingHatchEdges_->setChecked(el.hatchEdges());
        drawingWeldedSeparate_->setChecked(el.weldedSeparate());
        drawingCutSubassemblies_->setChecked(el.cutSubassemblies());
        drawingBearingsFull_->setChecked(el.bearingsFull());
        drawingWeldsInNotes_->setChecked(el.weldsInNotes());
        drawingWeldsUnnumbered_->setChecked(el.weldsUnnumbered());
        drawingThreadToStop_->setChecked(el.threadToStop());
        drawingBlackNarrow_->setChecked(!el.hatchNarrow());
        drawingWeldStandard_->setChecked(el.weldStandardInNotes());
        drawingWeldMass_->setChecked(el.weldMassInNotes());
        drawingZones_->setChecked(el.zones());
        const auto kind = drawing::drawingKind(el);
        const bool cut = drawing::isCutPlan(el);
        const char* id = cut ? "cut" : kind == drawing::DrawingKind::Iso ? "iso" : kind == drawing::DrawingKind::Ansi ? "ansi"
                                     : kind == drawing::DrawingKind::Gb  ? "gb"
                                                                         : "gost";
        drawingStandard_->setCurrentIndex(drawingStandard_->findData(QString(id)));
        drawingProjection_->setCurrentIndex(drawing::projectionMethod(el) == drawing::ProjectionMethod::Third ? 1 : 0);
        drawingProjection_->setEnabled(kind != drawing::DrawingKind::Gost && !cut);
        const bool gb = kind == drawing::DrawingKind::Gb && !cut;
        drawingBinding_->setCurrentIndex(gb && !el.binding() ? 1 : 0);
        drawingBinding_->setEnabled(gb);
        if (cut)
            for (QWidget* c : std::initializer_list<QWidget*>{sheetFormat_, sheetOrientation_, sheetScale_}) c->setEnabled(false);
        else
            for (QComboBox* c : {sheetFormat_, sheetScale_}) c->setEnabled(true);
    }
    for (const std::string& sv : std::vector<std::string>(drawingView_->selectedViews()))
        if (!findView(sh, sv)) drawingView_->toggleSelectedView(sv);
    const doc::DrawingView* sel = findView(sh, drawingView_->selectedView());
    if (!sel) drawingView_->setSelectedView({});
    if (sel) refreshViewExtras(*info.document, *sel);
    if (sel) {
        const QSignalBlocker b1(viewOrientation_), b2(viewScale_);
        const bool base = sel->kind() == "base";
        const bool cutPlan = drawing::isCutPlan(el);
        viewOrientation_->setEnabled(base && !cutPlan);
        viewScale_->setEnabled(!cutPlan);
        if (cutPlan)
            for (QWidget* c : std::initializer_list<QWidget*>{viewDisplay_, viewFlat_, viewPlane_}) c->setEnabled(false);
        if (base) viewOrientation_->setCurrentIndex(viewOrientation_->findData(QString::fromStdString(sel->orientation())));
        viewScale_->setItemText(0, base ? txt("ui.drawing.fromSheet") : txt("ui.drawing.fromParent"));
        if (auto* m = qobject_cast<QStandardItemModel*>(viewScale_->model()))
            if (auto* it = m->item(0)) it->setEnabled(sel->kind() != "detail");
        viewScale_->setCurrentIndex(sel->scale() ? std::max(0, viewScale_->findData(QString::fromStdString(*sel->scale()))) : 0);
        std::vector<const doc::DrawingView*> all;
        for (const auto& id : drawingView_->selectedViews())
            if (const doc::DrawingView* x = findView(sh, id)) all.push_back(x);
        auto differs = [&](auto value, bool baseOnly) {
            return std::any_of(all.begin(), all.end(), [&](const doc::DrawingView* x) {
                return (!baseOnly || (x->kind() == "base" && base)) && value(*x) != value(*sel);
            });
        };
        const QSignalBlocker b3(viewDisplay_), b4(viewSource_);
        if (differs([](const doc::DrawingView& x) { return x.scale().value_or(std::string()); }, false)) viewScale_->setCurrentIndex(-1);
        if (differs([](const doc::DrawingView& x) { return x.display() + (x.textures() ? "+t" : ""); }, false)) viewDisplay_->setCurrentIndex(-1);
        if (differs([](const doc::DrawingView& x) { return x.orientation(); }, true)) viewOrientation_->setCurrentIndex(-1);
        if (differs([](const doc::DrawingView& x) { return x.refFile() + '\n' + x.refElement(); }, true)) viewSource_->setCurrentIndex(-1);
    }
    if (auto g = busyRun("sheetGraphics", [&] { return api_drawing::drawingsOf(model_->session()).sheetGraphics(currentSheet_); })) {
        const auto lost = api_drawing::drawingsOf(model_->session()).lostSheetObjects(currentSheet_, *g);
        if (std::any_of(lost.begin(), lost.end(), [this](const std::string& id) { return !lostObjectsDeleted_.count(currentSheet_ + "/" + id); }))
            QTimer::singleShot(0, this, [this, sheet = currentSheet_] { deleteLostSheetObjects(sheet); });
        drawingView_->setGraphics(std::move(*g));
        refreshCutAssemblyRows();
    }
    for (app_drawing::SheetObjects* t : sheetObjects_) t->refresh();
    drawingView_->setGroupRoles(app_drawing::sheetGroupRoles(sheetObjects_, *drawingView_));
    if (dims_->measuring() && el.id() != sheetMeasureElement_) dims_->setMeasuring(false);
    else refreshSheetMeasure();
    center_->setCurrentWidget(drawingPage_);
    updateDrawingPanels();
}

MainWindow::DrawingPanelContent MainWindow::drawingPanelContent() const {
    if (mode_ == Mode::Annotation && sheetAnnotationSlot_ && annotation_ && annotation_->commandPanel()->parentWidget() == sheetAnnotationSlot_->parentWidget())
        return DrawingPanelContent::MarkEdit;
    if (marks_ && !marks_->selected().empty()) return DrawingPanelContent::Mark;
    if (texts_ && !texts_->selected().empty()) return DrawingPanelContent::Text;
    if (cons_ && !cons_->selected().empty()) return DrawingPanelContent::Construction;
    if (tables_ && !tables_->selected().empty()) return DrawingPanelContent::Table;
    if (dims_ && !dims_->selected().empty()) return DrawingPanelContent::Dimension;
    if (drawingView_ && !drawingView_->selectedView().empty()) return DrawingPanelContent::View;
    return DrawingPanelContent::Drawing;
}

void MainWindow::updateDrawingPanels() {
    if (!titleBlockPanel_) return;
    const DrawingPanelContent c = drawingPanelContent();
    const bool drawing = c == DrawingPanelContent::Drawing;
    const bool button = buttons_.count("titleBlock") && buttons_["titleBlock"] && buttons_["titleBlock"]->isChecked();
    const bool on = drawingActive() && (c == DrawingPanelContent::MarkEdit || (mode_ == Mode::Part && button));
    titleBlockPanel_->setVisible(on);
    if (drawingPanelHead_) drawingPanelHead_->setVisible(c != DrawingPanelContent::MarkEdit);
    drawingProps_->setVisible(drawing);
    {
        const auto info = api::core(model_->session()).document();
        const bool cutPlan = drawing && drawingActive() && drawing::isCutPlan(info.document->active());
        cutNest_->widget()->setVisible(cutPlan);
        if (cutPlan) cutNest_->refresh();
    }
    if (titleBlockHeader_) titleBlockHeader_->setVisible(drawing);
    if (titleBlockForm_) titleBlockForm_->widget()->setVisible(drawing);
    viewBar_->setVisible(c == DrawingPanelContent::View);
    dims_->bar()->setVisible(c == DrawingPanelContent::Dimension);
    texts_->bar()->setVisible(c == DrawingPanelContent::Text);
    cons_->bar()->setVisible(c == DrawingPanelContent::Construction);
    tables_->bar()->setVisible(c == DrawingPanelContent::Table);
    if (markBar_) markBar_->setVisible(c == DrawingPanelContent::Mark);
    if (c == DrawingPanelContent::Mark) refreshMarkBar();
    if (drawingPanelTitle_) {
        const char* key = c == DrawingPanelContent::View        ? "ui.drawing.viewProperties"
                          : c == DrawingPanelContent::Dimension ? "ui.drawing.dimensionProperties"
                          : c == DrawingPanelContent::Text      ? "ui.drawing.textProperties"
                          : c == DrawingPanelContent::Mark      ? "ui.drawing.markProperties"
                          : c == DrawingPanelContent::Construction ? "ui.drawing.constructionProperties"
                          : c == DrawingPanelContent::Table     ? "ui.drawing.tableProperties"
                                                                : "ui.drawing.drawingAndSheet";
        drawingPanelTitle_->setText(txt(key));
    }
    refreshTitleBlockPanel();
}

void MainWindow::hostSheetAnnotation(bool on) {
    if (!sheetAnnotationSlot_ || !annotation_) return;
    QWidget* host = sheetAnnotationSlot_->parentWidget();
    const bool hosted = annotation_->commandPanel()->parentWidget() == host;
    if (on && !hosted) {
        props_->removeWidget(annotation_->commandPanel());
        sheetAnnotationSlot_->addWidget(annotation_->commandPanel(), 1);
        annotation_->commandPanel()->show();
    } else if (!on && hosted) {
        sheetAnnotationSlot_->removeWidget(annotation_->commandPanel());
        props_->addWidget(annotation_->commandPanel());
    }
}

void MainWindow::refreshMarkBar() {
    if (!markBar_ || !drawingActive() || currentSheet_.empty()) return;
    const auto d = api::core(model_->session()).document().document;
    const int si = d->active().sheetIndex(currentSheet_);
    if (si < 0) return;
    const doc::Sheet& sh = d->active().sheets()[size_t(si)];
    const std::string id = marks_->selected();
    const auto it = std::find_if(sh.marks().begin(), sh.marks().end(), [&](const doc::SheetMark& m) { return m.id == id; });
    if (it == sh.marks().end()) return;
    std::string type;
    if (it->kind == "annotation") {
        if (it->local && it->def) type = it->def->value("type", std::string());
        else
            for (const auto& el : d->elements())
                for (const auto& a : el.annotations())
                    if (!it->source.empty() && a.value("id", std::string()) == it->source) type = a.value("type", std::string());
    }
    const char* key = it->kind == "weld"                  ? "ui.common.weld"
                      : it->kind == "balloon"             ? "ui.ribbon.itemNumber"
                      : it->kind == "partsList"           ? "ui.ribbon.partsList"
                      : it->kind == "edgeMark"            ? "ui.ribbon.edgeMark"
                      : it->kind == "centerHole"          ? "ui.ribbon.centerHole"
                      : it->kind == "massCenter"          ? "ui.ribbon.massCenter"
                      : it->kind == "restRoughness"       ? "ui.pmi.roughnessOfOtherSurfaces"
                      : it->kind == "generalTolerances"   ? "ui.pmi.generalTolerances"
                      : type == "roughness"               ? "ui.common.roughness"
                      : type == "geometric"               ? "ui.pmi.geometricTolerance"
                      : type == "datum"                   ? "ui.common.datum"
                                                          : "ui.drawing.markProperties";
    QString t = txt(key);
    if (it->kind == "annotation") t += "\n" + QString(txt(it->local ? "ui.drawing.markSetInDrawing" : "ui.drawing.markFromModel"));
    markInfo_->setText(t);
    QString why;
    const bool editable = sheetMarkEditable(id, &why);
    markEditBtn_->setEnabled(editable);
    markEditBtn_->setToolTip(editable ? QString() : why);
    markText_->setVisible(signHasText(it->kind));
    markForbidden_->setVisible(signHasForbidden(it->kind));
    if (!markText_->hasFocus()) markText_->setText(QString::fromStdString(it->text));
    markText_->setEnabled(!it->forbidden);
    const QSignalBlocker block(markForbidden_);
    markForbidden_->setChecked(it->forbidden);
}

void MainWindow::deleteLostSheetObjects(const std::string& sheet) {
    if (!model_->doc()->active().isDrawing()) return;
    auto r = api_drawing::drawingsOf(model_->session()).deleteLostSheetObjects(sheet);
    if (!r || r->empty()) return;
    for (const auto& id : *r) lostObjectsDeleted_.insert(sheet + "/" + id);
    app_agent::automaticEdit(model_->session(), Json{{"method", "drawing.deleteLostSheetObjects"}, {"sheet", sheet}, {"deleted", *r},
                                                                     {"reason", "the sheet objects lost their model elements"}});
    showToast(text("ui.sheet.lostDeleted", {{"count", QString::number(r->size())}}), false, {{text("action.undo"), [this] { cmdUndo(); }}});
}

QWidget* MainWindow::buildTitleBlockPanel() {
    auto* panel = new QFrame;
    panel->setObjectName("titleBlockPanel");
    panel->setFrameShape(QFrame::StyledPanel);
    panel->setFixedWidth(340);
    titleBlockPanel_ = panel;
    auto* outer = new QVBoxLayout(panel);
    outer->setContentsMargins(6, 6, 6, 6);
    auto* scroll = new QScrollArea;
    scroll->setObjectName("titleBlockScroll");
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* body = new QWidget;
    body->setObjectName("titleBlockBody");
    scroll->setWidget(body);
    auto* v = new QVBoxLayout(body);
    v->setContentsMargins(0, 0, 0, 0);
    auto* head = app_widgets::createPanelHeader(txt("ui.drawing.drawingAndSheet"), "titleBlockClose");
    head->title()->setObjectName("drawingPropsHeader");
    drawingPanelTitle_ = head->title();
    drawingPanelHead_ = head->widget();
    head->onCloseRequested(this, [this] { showDrawingPanel(false); });
    outer->addWidget(head->widget());
    outer->addWidget(scroll, 1);
    v->addWidget(drawingProps_);
    v->addWidget(cutNest_->widget());
    v->addWidget(viewBar_);
    v->addWidget(dims_->bar());
    v->addWidget(texts_->bar());
    v->addWidget(cons_->bar());
    v->addWidget(tables_->bar());
    markBar_ = new QWidget;
    markBar_->setObjectName("markBar");
    {
        auto* ml = new QVBoxLayout(markBar_);
        ml->setContentsMargins(0, 6, 0, 0);
        markInfo_ = new QLabel;
        markInfo_->setObjectName("markInfo");
        markInfo_->setWordWrap(true);
        ml->addWidget(markInfo_);
        auto* br = new QHBoxLayout;
        markEditBtn_ = new QPushButton(txt("ui.drawing.markEdit"));
        markEditBtn_->setObjectName("markEdit");
        markDeleteBtn_ = new QPushButton(txt("ui.common.delete"));
        markDeleteBtn_->setObjectName("markDelete");
        br->addWidget(markEditBtn_);
        br->addWidget(markDeleteBtn_);
        br->addStretch(1);
        ml->addLayout(br);
        markText_ = app_widgets::createSymbolLineEdit()->widget();
        markText_->setObjectName("markText");
        markText_->setPlaceholderText(txt("ui.drawing.markText"));
        markText_->setToolTip(txt("ui.drawing.markText"));
        ml->insertWidget(1, markText_);
        markForbidden_ = new QCheckBox(txt("ui.drawing.markForbidden"));
        markForbidden_->setObjectName("markForbidden");
        ml->insertWidget(2, markForbidden_);
        connect(markText_, &QLineEdit::editingFinished, this, [this] {
            const std::string id = marks_->selected();
            if (id.empty() || !markText_->isVisible()) return;
            const api::Json patch = signTextPatch(markText_->text().toStdString());
            std::string before;
            const auto d = api::core(model_->session()).document().document;
            for (const auto& sh : d->active().sheets())
                for (const auto& m : sh.marks())
                    if (m.id == id) before = m.text;
            if ((patch["text"].is_null() && before.empty()) || (patch["text"].is_string() && patch["text"].get<std::string>() == before)) return;
            auto s = api_drawing::drawingsOf(model_->session()).updateMark(id, patch);
            if (!s) feedback_->fail(s.error());
            refreshDrawing();
        });
        connect(markForbidden_, &QCheckBox::toggled, this, [this](bool on) {
            const std::string id = marks_->selected();
            if (id.empty()) return;
            auto s = api_drawing::drawingsOf(model_->session()).updateMark(id, signForbiddenPatch(on));
            if (!s) feedback_->fail(s.error());
            refreshDrawing();
        });
        connect(markEditBtn_, &QPushButton::clicked, this, [this] { editSelectedSheetMark(); });
        connect(markDeleteBtn_, &QPushButton::clicked, this, [this] {
            marks_->remove(marks_->selected());
            refreshDrawing();
        });
    }
    markBar_->hide();
    v->addWidget(markBar_);
    sheetAnnotationSlot_ = new QVBoxLayout;
    sheetAnnotationSlot_->setContentsMargins(0, 0, 0, 0);
    v->addLayout(sheetAnnotationSlot_);
    titleBlockHeader_ = new QLabel;
    titleBlockHeader_->setObjectName("titleBlockHeader");
    QFont hf = titleBlockHeader_->font();
    hf.setBold(true);
    titleBlockHeader_->setFont(hf);
    v->addWidget(titleBlockHeader_);
    titleBlockForm_ = app_drawing::createTitleBlockForm(app_drawing::TitleBlockForm::Kind::Drawing, "titleBlock_", "titleBlockLabel_");
    titleBlockForm_->setFieldEdited([this](const std::string& key, const std::string& t) { applyTitleBlockField(key, QString::fromStdString(t)); });
    v->addWidget(titleBlockForm_->widget(), 1);
    changesEditor_ = new ChangesEditor("drawing");
    connect(changesEditor_, &ChangesEditor::edited, this, [this](const Json& cs) { applyChanges(cs, changesEditor_); });
    titleBlockForm_->addBelow(changesEditor_);
    v->addStretch(0);
    return panel;
}

void MainWindow::showDrawingPanel(bool on, bool drawingSettings) {
    if (!titleBlockPanel_) return;
    if (auto* b = buttons_["titleBlock"]) b->setChecked(on);
    if (on && drawingSettings && drawingView_) {
        drawingView_->setSelectedView({});
        dropSheetSelection();
        refreshDrawing();
        return;
    }
    updateDrawingPanels();
}

void MainWindow::refreshTitleBlockPanel() {
    if (!titleBlockPanel_ || !titleBlockPanel_->isVisible() || !drawingActive() || currentSheet_.empty()) return;
    const auto d = api::core(model_->session()).document().document;
    const int si = d->active().sheetIndex(currentSheet_);
    if (si < 0) return;
    const auto& sh = d->active().sheets()[size_t(si)];
    titleBlockHeader_->setText(QString(txt("ui.drawing.titleBlockN")).arg(QString::fromStdString(sh.name())));
    {
        const auto kind = drawing::drawingKind(d->active());
        titleBlockForm_->setShownKeys(drawing::titleBlockShownKeys(kind), kind == drawing::DrawingKind::Iso);
    }
    const auto defaults = api_drawing::drawingsOf(model_->session()).titleBlockDefaults(currentSheet_);
    titleBlockForm_->setValues(sh.titleBlock(), defaults ? *defaults : std::map<std::string, std::string>{});
    refreshChangesTable();
}

void MainWindow::refreshChangesTable() {
    if (!changesEditor_) return;
    const auto d = api::core(model_->session()).document().document;
    changesEditor_->setVisible(d->active().isDrawing() && !drawing::isCutPlan(d->active()));
    changesEditor_->setChanges(d->active().changes());
}

void MainWindow::applyChanges(const Json& changes, ChangesEditor* editor) {
    const auto d = api::core(model_->session()).document().document;
    if (!d->active().isDrawing() && !d->active().isSpecification()) return;
    if (auto r = api_elements::of(model_->session()).setElementProperties(d->active().id(), api::Json{{"changes", changes}}); !r) {
        feedback_->fail(r.error());
        editor->setChanges(d->active().changes());
    }
}

void MainWindow::applyTitleBlockField(const std::string& key, const QString& text) {
    if (!drawingActive() || currentSheet_.empty()) return;
    const auto d = api::core(model_->session()).document().document;
    const int si = d->active().sheetIndex(currentSheet_);
    if (si < 0) return;
    const auto tb = app_drawing::titleBlockPatch(d->active().sheets()[size_t(si)].titleBlock(), key, text.toStdString());
    if (!tb) return;
    if (auto s = api_drawing::drawingsOf(model_->session()).updateSheet(currentSheet_, api::Json{{"titleBlock", *tb}}); !s) {
        feedback_->fail(s.error());
        refreshTitleBlockPanel();
    }
}

void MainWindow::cmdExportSheet(exchange::SheetFileFormat format) {
    if (mode_ != Mode::Part || exportPending_ || !(drawingActive() || specificationActive()) || currentSheet_.empty()) return;
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    const std::string drawing = api::core(model_->session()).document().document->active().id();
    const QString kind = format == exchange::SheetFileFormat::Pdf ? "PDF" : format == exchange::SheetFileFormat::Svg ? "SVG" : "DXF";
    const QString ext = "." + kind.toLower();
    const QString suggested = QString::fromStdString(api_exchange_mesh::of(model_->session()).exportFileName(drawing, currentSheet_)) + ext;
    QString path = QFileDialog::getSaveFileName(this, txt("ui.drawing.export") + kind, suggested, kind + " (*" + ext + ")", nullptr, opt);
    if (path.isEmpty()) return;
    if (!path.endsWith(ext, Qt::CaseInsensitive)) path += ext;
    auto r = api_drawing::drawingsOf(model_->session()).exportSheet(currentSheet_, path.toStdString(), format);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    setProperty("exportPath", path);
    exportPending_ = true;
    model_->noteExportStarted();
    statusRegen_->setText(text("ui.export.running"));
    showExportCancel(QString::fromStdString(*r));
    updateExportActions();
}

void MainWindow::cmdCutTableCsv(const std::string& tableId) {
    auto csv = api_drawing::drawingsOf(model_->session()).cutTableCsv(tableId);
    if (!csv) {
        feedback_->fail(csv.error());
        return;
    }
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    QString path = QFileDialog::getSaveFileName(this, QString::fromUtf8(txt("ui.sheetTable.cutCsv")), QString::fromUtf8(txt("ui.sheetTable.cutCsvName")) + ".csv", "CSV (*.csv)", nullptr, opt);
    if (path.isEmpty()) return;
    if (!path.endsWith(".csv", Qt::CaseInsensitive)) path += ".csv";
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(QByteArray::fromStdString(*csv)) != qint64(csv->size())) {
        feedback_->fail(Error("IO_WRITE").with("detail", f.errorString().toStdString()).with("file", path.toStdString()));
        return;
    }
    setProperty("exportPath", path);
}

void MainWindow::cmdSpecCsv() {
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    if (!d->active().isSpecification()) return;
    auto csv = api_drawing::drawingsOf(s).specificationCsv(d->active().id());
    if (!csv) {
        feedback_->fail(csv.error());
        return;
    }
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    QString path = QFileDialog::getSaveFileName(this, QString::fromUtf8(txt("ui.spec.saveCsv")), QString::fromStdString(d->active().name()) + ".csv",
                                                "CSV (*.csv)", nullptr, opt);
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += ".csv";
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(QByteArray::fromStdString(*csv)) != qint64(csv->size())) {
        feedback_->fail(Error("IO_WRITE").with("detail", f.errorString().toStdString()).with("file", path.toStdString()));
        return;
    }
    setProperty("exportPath", path);
}

void MainWindow::updateExportActions() {
    updateAvailability();
}

void MainWindow::rebuildBaseViewMenu() {
    for (QMenu* menu : {baseViewMenu_, threeViewsMenu_}) {
        if (!menu) continue;
        for (QAction* old : menu->actions()) {
            menu->removeAction(old);
            old->deleteLater();
        }
    }
    const auto d = api::core(model_->session()).document().document;
    int k = 0;
    for (const auto& e : d->elements()) {
        ++k;
        if (e.isDrawing() || e.isSpecification()) continue;
        const QIcon icon = commandIcon(e.isAssembly() ? "assembly" : e.isBody() ? "body" : "part");
        QAction* a = baseViewMenu_->addAction(icon, QString::fromStdString(e.name()));
        a->setObjectName(QString("baseView_%1").arg(k));
        connect(a, &QAction::triggered, this, [this, id = e.id()] {
            if (drawingActive() && drawing::isCutPlan(api::core(model_->session()).document().document->active()) && !currentSheet_.empty()) {
                auto r = api_drawing::drawingsOf(model_->session()).addView(currentSheet_, api::Json{{"kind", "base"}, {"ref", {{"element", id}}}, {"orientation", "top"}});
                if (!r) feedback_->fail(r.error());
                else selectView(*r);
                return;
            }
            placeModel_ = id;
            placeFile_.clear();
            setDrawingTool(DrawingTool::PlaceBase);
        });
        if (!threeViewsMenu_) continue;
        QAction* t = threeViewsMenu_->addAction(icon, QString::fromStdString(e.name()));
        t->setObjectName(QString("threeViews_%1").arg(k));
        connect(t, &QAction::triggered, this, [this, id = e.id()] {
            placeModel_ = id;
            placeFile_.clear();
            setDrawingTool(DrawingTool::PlaceThree);
        });
    }
    QAction* bf = baseViewMenu_->addAction(txt("ui.common.fromFile"));
    bf->setObjectName("baseViewFromFile");
    connect(bf, &QAction::triggered, this, [this] { placeViewFromFile(DrawingTool::PlaceBase); });
    if (threeViewsMenu_) {
        QAction* tf = threeViewsMenu_->addAction(txt("ui.common.fromFile"));
        tf->setObjectName("threeViewsFromFile");
        connect(tf, &QAction::triggered, this, [this] { placeViewFromFile(DrawingTool::PlaceThree); });
        threeViewsMenu_->setToolTipsVisible(true);
    }
    baseViewMenu_->setToolTipsVisible(true);
    updateAvailability();
}

void MainWindow::placeViewFromFile(DrawingTool tool) {
    const auto self = api::core(model_->session()).path();
    if (!self) {
        feedback_->fail(Error("API_NO_PATH"));
        return;
    }
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    const QString path = QFileDialog::getOpenFileName(this, txt("ui.drawing.modelViewFromFile"), {}, txt("ui.common.construeDocumentConstrue"), nullptr, opt);
    if (path.isEmpty()) return;
    auto els = api_links::of(model_->session()).fileElements(path.toStdString());
    if (!els) {
        feedback_->fail(els.error(), FailDetails().onFile(path));
        return;
    }
    std::string element;
    if (els->size() == 1) {
        element = els->front().id;
    } else {
        QMenu menu(this);
        menu.setObjectName("viewFileMenu");
        for (const auto& e : *els) {
            QAction* a = menu.addAction(commandIcon(e.kind == "assembly" ? "assembly" : "part"), QString::fromStdString(e.name));
            a->setData(QString::fromStdString(e.id));
        }
        QAction* chosen = menu.exec(QCursor::pos());
        if (!chosen) return;
        element = chosen->data().toString().toStdString();
    }
    const QString dir = QFileInfo(QString::fromStdString(*self)).absolutePath();
    placeModel_ = element;
    placeFile_ = QDir(dir).relativeFilePath(path).toStdString();
    setDrawingTool(tool);
}

void MainWindow::cmdProjectedView() {
    if (!drawingActive()) return;
    if (const auto ctx = contextViews(); !ctx.empty()) {
        placeParent_ = ctx.front();
        setDrawingTool(DrawingTool::PlaceProjected);
    } else {
        setDrawingTool(DrawingTool::PickParent);
    }
}

void MainWindow::setDrawingTool(DrawingTool t) {
    if (t == DrawingTool::SectionStart || t == DrawingTool::None) {
        sectionEntsView_.clear();
        sectionHover_.reset();
    }
    if (t == DrawingTool::SectionStart || t == DrawingTool::LocalContour || t == DrawingTool::None) {
        toolPts_.clear();
        toolBinds_.clear();
    }
    drawingTool_ = t;
    if (t != DrawingTool::None && dims_) dims_->setActive(false);
    if (t != DrawingTool::None && texts_) texts_->setPlacing(false);
    if (t != DrawingTool::None && tables_) tables_->setPlacing(false);
    if (t != DrawingTool::None && cons_) cons_->setPlacing({});
    if (!statusHint_ || !drawingView_) return;
    switch (t) {
        case DrawingTool::PlaceBase:
        case DrawingTool::PlaceThree:
        case DrawingTool::PlaceProjected: setPrompt(text("ui.status.placeView")); break;
        case DrawingTool::PickParent:
        case DrawingTool::PickSectionParent:
        case DrawingTool::PickDetailParent: setPrompt(text("ui.status.pickParentView")); break;
        case DrawingTool::SectionStart: setPrompt(text("ui.status.sectionStart")); break;
        case DrawingTool::SectionEnd: setPrompt(text("ui.status.sectionEnd")); break;
        case DrawingTool::PlaceSection: setPrompt(text("ui.status.placeSection")); break;
        case DrawingTool::DetailCenter: setPrompt(text("ui.status.detailCenter")); break;
        case DrawingTool::DetailRadius: setPrompt(text("ui.status.detailRadius")); break;
        case DrawingTool::PlaceDetail: setPrompt(text("ui.status.placeDetail")); break;
        case DrawingTool::PickMarkFace: setPrompt(text("ui.status.pickMarkFace")); break;
        case DrawingTool::PickBalloonFace: setPrompt(text("ui.status.pickBalloonFace")); break;
        case DrawingTool::PickSignFace: setPrompt(text("ui.status.pickSignFace")); break;
        case DrawingTool::PickMassCenterView: setPrompt(text("ui.status.pickMassCenterView")); break;
        case DrawingTool::PickHoleFace: setPrompt(text("ui.status.pickHoleFace")); break;
        case DrawingTool::SectionStep: setPrompt(text(brokenInput_ ? "ui.status.brokenStep" : "ui.status.sectionStep")); break;
        case DrawingTool::PickLocalParent: setPrompt(text("ui.status.pickParentView")); break;
        case DrawingTool::LocalContour: setPrompt(text(clipInput_ ? "ui.status.clipContour" : "ui.status.localContour")); break;
        case DrawingTool::LocalDepth: setPrompt(text("ui.status.localDepth")); break;
        case DrawingTool::PickBreakParent: setPrompt(text("ui.status.pickParentView")); break;
        case DrawingTool::BreakStart: setPrompt(text("ui.status.breakStart")); break;
        case DrawingTool::BreakEnd: setPrompt(text("ui.status.breakEnd")); break;
        case DrawingTool::PickAuxParent: setPrompt(text("ui.status.pickParentView")); break;
        case DrawingTool::AuxRef: setPrompt(text("ui.status.auxRef")); break;
        case DrawingTool::PlaceAux: setPrompt(text("ui.status.placeAux")); break;
        case DrawingTool::PickFlatMark: setPrompt(text("ui.status.flatMarkPick")); break;
        case DrawingTool::None: setPrompt({}); break;
    }
    if (t == DrawingTool::None || t == DrawingTool::SectionStart || t == DrawingTool::DetailCenter || t == DrawingTool::LocalContour ||
        t == DrawingTool::BreakStart)
        drawingView_->setOverlay({});
    drawingView_->setSnapHint({}, Point2(0, 0));
    drawingView_->setToolActive(t != DrawingTool::None);
    drawingView_->widget()->setCursor(t == DrawingTool::None ? Qt::ArrowCursor : Qt::CrossCursor);
}

void MainWindow::cmdDrawingMeasure() {
    if (!drawingActive()) return;
    const bool on = !dims_->measuring();
    if (on) {
        setDrawingTool(DrawingTool::None);
        texts_->setPlacing(false);
        tables_->setPlacing(false);
        cons_->setPlacing({});
        sheetMeasureElement_ = api::core(model_->session()).document().document->active().id();
    }
    dims_->setMeasuring(on);
    if (auto* b = buttons_["drawingMeasure"]) b->setChecked(dims_->measuring());
}

void MainWindow::refreshSheetMeasure() {
    if (!dims_) return;
    if (!dims_->measuring()) {
        if (sheetMeasure_) sheetMeasure_->widget()->hide();
        return;
    }
    if (!sheetMeasure_) {
        sheetMeasure_ = app_features::createSheetMeasurePanel(*model_, drawingView_->widget());
        connect(sheetMeasure_->closeButton(), &QToolButton::clicked, this, [this] { dims_->setMeasuring(false); });
    }
    const auto picks = dims_->measurePicks();
    std::vector<doc::DimensionRef> refs;
    for (const auto& p : picks) refs.push_back(p.ref);
    sheetMeasure_->showFor(currentSheet_, picks.empty() ? std::string() : picks.front().view, refs);
}

void MainWindow::cmdDimensionGroup(const std::string& kind) {
    if (!drawingActive() || !dims_) return;
    setDrawingTool(DrawingTool::None);
    dims_->setGroupMode(kind);
    if (auto* b = buttons_["drawingDimension"]) b->setChecked(true);
}

void MainWindow::cmdDrawingSelect() {
    if (!drawingActive()) return;
    setDrawingTool(DrawingTool::None);
    if (dims_) dims_->setActive(false);
    if (auto* b = buttons_["drawingDimension"]) b->setChecked(false);
    if (texts_) texts_->setPlacing(false);
    if (tables_) tables_->setPlacing(false);
    if (cons_) cons_->setPlacing({});
    drawingView_->setSnapHint({}, Point2(0, 0));
    drawingView_->widget()->setCursor(Qt::ArrowCursor);
    drawingView_->widget()->update();
}

void MainWindow::cmdSectionView(bool detail) {
    if (!drawingActive()) return;
    steppedInput_ = false;
    brokenInput_ = false;
    if (const auto ctx = contextViews(); !ctx.empty()) {
        placeParent_ = ctx.front();
        setDrawingTool(detail ? DrawingTool::DetailCenter : DrawingTool::SectionStart);
    } else {
        setDrawingTool(detail ? DrawingTool::PickDetailParent : DrawingTool::PickSectionParent);
    }
}

void MainWindow::cmdSteppedSection() {
    if (!drawingActive()) return;
    cmdSectionView(false);
    steppedInput_ = true;
}

void MainWindow::cmdBrokenSection() {
    if (!drawingActive()) return;
    cmdSectionView(false);
    steppedInput_ = true;
    brokenInput_ = true;
}

void MainWindow::cmdLocalSection() {
    if (!drawingActive()) return;
    steppedInput_ = false;
    clipInput_ = false;
    if (!selectedView().empty()) {
        placeParent_ = selectedView();
        setDrawingTool(DrawingTool::LocalContour);
    } else {
        setDrawingTool(DrawingTool::PickLocalParent);
    }
}

void MainWindow::cmdAuxView() {
    if (!drawingActive()) return;
    steppedInput_ = false;
    clipInput_ = false;
    if (!selectedView().empty()) {
        placeParent_ = selectedView();
        setDrawingTool(DrawingTool::AuxRef);
    } else {
        setDrawingTool(DrawingTool::PickAuxParent);
    }
}

void MainWindow::cmdLocalView() {
    if (!drawingActive()) return;
    cmdLocalSection();
    clipInput_ = true;
    if (drawingTool_ == DrawingTool::LocalContour) setPrompt(text("ui.status.clipContour"));
}

void MainWindow::cmdViewBreak() {
    if (!drawingActive()) return;
    steppedInput_ = false;
    clipInput_ = false;
    if (!selectedView().empty()) {
        placeParent_ = selectedView();
        setDrawingTool(DrawingTool::BreakStart);
    } else {
        setDrawingTool(DrawingTool::PickBreakParent);
    }
}

void MainWindow::addViewBreak(const Point2& a, const Point2& b) {
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const int si = d->active().sheetIndex(currentSheet_);
    setDrawingTool(DrawingTool::None);
    if (si < 0) return;
    const doc::Sheet& sh = d->active().sheets()[size_t(si)];
    const int vi = sh.viewIndex(placeParent_);
    const auto& pls = drawingView_->graphics().placements;
    const auto pl = std::find_if(pls.begin(), pls.end(), [&](const drawing::ViewPlacement& p) { return p.view == placeParent_; });
    if (vi < 0 || pl == pls.end()) return;
    const bool alongX = std::abs(b.x() - a.x()) >= std::abs(b.y() - a.y());
    const int ax = alongX ? 0 : 1;
    const Point2 qa = pl->toView(a), qb = pl->toView(b);
    api::Json list = api::Json::array();
    const api::Json old = api_drawing::drawingsOf(s).viewDefinition(placeParent_);
    if (old.contains("breaks")) list = old["breaks"];
    list.push_back(api::Json{{"dir", alongX ? "x" : "y"}, {"from", std::min(qa[ax], qb[ax])}, {"to", std::max(qa[ax], qb[ax])}});
    if (auto r = api_drawing::drawingsOf(s).updateView(placeParent_, api::Json{{"breaks", list}}); !r) feedback_->fail(r.error());
    else selectView(placeParent_);
}

Point2 MainWindow::steppedPoint(const Point2& at) const {
    if (toolPts_.size() < 2 || brokenInput_)
        return drawingView_->angleSnapHeld() && !toolPts_.empty() ? drawing::snapDirection(toolPts_.back(), at) : at;
    const Point2 d = (toolPts_[1] - toolPts_[0]).normalized(), sd(d.y(), -d.x()), last = toolPts_.back();
    if ((toolPts_.size() - 1) % 2 == 1) return last + (at - last).dot(sd) * sd;
    return last + std::max(0.0, (at - last).dot(d)) * d;
}

bool MainWindow::drawingEnter() {
    if (!drawingActive()) return false;
    switch (drawingTool_) {
        case DrawingTool::SectionStep: {
            const size_t n = toolPts_.size();
            if (n < 2 || n % 2 != 0) {
                showToast(text("ui.status.sectionStep"), true);
                return true;
            }
            toolPt1_ = toolPts_[0];
            toolPt2_ = toolPts_[1];
            setDrawingTool(DrawingTool::PlaceSection);
            updateToolOverlay(toolPts_.back());
            return true;
        }
        case DrawingTool::LocalContour:
            if (toolPts_.size() < 3) {
                showToast(text("ui.status.localContour"), true);
                return true;
            }
            if (clipInput_) {
                const auto& pls = drawingView_->graphics().placements;
                const auto pl = std::find_if(pls.begin(), pls.end(), [&](const drawing::ViewPlacement& p) { return p.view == placeParent_; });
                const std::vector<Point2> pts = toolPts_;
                const std::string viewId = placeParent_;
                setDrawingTool(DrawingTool::None);
                if (pl == pls.end()) return true;
                api::Json c = api::Json::array();
                for (const auto& q : pts) {
                    const Point2 v = pl->toView(q);
                    c.push_back(api::Json::array({v.x(), v.y()}));
                }
                applyViewField(viewId, api::Json{{"clip", c}});
                return true;
            }
            setDrawingTool(DrawingTool::LocalDepth);
            updateToolOverlay(toolPts_.back());
            return true;
        case DrawingTool::LocalDepth: addLocalSection(0); return true;
        default: return false;
    }
}

void MainWindow::addLocalSection(double offset) {
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const int si = d->active().sheetIndex(currentSheet_);
    const std::vector<Point2> pts = toolPts_;
    setDrawingTool(DrawingTool::None);
    if (si < 0) return;
    const doc::Sheet& sh = d->active().sheets()[size_t(si)];
    const int vi = sh.viewIndex(placeParent_);
    const auto& pls = drawingView_->graphics().placements;
    const auto pl = std::find_if(pls.begin(), pls.end(), [&](const drawing::ViewPlacement& p) { return p.view == placeParent_; });
    if (vi < 0 || pl == pls.end()) return;
    api::Json list = api::Json::array();
    const api::Json old = api_drawing::drawingsOf(s).viewDefinition(placeParent_);
    if (old.contains("localSections")) list = old["localSections"];
    api::Json contour = api::Json::array();
    for (const auto& q : pts) {
        const Point2 v = pl->toView(q);
        contour.push_back(api::Json::array({v.x(), v.y()}));
    }
    api::Json e{{"contour", contour}};
    if (offset != 0) e["offset"] = offset;
    list.push_back(e);
    if (auto r = api_drawing::drawingsOf(s).updateView(placeParent_, api::Json{{"localSections", list}}); !r) feedback_->fail(r.error());
    else selectView(placeParent_);
}

std::optional<MainWindow::SectionSnap> MainWindow::sectionSnapAt(const Point2& at, bool infer) {
    if (placeParent_.empty() || currentSheet_.empty()) return std::nullopt;
    if (drawingView_->noSnapHeld()) return std::nullopt;
    if (sectionEntsView_ != placeParent_) {
        auto r = api_drawing::drawingsOf(model_->session()).viewEntities(currentSheet_, placeParent_);
        sectionEnts_ = r ? std::move(*r) : std::vector<drawing::ViewEntity>();
        sectionEntsView_ = placeParent_;
    }
    const double z = std::max(1e-9, drawingView_->zoom());
    const double ptTol = PICK_POINT_PX / z, crvTol = PICK_CURVE_PX / z;
    using K = drawing::ViewEntity::Kind;
    auto segDist = [](const Point2& a, const Point2& b, const Point2& p, double& t) {
        const Point2 ab = b - a;
        t = ab.squaredNorm() > 0 ? std::clamp((p - a).dot(ab) / ab.squaredNorm(), 0.0, 1.0) : 0.0;
        return (a + t * ab - p).norm();
    };
    auto decorate = [](SectionSnap& s) {
        if (s.kind == "edge") s.bind = api::Json{{"edge", s.name}, {"at", s.param}};
        else if (s.kind != "axis") s.bind = api::Json{{s.kind, s.name}};
        s.hints = {s.kind == "vertex" ? "ui.snap.vertex"
                   : s.kind == "center" ? "ui.snap.center"
                   : s.kind == "mid"    ? "ui.snap.mid"
                   : s.kind == "axis"   ? "ui.snap.axis"
                                        : "ui.snap.onLine"};
    };
    std::vector<sheetsnap::Source> src;
    std::vector<sheetsnap::Segment> segs;
    const auto entered = enteredPoints();
    for (size_t i = 0; i < sectionEnts_.size(); ++i) {
        const auto& e = sectionEnts_[i];
        if (e.kind == K::Point && (e.ref == "vertex" || e.ref == "center")) src.push_back({e.a, int(i)});
        if (e.kind == K::Line && e.ref == "edge") {
            src.push_back({Point2((e.a + e.b) / 2), int(i)});
            segs.push_back({e.a, e.b, int(i)});
        }
    }
    for (size_t k = 0; k < entered.size(); ++k) src.push_back({entered[k].first, -2 - int(k)});
    auto sourceBind = [&](int tag, const char* coord) -> api::Json {
        if (tag >= 0) {
            const auto& e = sectionEnts_[size_t(tag)];
            return e.kind == K::Point ? api::Json{{e.ref, e.name}} : api::Json{{"mid", e.name}};
        }
        const api::Json& b = entered[size_t(-2 - tag)].second;
        if (b.is_object() && !b.contains("x") && !b.contains("y")) return b;
        if (b.is_object() && b.contains(coord)) return b[coord];
        return nullptr;
    };
    auto guideLine = [](const sheetsnap::Guide& g, const Point2& p) { return std::pair{g.from, p}; };
    std::optional<SectionSnap> best;
    double bestD = 0;
    auto coincide = [](const SectionSnap& a, const SectionSnap& b) {
        const bool la = a.kind == "axis" || a.kind == "edge", lb = b.kind == "axis" || b.kind == "edge";
        if (!la && !lb) return (a.at - b.at).norm() <= drawing::DIM_PICK_TIE;
        if (la != lb) return false;
        const Point2 ta = (a.b - a.a).normalized(), tb = (b.b - b.a).normalized();
        return std::abs(ta.x() * tb.y() - ta.y() * tb.x()) <= 1e-9;
    };
    int bestSeg = -1;
    auto offer = [&](SectionSnap s, double d, bool axial, int seg = -1) {
        const bool tie = best && std::abs(d - bestD) <= drawing::DIM_PICK_TIE;
        const bool bestAxial = best && (best->kind == "center" || best->kind == "axis");
        const bool mixed = tie && axial != bestAxial;
        if (!best || d < bestD - drawing::DIM_PICK_TIE || (mixed && (coincide(s, *best) ? axial : !axial))) best = std::move(s), bestD = d, bestSeg = seg;
    };
    auto snapOf = [](const std::string& kind, const std::string& name, const Point2& at, const Point2& a = Point2(0, 0),
                     const Point2& b = Point2(0, 0), double param = 0.5) {
        SectionSnap s;
        s.kind = kind, s.name = name, s.at = at, s.a = a, s.b = b, s.param = param;
        return s;
    };
    for (const auto& e : sectionEnts_) {
        if (e.kind == K::Point && (e.ref == "vertex" || e.ref == "center")) {
            const double d = (e.a - at).norm();
            if (d <= ptTol) offer(snapOf(e.ref, e.name, e.a), d, e.ref == "center");
        } else if (e.kind == K::Line && e.ref == "edge") {
            const Point2 m = (e.a + e.b) / 2;
            const double d = (m - at).norm();
            if (d <= ptTol) offer(snapOf("mid", e.name, m, e.a, e.b), d, false);
        }
    }
    if (best) {
        decorate(*best);
        return best;
    }
    for (size_t i = 0; i < sectionEnts_.size(); ++i) {
        const auto& e = sectionEnts_[i];
        if (e.kind != K::Line || (e.ref != "edge" && e.ref != "axis")) continue;
        double t = 0;
        const double d = segDist(e.a, e.b, at, t);
        if (d > crvTol) continue;
        SectionSnap s = snapOf(e.ref, e.name, Point2(e.a + t * (e.b - e.a)), e.a, e.b, t);
        offer(std::move(s), d, e.ref == "axis", int(i));
    }
    if (best) {
        decorate(*best);
        if (best->kind == "edge" && infer)
            if (const auto on = sheetsnap::guideOnSegment(best->a, best->b, best->at, src, segs, bestSeg, ptTol)) {
                best->at = on->point;
                best->param = on->share;
                best->bind["at"] = on->share;
                best->hints.push_back(sheetsnap::guideHintKey(on->guide.kind));
                best->guides.push_back(guideLine(on->guide, on->point));
            }
        return best;
    }
    if (!infer) return std::nullopt;
    const auto inf = sheetsnap::inferAt(src, segs, at, ptTol);
    if (!inf) return std::nullopt;
    SectionSnap g;
    g.kind = "guide";
    g.at = inf->point;
    api::Json coords = api::Json::object();
    for (const auto& gd : inf->guides) {
        g.hints.push_back(sheetsnap::guideHintKey(gd.kind));
        g.guides.push_back(guideLine(gd, inf->point));
        if (gd.kind == sheetsnap::GuideKind::Extension) {
            const auto& e = sectionEnts_[size_t(gd.tag)];
            g.bind = api::Json{{"edge", e.name}, {"at", gd.at}};
            g.name = e.name, g.a = e.a, g.b = e.b, g.param = gd.at;
        } else if (auto b = sourceBind(gd.tag, sheetsnap::guideCoord(gd.kind)); !b.is_null()) {
            coords[sheetsnap::guideCoord(gd.kind)] = b;
        }
    }
    if (g.bind.is_null() && !coords.empty()) g.bind = coords;
    return g;
}

std::vector<std::pair<Point2, api::Json>> MainWindow::enteredPoints() const {
    std::vector<std::pair<Point2, api::Json>> out;
    if (drawingTool_ == DrawingTool::SectionEnd) out.emplace_back(toolPt1_, sectionSnap1_ ? sectionSnap1_->bind : api::Json());
    if (drawingTool_ == DrawingTool::SectionStep)
        for (size_t k = 0; k < toolPts_.size(); ++k) out.emplace_back(toolPts_[k], k < toolBinds_.size() ? toolBinds_[k] : api::Json());
    return out;
}

MainWindow::SectionSnap MainWindow::steppedSnap(const Point2& at) {
    SectionSnap r;
    r.kind = "free";
    r.at = steppedPoint(at);
    if (toolPts_.empty() || drawingView_->angleSnapHeld() || drawingView_->noSnapHeld()) return r;
    if (toolPts_.size() < 2 || brokenInput_) {
        if (auto s = sectionSnapAt(at); s && s->kind != "axis") return *s;
        return r;
    }
    const Point2 last = toolPts_.back();
    if ((r.at - last).norm() < 1e-9) return r;
    const Point2 dir = (r.at - last).normalized();
    std::vector<sheetsnap::Source> vertices, sources;
    std::vector<sheetsnap::Segment> segs;
    using K = drawing::ViewEntity::Kind;
    if (sectionEntsView_ != placeParent_) sectionSnapAt(at);
    for (size_t i = 0; i < sectionEnts_.size(); ++i) {
        const auto& e = sectionEnts_[i];
        if (e.kind == K::Point && (e.ref == "vertex" || e.ref == "center")) {
            vertices.push_back({e.a, int(i)});
            sources.push_back({e.a, int(i)});
        }
        if (e.kind == K::Line && e.ref == "edge") {
            sources.push_back({Point2((e.a + e.b) / 2), int(i)});
            segs.push_back({e.a, e.b, int(i)});
        }
    }
    for (size_t k = 0; k + 1 < toolPts_.size(); ++k) sources.push_back({toolPts_[k], -2 - int(k)});
    const double ptTol = PICK_POINT_PX / std::max(1e-9, drawingView_->zoom());
    const auto hit = sheetsnap::onRay(last, dir, r.at, vertices, sources, segs, ptTol);
    if (!hit) return r;
    r.at = hit->point;
    using RK = sheetsnap::RayHit::Kind;
    const std::string axis = sheetsnap::rayAxis(dir);
    auto elementBind = [&](int tag) -> api::Json {
        if (tag >= 0) {
            const auto& e = sectionEnts_[size_t(tag)];
            return e.kind == K::Point ? api::Json{{e.ref, e.name}} : api::Json{{"mid", e.name}};
        }
        const size_t k = size_t(-2 - tag);
        const api::Json& b = k < toolBinds_.size() ? toolBinds_[k] : api::Json();
        if (b.is_object() && !b.contains("x") && !b.contains("y")) return b;
        if (b.is_object() && !axis.empty() && b.contains(axis)) return b[axis];
        return nullptr;
    };
    switch (hit->kind) {
        case RK::Vertex: {
            const auto& e = sectionEnts_[size_t(hit->tag)];
            r.kind = e.ref, r.name = e.name;
            const bool on = (e.a - r.at).norm() <= 1e-9;
            if (on) r.bind = api::Json{{e.ref, e.name}};
            else if (!axis.empty()) r.bind = api::Json{{axis, api::Json{{e.ref, e.name}}}};
            r.hints = {e.ref == "center" ? "ui.snap.center" : "ui.snap.vertex"};
            break;
        }
        case RK::Projection: {
            r.kind = "guide";
            r.hints = {axis == "x" ? "ui.snap.vertical" : axis == "y" ? "ui.snap.horizontal" : "ui.snap.projection"};
            const Point2 from = hit->tag >= 0 ? (sectionEnts_[size_t(hit->tag)].kind == K::Point
                                                     ? sectionEnts_[size_t(hit->tag)].a
                                                     : Point2((sectionEnts_[size_t(hit->tag)].a + sectionEnts_[size_t(hit->tag)].b) / 2))
                                              : toolPts_[size_t(-2 - hit->tag)];
            r.guides.push_back({from, r.at});
            if (!axis.empty())
                if (auto b = elementBind(hit->tag); !b.is_null()) r.bind = api::Json{{axis, b}};
            break;
        }
        case RK::Line:
        case RK::Extension: {
            const auto& e = sectionEnts_[size_t(hit->tag)];
            r.kind = "edge", r.name = e.name, r.a = e.a, r.b = e.b, r.param = hit->at;
            r.bind = api::Json{{"edge", e.name}, {"at", hit->at}};
            r.hints = {hit->kind == RK::Line ? "ui.snap.onLine" : "ui.snap.extension"};
            if (hit->kind == RK::Extension) r.guides.push_back({hit->at < 0 ? e.a : e.b, r.at});
            break;
        }
    }
    return r;
}

void MainWindow::showSectionSnap(const std::optional<SectionSnap>& s, const Point2& cursor, std::vector<drawing::Primitive>& o) {
    QString hint;
    if (s) {
        drawing::Primitive h;
        h.role = "hover";
        if ((s->kind == "axis" || s->kind == "edge") && s->param >= 0 && s->param <= 1) {
            h.kind = drawing::PrimitiveKind::Line;
            h.points = {s->a, s->b};
            o.push_back(h);
        }
        h.kind = drawing::PrimitiveKind::Circle;
        h.center = s->at;
        h.radius = 0.8;
        o.push_back(h);
        for (const auto& [a, b] : s->guides) {
            drawing::Primitive g;
            g.role = "hover";
            g.lineType = drawing::LineType::Dashed;
            g.kind = drawing::PrimitiveKind::Line;
            g.points = {a, b};
            o.push_back(g);
        }
        for (const auto& k : s->hints) hint += (hint.isEmpty() ? QString() : QString(" · ")) + text(k.c_str());
    }
    drawingView_->setSnapHint(hint.toStdString(), cursor);
}

namespace {

std::optional<api_drawing::PartPick> balloonPartAt(api::Session& s, const std::string& sheet, const std::string& view, const Point2& at) {
    if (view.empty()) return std::nullopt;
    auto r = api_drawing::drawingsOf(s).partAt(sheet, at, view);
    return r ? *r : std::nullopt;
}

}

void MainWindow::updateToolOverlay(const Point2& cursor) {
    std::vector<drawing::Primitive> o;
    auto line = [&](const Point2& a, const Point2& b) {
        drawing::Primitive p;
        p.kind = drawing::PrimitiveKind::Line;
        p.points = {a, b};
        o.push_back(p);
    };
    auto circle = [&](const Point2& c, double r) {
        drawing::Primitive p;
        p.kind = drawing::PrimitiveKind::Circle;
        p.center = c;
        p.radius = r;
        o.push_back(p);
    };
    if (drawingTool_ == DrawingTool::SectionStart || drawingTool_ == DrawingTool::SectionEnd || drawingTool_ == DrawingTool::DetailCenter) {
        const bool angle = drawingTool_ == DrawingTool::SectionEnd && drawingView_->angleSnapHeld();
        sectionHover_ = angle ? std::nullopt : sectionSnapAt(cursor, drawingTool_ != DrawingTool::DetailCenter);
        if (drawingTool_ == DrawingTool::DetailCenter && sectionHover_ && sectionHover_->kind == "axis") sectionHover_.reset();
        showSectionSnap(sectionHover_, cursor, o);
        if (drawingTool_ == DrawingTool::SectionStart || drawingTool_ == DrawingTool::DetailCenter) {
            drawingView_->setOverlay(std::move(o));
            return;
        }
    }
    switch (drawingTool_) {
        case DrawingTool::SectionEnd:
            line(toolPt1_, drawingView_->angleSnapHeld()                         ? drawing::snapDirection(toolPt1_, cursor)
                           : sectionHover_ && sectionHover_->kind != "axis" ? sectionHover_->at
                                                                             : cursor);
            break;
        case DrawingTool::PlaceSection:
            if (steppedInput_ && toolPts_.size() >= 3)
                for (size_t i = 0; i + 1 < toolPts_.size(); ++i) line(toolPts_[i], toolPts_[i + 1]);
            else
                line(toolPt1_, toolPt2_);
            break;
        case DrawingTool::DetailRadius: circle(toolPt1_, (cursor - toolPt1_).norm()); break;
        case DrawingTool::PlaceDetail: circle(toolPt1_, (toolPt2_ - toolPt1_).norm()); break;
        case DrawingTool::BreakEnd: {
            const auto box = drawingView_->viewRect(placeParent_);
            const bool alongX = std::abs(cursor.x() - toolPt1_.x()) >= std::abs(cursor.y() - toolPt1_.y());
            for (const Point2& q : {toolPt1_, cursor}) {
                if (alongX) line(Point2(q.x(), box.min().y()), Point2(q.x(), box.max().y()));
                else line(Point2(box.min().x(), q.y()), Point2(box.max().x(), q.y()));
            }
            break;
        }
        case DrawingTool::SectionStep:
        case DrawingTool::LocalContour:
        case DrawingTool::LocalDepth: {
            std::vector<Point2> pts = toolPts_;
            if (drawingTool_ == DrawingTool::SectionStep) {
                const SectionSnap sn = steppedSnap(cursor);
                pts.push_back(sn.at);
                showSectionSnap(sn.kind == "free" ? std::nullopt : std::optional(sn), cursor, o);
            }
            if (drawingTool_ == DrawingTool::LocalContour) pts.push_back(cursor);
            for (size_t i = 0; i + 1 < pts.size(); ++i) line(pts[i], pts[i + 1]);
            if (drawingTool_ != DrawingTool::SectionStep && pts.size() >= 3) line(pts.back(), pts.front());
            break;
        }
        case DrawingTool::PickBalloonFace:
            if (const auto f = dims_->faceAt(cursor)) {
                const auto p = balloonPartAt(model_->session(), currentSheet_, f->first, cursor);
                const bool same = p && !p->instance.empty() && f->second.rfind(p->instance + "/", 0) == 0;
                o = dims_->partLines(f->first, same ? p->instance : std::string(), f->second);
            }
            else if (const auto p = balloonPartAt(model_->session(), currentSheet_, drawingView_->viewAt(cursor), cursor)) o = dims_->partLines(p->view, p->instance, p->source);
            break;
        default: return;
    }
    drawingView_->setOverlay(std::move(o));
}

void MainWindow::sectionToolClick(const Point2& at) {
    constexpr double MIN_PICK_MM = 0.5;
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const int si = d->active().sheetIndex(currentSheet_);
    if (si < 0) return;
    const doc::Sheet& sh = d->active().sheets()[size_t(si)];
    const auto& pls = drawingView_->graphics().placements;
    const auto pl = std::find_if(pls.begin(), pls.end(), [&](const drawing::ViewPlacement& p) { return p.view == placeParent_; });
    auto toView = [&](const Point2& q) { return pl->toView(q); };
    switch (drawingTool_) {
        case DrawingTool::PickSectionParent:
        case DrawingTool::PickDetailParent:
        case DrawingTool::PickLocalParent: {
            const std::string v = drawingView_->viewAt(at);
            if (v.empty()) return;
            const bool detail = drawingTool_ == DrawingTool::PickDetailParent, local = drawingTool_ == DrawingTool::PickLocalParent;
            selectView(v);
            placeParent_ = v;
            setDrawingTool(local ? DrawingTool::LocalContour : detail ? DrawingTool::DetailCenter : DrawingTool::SectionStart);
            return;
        }
        case DrawingTool::PickAuxParent: {
            const std::string v = drawingView_->viewAt(at);
            if (v.empty()) return;
            selectView(v);
            placeParent_ = v;
            setDrawingTool(DrawingTool::AuxRef);
            return;
        }
        case DrawingTool::AuxRef: {
            auxFace_.clear();
            auxEdge_.clear();
            if (const auto f = dims_->faceAt(at); f && f->first == placeParent_) auxFace_ = f->second;
            else if (const auto e = sectionSnapAt(at); e && (e->kind == "edge" || e->kind == "mid")) auxEdge_ = e->name;
            if (auxFace_.empty() && auxEdge_.empty()) {
                showToast(text("ui.status.auxRef"), true);
                return;
            }
            setDrawingTool(DrawingTool::PlaceAux);
            return;
        }
        case DrawingTool::PlaceAux: {
            setDrawingTool(DrawingTool::None);
            api::Json def{{"kind", "auxiliary"}, {"parent", placeParent_}, {"position", api::Json::array({at.x(), at.y()})}};
            if (!auxFace_.empty()) def["face"] = auxFace_;
            else def["edge"] = auxEdge_;
            auto r = api_drawing::drawingsOf(s).addView(currentSheet_, def);
            if (!r) feedback_->fail(r.error());
            else selectView(*r);
            return;
        }
        case DrawingTool::PickBreakParent: {
            const std::string v = drawingView_->viewAt(at);
            if (v.empty()) return;
            selectView(v);
            placeParent_ = v;
            setDrawingTool(DrawingTool::BreakStart);
            return;
        }
        case DrawingTool::BreakStart:
            if (pl == pls.end()) return;
            toolPt1_ = at;
            setDrawingTool(DrawingTool::BreakEnd);
            updateToolOverlay(at);
            return;
        case DrawingTool::BreakEnd:
            if (pl == pls.end() || std::max(std::abs(at.x() - toolPt1_.x()), std::abs(at.y() - toolPt1_.y())) < MIN_PICK_MM) return;
            addViewBreak(toolPt1_, at);
            return;
        case DrawingTool::LocalContour:
            if (pl == pls.end()) return;
            if (!toolPts_.empty() && (at - toolPts_.back()).norm() < MIN_PICK_MM) return;
            toolPts_.push_back(at);
            updateToolOverlay(at);
            return;
        case DrawingTool::LocalDepth: {
            const std::string other = drawingView_->viewAt(at);
            if (other.empty() || other == placeParent_) {
                showToast(text("ui.status.localDepth"), true);
                return;
            }
            const auto off = api_drawing::drawingsOf(s).localSectionOffset(currentSheet_, placeParent_, other, at);
            if (!off) {
                showToast(text("ui.drawing.localDepthBadView"), true);
                return;
            }
            addLocalSection(*off);
            return;
        }
        case DrawingTool::SectionStep: {
            const SectionSnap sn = steppedSnap(at);
            const Point2 q = sn.at;
            if ((q - toolPts_.back()).norm() < MIN_PICK_MM) return;
            toolPts_.push_back(q);
            toolBinds_.push_back(sn.bind);
            if (brokenInput_ && toolPts_.size() == 3) {
                toolPt1_ = toolPts_[0];
                toolPt2_ = toolPts_[1];
                setDrawingTool(DrawingTool::PlaceSection);
            }
            updateToolOverlay(at);
            return;
        }
        case DrawingTool::SectionStart:
        case DrawingTool::DetailCenter:
            if (pl == pls.end()) return;
            toolPt1_ = at;
            if (drawingTool_ == DrawingTool::SectionStart && steppedInput_) {
                const auto snap = sectionSnapAt(at);
                setDrawingTool(DrawingTool::SectionStep);
                const bool bound = snap && snap->kind != "axis";
                toolPts_ = {bound ? snap->at : at};
                toolBinds_ = {bound ? snap->bind : api::Json()};
                updateToolOverlay(at);
                return;
            }
            if (drawingTool_ == DrawingTool::SectionStart) {
                sectionSnap1_ = sectionSnapAt(at);
                sectionSnap2_.reset();
                if (sectionSnap1_ && sectionSnap1_->kind == "axis") {
                    const Point2 d = (sectionSnap1_->b - sectionSnap1_->a).normalized();
                    toolPt1_ = sectionSnap1_->a - drawing::SECTION_BIND_OVERSHOOT_MM * d;
                    toolPt2_ = sectionSnap1_->b + drawing::SECTION_BIND_OVERSHOOT_MM * d;
                    setDrawingTool(DrawingTool::PlaceSection);
                    updateToolOverlay(at);
                    return;
                }
                if (sectionSnap1_) toolPt1_ = sectionSnap1_->at;
            } else {
                sectionSnap1_ = sectionSnapAt(at, false);
                if (sectionSnap1_ && sectionSnap1_->kind == "axis") sectionSnap1_.reset();
                if (sectionSnap1_) toolPt1_ = sectionSnap1_->at;
            }
            setDrawingTool(drawingTool_ == DrawingTool::SectionStart ? DrawingTool::SectionEnd : DrawingTool::DetailRadius);
            updateToolOverlay(at);
            return;
        case DrawingTool::SectionEnd:
        case DrawingTool::DetailRadius: {
            Point2 end = at;
            if (drawingTool_ == DrawingTool::SectionEnd && drawingView_->angleSnapHeld()) {
                sectionSnap2_.reset();
                end = drawing::snapDirection(toolPt1_, at);
            } else if (drawingTool_ == DrawingTool::SectionEnd) {
                sectionSnap2_ = sectionSnapAt(at);
                if (sectionSnap2_ && sectionSnap2_->kind == "axis") sectionSnap2_.reset();
                if (sectionSnap2_) end = sectionSnap2_->at;
            }
            if ((end - toolPt1_).norm() < MIN_PICK_MM) return;
            toolPt2_ = end;
            {
                std::string hit;
                bool keep = false;
                for (const auto& p : pls) {
                    const auto box = drawingView_->viewRect(p.view);
                    const bool h = drawingTool_ == DrawingTool::SectionEnd ? segmentHitsBox(toolPt1_, end, box) : box.contains(toolPt1_);
                    if (!h) continue;
                    if (p.view == placeParent_) keep = true;
                    hit = p.view;
                }
                if (!keep && !hit.empty() && hit != placeParent_) {
                    placeParent_ = hit;
                    drawingView_->setSelectedView(hit);
                    drawingView_->widget()->update();
                }
            }
            setDrawingTool(drawingTool_ == DrawingTool::SectionEnd ? DrawingTool::PlaceSection : DrawingTool::PlaceDetail);
            updateToolOverlay(at);
            return;
        }
        case DrawingTool::PlaceSection: {
            if (pl == pls.end()) return;
            const std::vector<Point2> stepPts = steppedInput_ ? toolPts_ : std::vector<Point2>();
            const std::vector<api::Json> stepBinds = steppedInput_ ? toolBinds_ : std::vector<api::Json>();
            setDrawingTool(DrawingTool::None);
            const Point2 dd = (toolPt2_ - toolPt1_).normalized();
            Point2 sd(dd.y(), -dd.x());
            const bool flip = (at - (toolPt1_ + toolPt2_) / 2).dot(sd) < 0;
            if (flip) sd = -sd;
            const Point2 q = drawing::effectiveViewPosition(sh, placeParent_).value_or(at);
            const Point2 pos = q + (at - q).dot(sd) * sd;
            const Point2 a = toView(toolPt1_), b = toView(toolPt2_);
            api::Json def{{"kind", "section"}, {"parent", placeParent_},
                          {"line", api::Json::array({api::Json::array({a.x(), a.y()}), api::Json::array({b.x(), b.y()})})},
                          {"position", api::Json::array({pos.x(), pos.y()})}};
            if (flip) def["flip"] = true;
            if (stepPts.size() >= 3) {
                api::Json path = api::Json::array();
                for (const auto& q : stepPts) {
                    const Point2 v = toView(q);
                    path.push_back(api::Json::array({v.x(), v.y()}));
                }
                def["path"] = path;
                if (stepBinds.size() == stepPts.size() &&
                    std::any_of(stepBinds.begin(), stepBinds.end(), [](const api::Json& b) { return !b.is_null(); }))
                    def["pathBind"] = api::Json(stepBinds);
            } else
            if (sectionSnap1_ && sectionSnap1_->kind == "axis") {
                def["lineBind"] = api::Json{{"axis", sectionSnap1_->name}};
            } else {
                api::Json pts = api::Json::array();
                for (const auto& [snap, t] : {std::pair{&sectionSnap1_, 0.0}, std::pair{&sectionSnap2_, 1.0}}) {
                    if (!*snap || !(*snap)->bind.is_object()) continue;
                    api::Json p = (*snap)->bind;
                    p["t"] = t;
                    pts.push_back(p);
                }
                if (!pts.empty()) def["lineBind"] = api::Json{{"points", pts}};
            }
            sectionSnap1_.reset();
            sectionSnap2_.reset();
            auto r = api_drawing::drawingsOf(s).addView(currentSheet_, def);
            if (!r) feedback_->fail(r.error());
            else selectView(*r);
            return;
        }
        case DrawingTool::PlaceDetail: {
            if (pl == pls.end()) return;
            setDrawingTool(DrawingTool::None);
            const std::string scale = drawing::detailScale(pl->scale);
            const Point2 c = toView(toolPt1_);
            const double radius = (toolPt2_ - toolPt1_).norm() / pl->scale;
            api::Json def{{"kind", "detail"}, {"parent", placeParent_}, {"center", api::Json::array({c.x(), c.y()})},
                          {"radius", radius}, {"scale", scale}, {"position", api::Json::array({at.x(), at.y()})}};
            if (sectionSnap1_) {
                api::Json b{{sectionSnap1_->kind, sectionSnap1_->name}};
                if (sectionSnap1_->kind == "edge") b["at"] = sectionSnap1_->param;
                def["centerBind"] = b;
            }
            sectionSnap1_.reset();
            auto r = api_drawing::drawingsOf(s).addView(currentSheet_, def);
            if (!r) feedback_->fail(r.error());
            else selectView(*r);
            return;
        }
        default: return;
    }
}

void MainWindow::sheetClicked(const Point2& at) {
    if (!drawingActive() || currentSheet_.empty()) return;
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const int si = d->active().sheetIndex(currentSheet_);
    if (si < 0) return;
    const doc::Sheet& sh = d->active().sheets()[size_t(si)];
    switch (drawingTool_) {
        case DrawingTool::PlaceBase: {
            setDrawingTool(DrawingTool::None);
            api::Json ref{{"element", placeModel_}};
            if (!placeFile_.empty()) ref["file"] = placeFile_;
            auto r = api_drawing::drawingsOf(s).addView(currentSheet_, api::Json{{"kind", "base"}, {"ref", ref}, {"orientation", "front"}, {"position", {at.x(), at.y()}}});
            if (!r) feedback_->fail(r.error());
            else selectView(*r);
            return;
        }
        case DrawingTool::PlaceThree: {
            setDrawingTool(DrawingTool::None);
            api::Json ref{{"element", placeModel_}};
            if (!placeFile_.empty()) ref["file"] = placeFile_;
            auto r = api_drawing::drawingsOf(s).addThreeViews(currentSheet_, api::Json{{"ref", ref}, {"position", {at.x(), at.y()}}});
            if (!r) feedback_->fail(r.error());
            else selectView(r->front());
            return;
        }
        case DrawingTool::PickParent: {
            const std::string v = drawingView_->viewAt(at);
            if (v.empty()) return;
            selectView(v);
            placeParent_ = v;
            setDrawingTool(DrawingTool::PlaceProjected);
            return;
        }
        case DrawingTool::PlaceProjected: {
            setDrawingTool(DrawingTool::None);
            const auto q = drawing::effectiveViewPosition(sh, placeParent_);
            if (!q) return;
            const double dx = at.x() - q->x(), dy = at.y() - q->y();
            std::string dir = std::abs(dy) >= std::abs(dx) ? (dy < 0 ? "top" : "bottom") : (dx > 0 ? "left" : "right");
            if (drawing::projectionMethod(d->active()) == drawing::ProjectionMethod::Third)
                dir = dir == "top" ? "bottom" : dir == "bottom" ? "top" : dir == "left" ? "right" : "left";
            const Point2 pos = verticalDirection(dir) ? Point2(q->x(), at.y()) : Point2(at.x(), q->y());
            auto r = api_drawing::drawingsOf(s).addView(currentSheet_, api::Json{{"kind", "projected"}, {"parent", placeParent_}, {"direction", dir},
                                                       {"position", {pos.x(), pos.y()}}});
            if (!r) feedback_->fail(r.error());
            else selectView(*r);
            return;
        }
        case DrawingTool::PickFlatMark: {
            std::optional<api::Json> fields;
            std::vector<std::string> faces;
            if (const auto p = balloonPartAt(s, currentSheet_, flatMarkView_, at); p && p->view == flatMarkView_) faces.push_back(p->source);
            for (const auto& [view, face] : dims_->facesAt(at))
                if (view == flatMarkView_) faces.push_back(face);
            if (!faces.empty()) {
                const doc::DrawingView* fv = nullptr;
                for (const auto& x : sh.views())
                    if (x.id() == flatMarkView_) fv = &x;
                if (auto ents = api_drawing::drawingsOf(s).viewEntities(currentSheet_, flatMarkView_); fv && ents)
                    fields = app_drawing::flatMarkFields(*fv, *ents, faces);
            }
            if (fields) applyViewField(flatMarkView_, *fields);
            else showToast(text("ui.drawing.flatMarkNotPlanar"), true);
            return;
        }
        case DrawingTool::PickMarkFace:
        case DrawingTool::PickBalloonFace:
            if (const auto f = dims_->faceAt(at)) sheetFacePicked(*f);
            else if (const auto p = drawingTool_ == DrawingTool::PickBalloonFace ? balloonPartAt(model_->session(), currentSheet_, drawingView_->viewAt(at), at) : std::nullopt)
                sheetFacePicked({p->view, p->source}, p->target);
            else showToast(text(drawingTool_ == DrawingTool::PickMarkFace ? "ui.status.pickMarkFace" : "ui.status.pickBalloonFace"), true);
            return;
        case DrawingTool::PickSignFace:
            if (const auto f = dims_->faceAt(at)) sheetFacePicked(*f);
            else showToast(text("ui.status.pickSignFace"), true);
            return;
        case DrawingTool::PickMassCenterView: {
            const std::string v = drawingView_->viewAt(at);
            if (v.empty()) {
                showToast(text("ui.status.pickMassCenterView"), true);
                return;
            }
            setDrawingTool(DrawingTool::None);
            auto r = api_drawing::drawingsOf(s).addMark(currentSheet_, *signMarkDef("massCenter", v));
            if (!r) {
                feedback_->fail(r.error());
                return;
            }
            refreshDrawing();
            marks_->select(*r);
            return;
        }
        case DrawingTool::PickHoleFace: {
            std::optional<Error> err;
            std::vector<std::pair<std::string, std::string>> faces;
            if (const std::string v = drawingView_->viewAt(at); !v.empty())
                if (auto es = api_drawing::drawingsOf(model_->session()).viewEntities(currentSheet_, v))
                    for (const auto& c : *es)
                        if ((c.kind == drawing::ViewEntity::Kind::Circle || c.kind == drawing::ViewEntity::Kind::Arc) &&
                            std::abs((at - c.center).norm() - c.radius) <= HOLE_PICK_MM)
                            for (const auto& e : *es)
                                if (e.ref == "center" && (e.a - c.center).norm() <= drawing::DIM_EPS) faces.push_back({v, e.name});
            for (const auto& f : dims_->facesAt(at)) faces.push_back(f);
            for (const auto& f : faces) {
                auto r = api_drawing::drawingsOf(model_->session()).addMark(currentSheet_, api::Json{{"kind", "holeCallout"}, {"view", f.first}, {"source", f.second}});
                if (r) {
                    refreshDrawing();
                    return;
                }
                if (r.error().code != "DRAWING_HOLE_CALLOUT_NOT_HOLE") {
                    feedback_->fail(r.error());
                    return;
                }
                err = r.error();
            }
            if (err) feedback_->fail(*err);
            else showToast(text("ui.status.pickHoleFace"), true);
            return;
        }
        case DrawingTool::None:
            if (drawingView_->clickModifiers() & Qt::ControlModifier) {
                if (const std::string v = drawingView_->viewAt(at); !v.empty()) {
                    drawingView_->toggleSelectedView(v);
                    refreshDrawing();
                }
                return;
            }
            dropSheetSelection();
            selectView(drawingView_->viewAt(at));
            return;
        default: sectionToolClick(at); return;
    }
}

void MainWindow::sheetFacePicked(const std::pair<std::string, std::string>& f, const std::optional<Point2>& target) {
    if (drawingTool_ == DrawingTool::PickMarkFace) {
        setDrawingTool(DrawingTool::None);
        startDrawingMark(f.first, f.second);
        return;
    }
    if (drawingTool_ == DrawingTool::PickSignFace) {
        setDrawingTool(DrawingTool::None);
        const auto def = signMarkDef(signKind_, f.first, f.second);
        if (!def) return;
        auto r = api_drawing::drawingsOf(model_->session()).addMark(currentSheet_, *def);
        if (!r) {
            feedback_->fail(r.error());
            return;
        }
        refreshDrawing();
        marks_->select(*r);
        return;
    }
    if (drawingTool_ != DrawingTool::PickBalloonFace) return;
    const auto taken = api_drawing::drawingsOf(model_->session()).balloonRowNumber(currentSheet_, f.first, f.second);
    const bool repeat = taken && *taken;
    if (repeat) feedback_->fail(Error("DRAWING_BALLOON_ROW_TAKEN").with("id", (*taken)->id).with("sheet", (*taken)->sheet).with("number", (*taken)->number));
    api::Json def{{"kind", "balloon"}, {"view", f.first}, {"source", f.second}};
    if (target) def["target"] = api::Json::array({target->x(), target->y()});
    auto r = api_drawing::drawingsOf(model_->session()).addMark(currentSheet_, def);
    if (!r) feedback_->fail(r.error());
    refreshDrawing();
    if (r && repeat) marks_->select(*r);
}

void MainWindow::cmdDrawingBalloon() {
    if (!drawingActive() || mode_ != Mode::Part || currentSheet_.empty()) return;
    dims_->setActive(false);
    setDrawingTool(DrawingTool::PickBalloonFace);
}

void MainWindow::cmdDrawingSign(const std::string& kind) {
    if (!drawingActive() || mode_ != Mode::Part || currentSheet_.empty()) return;
    dims_->setActive(false);
    signKind_ = kind;
    if (signPick(kind) == SignPick::None) return;
    setDrawingTool(signPick(kind) == SignPick::View ? DrawingTool::PickMassCenterView : DrawingTool::PickSignFace);
}

void MainWindow::cmdHoleCallout() {
    if (!drawingActive() || mode_ != Mode::Part || currentSheet_.empty()) return;
    dims_->setActive(false);
    setDrawingTool(DrawingTool::PickHoleFace);
}

void MainWindow::cmdPartsList() {
    if (!drawingActive() || mode_ != Mode::Part || currentSheet_.empty()) return;
    auto r = api_drawing::drawingsOf(model_->session()).addMark(currentSheet_, api::Json{{"kind", "partsList"}});
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    refreshDrawing();
    marks_->select(*r);
}

void MainWindow::cmdModelDimensions() {
    if (!drawingActive() || currentSheet_.empty()) return;
    std::vector<std::string> only = contextViews();
    std::vector<drawing::UnplacedDimension> unplaced;
    auto r = api_drawing::drawingsOf(model_->session()).addModelDimensions(currentSheet_, only, &unplaced);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    bool exploded = !only.empty();
    for (const auto& v : only) {
        const auto e = api_drawing::drawingsOf(model_->session()).viewChainExploded(currentSheet_, v);
        exploded = exploded && e && *e;
    }
    if (r->empty()) showToast(text(exploded ? "ui.modelDims.exploded" : "ui.modelDims.none"));
    else showToast(text("ui.modelDims.done", {{"count", QString::number(r->size())}}));
    if (!unplaced.empty()) {
        QStringList items;
        for (const auto& u : unplaced)
            items << (u.value.empty() ? QString::fromStdString(u.featureName)
                                      : QString::fromStdString(u.featureName) + ": " + QString::fromStdString(u.value));
        showToast(text("ui.modelDims.unplaced", {{"count", QString::number(items.size())}, {"list", items.join(", ")}}), ToastKind::Warning);
    }
}

void MainWindow::cmdModelMarks() {
    if (!drawingActive() || currentSheet_.empty()) return;
    std::vector<std::string> only = contextViews();
    auto r = api_drawing::drawingsOf(model_->session()).addModelMarks(currentSheet_, only);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    if (r->empty()) showToast(text("ui.modelMarks.none"));
    else showToast(text("ui.modelMarks.done", {{"count", QString::number(r->size())}}));
}

void MainWindow::cmdPlaceBalloons() {
    if (!drawingActive() || currentSheet_.empty()) return;
    auto& s = model_->session();
    const std::vector<std::string> only = contextViews();
    auto previews = api_drawing::drawingsOf(s).unplacedMarks(currentSheet_, only);
    if (!previews) {
        feedback_->fail(previews.error());
        return;
    }
    std::vector<doc::SheetMark> balloons;
    for (const drawing::MarkPreview& p : *previews)
        if (p.mark.kind == "balloon") balloons.push_back(p.mark);
    if (balloons.empty()) {
        showToast(text("ui.placeBalloons.none"));
        return;
    }
    const std::string sheet = currentSheet_;
    size_t placed = 0;
    std::optional<std::decay_t<decltype(previews.error())>> failure;
    api::core(s).beginGroup("undo.group.placeBalloons");
    for (const doc::SheetMark& m : balloons) {
        auto r = api_drawing::drawingsOf(s).addModelMark(sheet, m);
        if (!r) {
            failure = r.error();
            break;
        }
        ++placed;
    }
    (void)api::core(s).endGroup();
    if (failure) {
        if (placed > 0) (void)api::core(s).undo();
        feedback_->fail(*failure);
        return;
    }
    showToast(text("ui.placeBalloons.done", {{"count", QString::number(qulonglong(placed))}}));
}

void MainWindow::selectView(const std::string& viewId) {
    if (!viewId.empty()) dropSheetSelection();
    drawingView_->setSelectedView(viewId);
    refreshDrawing();
}

void MainWindow::viewDragged(const std::string& viewId, const Point2& delta) {
    const auto d = api::core(model_->session()).document().document;
    const int si = d->active().isDrawing() ? d->active().sheetIndex(currentSheet_) : -1;
    if (si < 0) return;
    const doc::Sheet& sh = d->active().sheets()[size_t(si)];
    if (!findView(sh, viewId)) return;
    const std::vector<std::string> dragged = viewTargets(viewId);
    const auto& sel = drawingView_->selectedViews();
    if (!app_drawing::selectedSheetObjects(sheetObjects_).empty() && std::find(sel.begin(), sel.end(), viewId) != sel.end())
        return moveSheetObjects(sel, delta);
    if (dragged.size() == 1) drawingView_->setSelectedView(viewId);
    const auto r = api_drawing::drawingsOf(model_->session()).viewDragMoves(currentSheet_, dragged, delta);
    if (!r || r->empty()) return;
    const auto& moves = *r;
    if (moves.size() == 1) {
        applyViewField(moves.front().first, api::Json{{"position", {moves.front().second.x(), moves.front().second.y()}}});
        return;
    }
    auto& s = model_->session();
    api::core(s).beginGroup("undo.group.moveViews");
    for (const auto& [id, p] : moves)
        if (auto st = api_drawing::drawingsOf(s).updateView(id, api::Json{{"position", {p.x(), p.y()}}}); !st) {
            feedback_->fail(st.error());
            break;
        }
    api::core(s).endGroup();
    refreshDrawing();
}

void MainWindow::moveSheetObjects(const std::vector<std::string>& views, const Point2& delta) {
    const auto r = app_drawing::moveSheetSelection(model_->session(), sheetObjects_, currentSheet_, views, delta);
    if (r.error) feedback_->fail(*r.error);
    refreshDrawing();
}

std::vector<std::string> MainWindow::viewTargets(const std::string& viewId) const {
    const auto& sel = drawingView_->selectedViews();
    if (sel.size() > 1 && std::find(sel.begin(), sel.end(), viewId) != sel.end()) return sel;
    return {viewId};
}

void MainWindow::applyViewFields(const std::vector<std::string>& ids, const api::Json& def) {
    if (!drawingActive() || ids.empty()) return;
    if (ids.size() == 1) return applyViewField(ids.front(), def);
    static const char* const BASE_ONLY[] = {"ref", "orientation", "plane", "flat", "exploded", "explodedView", "frameScheme", "kinematicScheme", "cutQuantity", "simplified", "omit", "environment", "extreme"};
    bool baseOnly = false;
    for (const char* f : BASE_ONLY) baseOnly = baseOnly || def.contains(f);
    const auto d = api::core(model_->session()).document().document;
    const int si = d->active().isDrawing() ? d->active().sheetIndex(currentSheet_) : -1;
    if (si < 0) return;
    const doc::Sheet& sh = d->active().sheets()[size_t(si)];
    auto& s = model_->session();
    api::core(s).beginGroup("undo.group.viewProps");
    Status failed = okStatus();
    for (const auto& id : ids) {
        const doc::DrawingView* v = findView(sh, id);
        if (!v || (baseOnly && v->kind() != "base") || (def.contains("pmi") && v->kind() == "detail")) continue;
        if (auto st = api_drawing::drawingsOf(s).updateView(id, def); !st && failed) failed = st;
    }
    api::core(s).endGroup();
    if (!failed) feedback_->fail(failed.error());
    refreshDrawing();
}

void MainWindow::refreshCutAssemblyRows() {
    auto* form = qobject_cast<QFormLayout*>(viewBar_->layout());
    if (!form || !viewCutQuantity_) return;
    const auto d = api::core(model_->session()).document().document;
    const doc::Element& el = d->active();
    const int si = el.isDrawing() ? el.sheetIndex(currentSheet_) : -1;
    const doc::DrawingView* v = si >= 0 ? findView(el.sheets()[size_t(si)], drawingView_->selectedView()) : nullptr;
    const auto& g = drawingView_->graphics();
    const Error* skipped = nullptr;
    for (const auto& w : g.warnings)
        if (v && w.view == v->id() && w.error.code == "DRAWING_CUT_SKIPPED") skipped = &w.error;
    bool assembly = false;
    if (v && v->kind() == "base" && drawing::isCutPlan(el)) {
        if (v->refFile().empty()) {
            if (const int ei = d->elementIndex(v->refElement()); ei >= 0) assembly = d->elements()[size_t(ei)].isAssembly();
        } else {
            assembly = std::any_of(g.placements.begin(), g.placements.end(),
                                   [&](const drawing::ViewPlacement& p) { return p.view == v->id() && p.offset == Point2(0, 0); });
        }
    }
    form->setRowVisible(viewCutQuantity_, assembly);
    form->setRowVisible(viewCutSkipped_, assembly && skipped);
    if (assembly) {
        const QSignalBlocker b(viewCutQuantity_);
        viewCutQuantity_->setCurrentIndex(v->cutQuantity() == "label" ? 1 : 0);
    }
    if (skipped) {
        auto num = [&](const char* k) { return QString::number(int(skipped->numberParam(k).value_or(0))); };
        viewCutSkipped_->setText(text("ui.drawing.cutSkipped", {{"nonSheet", num("nonSheet")}, {"otherThickness", num("otherThickness")}}));
    }
    auto* addl = viewCutAddSheets_->layout();
    while (QLayoutItem* it = addl->takeAt(0)) {
        if (QWidget* old = it->widget()) {
            old->hide();
            old->deleteLater();
        }
        delete it;
    }
    std::vector<double> sheetless;
    if (assembly && skipped) sheetless = api_drawing::drawingsOf(model_->session()).cutSheetlessThicknesses(v->id());
    for (size_t i = 0; i < sheetless.size(); ++i) {
        const double T = sheetless[i];
        auto* b = new QPushButton(text("ui.drawing.cutAddSheet", {{"thickness", QString::fromStdString(drawing::cutLabel("", T))}}));
        b->setObjectName(QString("viewCutAddSheet_%1").arg(i + 1));
        const std::string view = v->id();
        connect(b, &QPushButton::clicked, this, [this, view, T] {
            auto r = api_drawing::drawingsOf(model_->session()).addCutThicknessSheet(view, T);
            if (!r) feedback_->fail(r.error());
            refreshDrawing();
        });
        addl->addWidget(b);
    }
    form->setRowVisible(viewCutAddSheets_, !sheetless.empty());
}

void MainWindow::cutItemDragged(const std::string& viewId, const std::string& key, const Point2& delta) {
    const auto d = api::core(model_->session()).document().document;
    const int si = d->active().isDrawing() ? d->active().sheetIndex(currentSheet_) : -1;
    if (si < 0) return;
    const doc::DrawingView* v = findView(d->active().sheets()[size_t(si)], viewId);
    if (!v) return;
    const auto now = api_drawing::Drawings::cutItemCenter(drawingView_->graphics(), viewId, key);
    if (!now) return;
    const Point2 c = *now + delta;
    api::Json items = api::Json::array();
    bool found = false;
    for (const auto& ci : v->cutItems()) {
        api::Json e{{"key", ci.key()}, {"position", {ci.position()[0], ci.position()[1]}}};
        if (ci.key() == key && !found) e["position"] = {c.x(), c.y()}, found = true;
        items.push_back(e);
    }
    if (!found) items.push_back(api::Json{{"key", key}, {"position", {c.x(), c.y()}}});
    drawingView_->setSelectedView(viewId);
    applyViewField(viewId, api::Json{{"cutItems", items}});
}

namespace {
constexpr double HALF_SECTION_MARGIN_MM = 5;
const doc::DrawingView* chainMainView(const doc::Sheet& sh, std::string id) {
    for (size_t guard = 0; guard <= sh.views().size(); ++guard) {
        const doc::DrawingView* v = nullptr;
        for (const auto& x : sh.views())
            if (x.id() == id) v = &x;
        if (!v || v->kind() == "base") return v;
        id = v->parent();
    }
    return nullptr;
}
}

void MainWindow::showViewMenu(const std::string& viewId, const QPoint& globalPos, const std::function<void(QMenu&)>& extra) {
    const auto d = api::core(model_->session()).document().document;
    const doc::DrawingView* v = nullptr;
    for (const auto& sh : d->active().sheets())
        if ((v = findView(sh, viewId))) break;
    if (!v) return;
    QMenu menu(this);
    menu.setObjectName("viewContextMenu");
    addCommandItem(menu, "view_properties", [this, viewId] {
        selectView(viewId);
        showDrawingPanel(true);
    });
    menu.addSeparator();
    QAction* hidden = addCommandItem(menu, "view_hiddenLines", [this, viewId, on = v->hiddenLines()] {
        applyViewFields(viewTargets(viewId), on ? api::Json{{"hiddenLines", nullptr}} : api::Json{{"hiddenLines", true}});
    });
    hidden->setCheckable(true);
    hidden->setChecked(v->hiddenLines());
    QAction* tangent = addCommandItem(menu, "view_tangentEdges", [this, viewId, on = v->tangentEdges()] {
        applyViewFields(viewTargets(viewId), on ? api::Json{{"tangentEdges", nullptr}} : api::Json{{"tangentEdges", true}});
    });
    tangent->setCheckable(true);
    tangent->setChecked(v->tangentEdges());
    QAction* center = addCommandItem(menu, "view_centerLines", [this, viewId, on = v->centerLines()] {
        applyViewFields(viewTargets(viewId), on ? api::Json{{"centerLines", false}} : api::Json{{"centerLines", nullptr}});
    });
    center->setCheckable(true);
    center->setChecked(v->centerLines());
    if (v->kind() != "detail") {
        QAction* pmiOn = addCommandItem(menu, "view_pmi", [this, viewId, on = v->pmi()] {
            applyViewFields(viewTargets(viewId), on ? api::Json{{"pmi", false}} : api::Json{{"pmi", nullptr}});
        });
        pmiOn->setCheckable(true);
        pmiOn->setChecked(v->pmi());
    }
    for (const auto& sh : d->active().sheets())
        if (const doc::DrawingView* mv = findView(sh, viewId) ? chainMainView(sh, viewId) : nullptr) {
            const int ei = mv->refFile().empty() ? d->elementIndex(mv->refElement()) : -1;
            if (ei < 0 || !d->elements()[size_t(ei)].isAssembly()) break;
            QAction* full = addCommandItem(menu, "view_fullImage", [this, id = mv->id(), on = mv->fullImage()] {
                applyViewField(id, on ? api::Json{{"fullImage", nullptr}} : api::Json{{"fullImage", true}});
            });
            full->setCheckable(true);
            full->setChecked(mv->fullImage());
            break;
        }
    if (v->kind() == "base" && !v->flat()) {
        const auto vs = api_drawing::drawingsOf(model_->session()).viewSections(viewId);
        bool cut = false;
        if (vs.found)
            for (const auto& s : vs.modelSections)
                cut = cut || (vs.list ? std::find(vs.list->begin(), vs.list->end(), s.id) != vs.list->end() : !s.hidden);
        if (cut) {
            QAction* nod = addCommandItem(menu, "viewNoDesignation", [this, viewId, on = v->noDesignation()] {
                applyViewField(viewId, on ? api::Json{{"noDesignation", nullptr}} : api::Json{{"noDesignation", true}});
            });
            nod->setCheckable(true);
            nod->setChecked(v->noDesignation());
        }
    }
    if (posLabelOffered(*d, *v)) {
        {
            QAction* pos = addCommandItem(menu, "viewPosLabel", [this, viewId, on = v->posLabel()] { applyViewField(viewId, posLabelPatch(!on)); });
            pos->setCheckable(true);
            pos->setChecked(v->posLabel());
            std::string sheetOfView;
            for (const auto& sh : d->active().sheets())
                if (findView(sh, viewId)) sheetOfView = sh.id();
            const bool asmView = api_drawing::drawingsOf(model_->session()).sheetHasAssemblyView(sheetOfView);
            pos->setEnabled(asmView || v->posLabel());
            if (!asmView) pos->setToolTip(txt("ui.drawing.needAssemblyView"));
        }
    }
    if (v->kind() == "section") {
        QAction* only = addCommandItem(menu, "view_sectionOnly", [this, viewId, on = v->sectionOnly()] {
            applyViewField(viewId, on ? api::Json{{"sectionOnly", nullptr}} : api::Json{{"sectionOnly", true}});
        });
        only->setCheckable(true);
        only->setChecked(v->sectionOnly());
        QAction* nod = addCommandItem(menu, "viewNoDesignation", [this, viewId, on = v->noDesignation()] {
            applyViewField(viewId, on ? api::Json{{"noDesignation", nullptr}} : api::Json{{"noDesignation", true}});
        });
        nod->setCheckable(true);
        nod->setChecked(v->noDesignation());
        QAction* flip = addCommandItem(menu, "view_flip", [this, viewId, on = v->flip()] {
            applyViewField(viewId, on ? api::Json{{"flip", nullptr}} : api::Json{{"flip", true}});
        });
        flip->setCheckable(true);
        flip->setChecked(v->flip());
        auto toggle = [&](const char* command, const char* field, bool on) {
            QAction* a = addCommandItem(menu, command, [this, viewId, field = std::string(field), on] {
                applyViewField(viewId, on ? api::Json{{field, nullptr}} : api::Json{{field, true}});
            });
            a->setCheckable(true);
            a->setChecked(on);
        };
        if (v->path().size() < 3) toggle("viewNoRotate", "noRotate", v->noRotate());
        toggle("viewNoLetters", "noLetters", v->noLetters());
        if (v->path().size() < 3) toggle("viewSuperimposed", "superimposed", v->superimposed());
    }
    if (v->kind() == "auxiliary") {
        QAction* rot = addCommandItem(menu, "viewRotated", [this, viewId, on = v->rotated()] {
            applyViewField(viewId, on ? api::Json{{"rotated", nullptr}} : api::Json{{"rotated", true}});
        });
        rot->setCheckable(true);
        rot->setChecked(v->rotated());
        QAction* fr = addCommandItem(menu, "viewFree", [this, viewId, on = v->freePlace()] {
            applyViewField(viewId, on ? api::Json{{"free", nullptr}} : api::Json{{"free", true}});
        });
        fr->setCheckable(true);
        fr->setChecked(v->freePlace());
        if (v->rotated()) {
            QAction* ang = addCommandItem(menu, "viewShowAngle", [this, viewId, on = v->showAngle()] {
                applyViewField(viewId, on ? api::Json{{"showAngle", nullptr}} : api::Json{{"showAngle", true}});
            });
            ang->setCheckable(true);
            ang->setChecked(v->showAngle());
        }
    }
    if (!v->clip().empty())
        addCommandItem(menu, "viewClearClip", [this, viewId] { applyViewField(viewId, api::Json{{"clip", nullptr}}); });
    if (!v->breaks().empty()) {
        const bool zig = std::all_of(v->breaks().begin(), v->breaks().end(), [](const doc::ViewBreak& b) { return b.style() == "zigzag"; });
        QAction* z = addCommandItem(menu, "viewBreakZigzag", [this, viewId, zig, v] {
            api::Json list = api_drawing::drawingsOf(model_->session()).viewDefinition(viewId)["breaks"];
            for (auto& b : list) {
                if (zig) b.erase("style");
                else b["style"] = "zigzag";
            }
            applyViewField(viewId, api::Json{{"breaks", list}});
        });
        z->setCheckable(true);
        z->setChecked(zig);
        addCommandItem(menu, "viewClearBreaks", [this, viewId] {
            applyViewField(viewId, api::Json{{"breaks", nullptr}});
        });
    }
    if (!v->localSections().empty()) {
        QAction* sm = addCommandItem(menu, "viewSmoothContour", [this, viewId, v] {
            api::Json list = api_drawing::drawingsOf(model_->session()).viewDefinition(viewId)["localSections"];
            if (v->localSections().back().smooth()) list.back().erase("smooth");
            else list.back()["smooth"] = true;
            applyViewField(viewId, api::Json{{"localSections", list}});
        });
        sm->setCheckable(true);
        sm->setChecked(v->localSections().back().smooth());
        const bool zig = v->localSections().back().style() == "zigzag";
        QAction* zz = addCommandItem(menu, "viewZigzagContour", [this, viewId, zig] {
            api::Json list = api_drawing::drawingsOf(model_->session()).viewDefinition(viewId)["localSections"];
            if (zig) list.back().erase("style");
            else list.back()["style"] = "zigzag";
            applyViewField(viewId, api::Json{{"localSections", list}});
        });
        zz->setCheckable(true);
        zz->setChecked(zig);
    }
    if (v->kind() == "base" || v->kind() == "projected")
        addCommandItem(menu, "viewHalfSection", [this, viewId] {
            const auto& g = drawingView_->graphics();
            const auto pl = std::find_if(g.placements.begin(), g.placements.end(), [&](const drawing::ViewPlacement& p) { return p.view == viewId; });
            if (pl == g.placements.end()) return;
            Eigen::AlignedBox2d box;
            for (const auto& p : g.primitives)
                if (p.role == "view:" + viewId + ":visible")
                    for (const auto& q : p.points) box.extend(pl->toView(q));
            if (box.isEmpty()) return;
            const double m = HALF_SECTION_MARGIN_MM / pl->scale, cx = box.center().x();
            const api::Json contour = api::Json::array({{cx, box.min().y() - m}, {box.max().x() + m, box.min().y() - m},
                                                        {box.max().x() + m, box.max().y() + m}, {cx, box.max().y() + m}});
            api::Json list = api_drawing::drawingsOf(model_->session()).viewDefinition(viewId)["localSections"];
            if (!list.is_array()) list = api::Json::array();
            list.push_back(api::Json{{"contour", contour}, {"style", "axis"}});
            applyViewField(viewId, api::Json{{"localSections", list}});
        });
    if (!v->localSections().empty())
        addCommandItem(menu, "viewClearLocalSections", [this, viewId] {
            applyViewField(viewId, api::Json{{"localSections", nullptr}});
        });
    const app_drawing::ViewConventionItems conv = app_drawing::viewConventionItems(*v);
    if (conv.half) {
        QMenu* half = menu.addMenu(text("ui.drawing.halfImage"));
        half->setObjectName("viewHalf");
        half->menuAction()->setObjectName("viewHalf");
        for (const char* side : {"left", "right", "top", "bottom", ""}) {
            const std::string id = std::string("viewHalf_") + (*side ? side : "none");
            QAction* a = addCommandItem(*half, id.c_str(), [this, viewId, sd = std::string(side)] {
                applyViewField(viewId, app_drawing::halfFields(sd));
            });
            a->setCheckable(true);
            a->setChecked(conv.halfSide == side);
        }
        half->addSeparator();
        QAction* extra = addCommandItem(*half, "viewHalfExtra", [this, viewId, mm = conv.halfExtraMm] {
            QTimer::singleShot(0, this, [this, viewId, mm] { askHalfExtra(viewId, mm); });
        });
        extra->setEnabled(conv.halfExtra);
    }
    if (conv.flatMarks)
        addCommandItem(menu, "viewFlatMarks", [this, viewId] {
            flatMarkView_ = viewId;
            setDrawingTool(DrawingTool::PickFlatMark);
        });
    if (conv.overlay) {
        QAction* ov = addCommandItem(menu, "viewOverlay", [this, viewId, on = conv.overlayOn] { applyViewField(viewId, app_drawing::overlayFields(!on)); });
        ov->setCheckable(true);
        ov->setChecked(conv.overlayOn);
    }
    if (v->kind() == "base") {
        menu.addSeparator();
        if (!v->refFile().empty()) addCommandItem(menu, "view_localize", [this, viewId] { localizeView(viewId); });
        addCommandItem(menu, "view_replace", [this, viewId] { chooseReplacement(viewId, true); });
    }
    for (const auto& sh : d->active().sheets())
        if (findView(sh, viewId)) {
            const doc::DrawingView* base = chainMainView(sh, viewId);
            if (base && base->refFile().empty()) {
                const int ai = d->elementIndex(base->refElement());
                if (ai >= 0 && d->elements()[size_t(ai)].isAssembly()) {
                    menu.addSeparator();
                    addCommandItem(menu, "viewAllBalloons", [this, viewId] { placeAllBalloons(viewId); });
                    addCommandItem(menu, "viewAllBalloonsGrouped", [this, viewId] { placeAllBalloons(viewId, true); });
                    addCommandItem(menu, "viewCutTable", [this, viewId, a = base->refElement()] { tables_->addCutTable(viewId, a); });
                    addCommandItem(menu, "viewWeldTable", [this, viewId, a = base->refElement()] { tables_->addWeldTable(viewId, a); });
                }
            }
            break;
        }
    for (const auto& sh : d->active().sheets())
        if (findView(sh, viewId)) {
            const doc::DrawingView* base = chainMainView(sh, viewId);
            if (base && base->flat()) {
                menu.addSeparator();
                addCommandItem(menu, "viewBendTable", [this, viewId] { tables_->addBendTable(viewId); });
            }
            if (base) {
                const int mi = base->refFile().empty() ? d->elementIndex(base->refElement()) : -1;
                if (!(mi >= 0 && d->elements()[size_t(mi)].isAssembly())) {
                    if (!base->flat()) menu.addSeparator();
                    addCommandItem(menu, "viewHoleTable", [this, viewId] { tables_->addHoleTable(viewId); });
                }
            }
            break;
        }
    menu.addSeparator();
    addCommandItem(menu, "view_delete", [this, viewId] {
        if (auto s = api_drawing::drawingsOf(model_->session()).deleteView(viewId); !s) feedback_->fail(s.error());
    });
    if (extra) extra(menu);
    menu.exec(globalPos);
}

void MainWindow::askHalfExtra(const std::string& viewId, double mm) {
    auto* dlg = new QInputDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setObjectName("halfExtraDialog");
    dlg->setModal(false);
    dlg->setWindowTitle(text("ui.drawing.halfExtra"));
    dlg->setLabelText(text("ui.drawing.halfExtraPrompt"));
    dlg->setInputMode(QInputDialog::DoubleInput);
    dlg->setDoubleRange(0, 1000);
    dlg->setDoubleDecimals(2);
    dlg->setDoubleValue(mm);
    connect(dlg, &QInputDialog::doubleValueSelected, this, [this, viewId](double v) { applyViewField(viewId, app_drawing::halfExtraFields(v)); });
    dlg->show();
}

void MainWindow::placeAllBalloons(const std::string& viewId, bool grouped) {
    auto r = api_drawing::drawingsOf(model_->session()).addAllBalloons(currentSheet(), {viewId}, grouped);
    if (!r) return feedback_->fail(r.error());
    QStringList missing;
    for (const auto& n : r->missing) missing << QString::fromStdString(n);
    if (!missing.isEmpty())
        showToast(text("ui.drawing.balloonsMissing", {{"count", QString::number(missing.size())}, {"list", missing.join(", ")}}), ToastKind::Warning);
    else if (r->marks.empty()) showToast(text("ui.drawing.balloonsNone"));
    else showToast(text("ui.drawing.balloonsDone", {{"count", QString::number(r->marks.size())}}));
}

bool MainWindow::drawingEscape() {
    if (!drawingActive()) return false;
    if (texts_->escape()) return updateDrawingPanels(), true;
    if (tables_->escape()) return updateDrawingPanels(), true;
    if (marks_->escape()) return updateDrawingPanels(), true;
    if (cons_->escape()) return updateDrawingPanels(), true;
    if (dims_->escape()) return updateDrawingPanels(), true;
    if (drawingTool_ != DrawingTool::None) {
        setDrawingTool(DrawingTool::None);
        return true;
    }
    if (!selectedView().empty()) {
        selectView({});
        return true;
    }
    return false;
}

void MainWindow::updateSheetErrorPlace(const std::string& id, const QString& kind) {
    if (!drawingView_) return;
    app_drawing::SheetErrorPlace place;
    const auto held = api::core(model_->session()).document().document;
    const auto& el = held->active();
    const int si = !id.empty() && drawingActive() && el.isDrawing() ? el.sheetIndex(currentSheet_) : -1;
    if (si >= 0) {
        const auto& g = drawingView_->graphics();
        bool issue = false;
        for (const auto* list : {&g.errors, &g.warnings})
            for (const auto& e : *list) issue = issue || e.view == id;
        const auto& sh = el.sheets()[size_t(si)];
        auto viewPlace = [&](const std::string& v) {
            if (!drawingView_->viewRect(v).isEmpty()) {
                place.frames.push_back(v);
                return;
            }
            for (const auto& dv : sh.views())
                if (dv.id() == v) place.crosses.push_back(Point2(dv.position()[0], dv.position()[1]));
        };
        if (issue && kind == "view") viewPlace(id);
        if (issue && kind == "dimension") {
            const std::string role = "dim:" + id;
            const bool drawn = std::any_of(g.primitives.begin(), g.primitives.end(), [&](const drawing::Primitive& p) { return p.role == role; });
            if (drawn) place.roles.push_back(role);
            else
                for (const auto& a : sh.dimensions())
                    if (a.id == id) viewPlace(a.view);
        }
    }
    drawingView_->setErrorPlace(std::move(place));
}

}
