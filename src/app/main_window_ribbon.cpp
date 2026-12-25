// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_view/selection_filter.h"
#include "app_assembly/motion_panel_api.h"

#include "app/document_hub.h"

#include "app/part_tool.h"
#include "api_cam/cam.h"
#include "api_sketch/sketch_ops.h"
#include "app_view/scene.h"

#include "app_widgets/command_registry.h"
#include "app_service/constraint_commands.h"
#include "app_widgets/hotkeys_table.h"
#include "app_widgets/icons.h"
#include "app_widgets/keys.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"

#include <QDockWidget>
#include <QApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

#include "app/app_data.h"
#include "api/core.h"
#include "api_drawing/drawings.h"
#include "api_elements/elements.h"
#include "api_geometry/geometry.h"
#include "api_sketch/sketch.h"
#include "kernel/queries.h"
#include <QActionGroup>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QHeaderView>
#include <QTableWidget>

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <numbers>
#include <set>
#include <tuple>

namespace construe::app {

void MainWindow::arrangePartRibbon(bool sheet) {
    if (!partRibbon_) return;
    partRibbonSheet_ = sheet;
    QWidget* page = partRibbon_->parentWidget();
    while (QLayoutItem* it = partRibbon_->takeAt(0)) {
        if (QWidget* w = it->widget(); w && w->objectName() == "ribbonSeparator") delete w;
        delete it;
    }
    std::set<QToolButton*> shown;
    for (std::string_view n : partRibbonLayout(sheet)) {
        if (n == "|") {
            auto* f = new QFrame(page);
            f->setObjectName("ribbonSeparator");
            f->setFrameShape(QFrame::VLine);
            f->setFrameShadow(QFrame::Sunken);
            partRibbon_->addSpacing(2);
            partRibbon_->addWidget(f);
            partRibbon_->addSpacing(2);
            continue;
        }
        QToolButton* b = buttons_.at(QString::fromLatin1(n.data(), qsizetype(n.size())));
        partRibbon_->addWidget(b);
        b->show();
        shown.insert(b);
    }
    partRibbon_->addStretch(1);
    for (QToolButton* b : page->findChildren<QToolButton*>(Qt::FindDirectChildrenOnly))
        if (!shown.count(b)) b->hide();
}

void MainWindow::setViewAnalysis(ViewAnalysis a) {
    QVector3D pull(0, 1, 0);
    std::set<std::string> bodies;
    const bool assembly = api::core(model_->session()).document().document->active().isAssembly();
    for (const PickTarget& t : view_->selection()) {
        if (a == ViewAnalysis::Draft && (t.kind == PickTarget::Kind::Face || t.kind == PickTarget::Kind::Plane)) {
            if (t.kind == PickTarget::Kind::Face) {
                if (const auto ti = api_geometry::of(model_->session()).topologyInfo(t.name, api::StateRef::final());
                    ti && ti->surface && ti->surface->kind == kernel::SurfaceInfo::Kind::Plane)
                    pull = QVector3D(float(ti->surface->dir.x()), float(ti->surface->dir.y()), float(ti->surface->dir.z()));
            } else {
                for (const DrawPlane& pl : view_->planes())
                    if (pl.id == t.name) pull = QVector3D(float(pl.frame.normal.x()), float(pl.frame.normal.y()), float(pl.frame.normal.z()));
            }
        }
        if (assembly && t.body.find('/') != std::string::npos) {
            const std::string inst = t.body.substr(0, t.body.rfind('/'));
            for (const DrawBody& b : view_->bodies())
                if (b.mesh.bodyId.rfind(inst + "/", 0) == 0) bodies.insert(b.mesh.bodyId);
        }
    }
    view_->setAnalysis(a, pull, std::move(bodies));
    if (analysisActions_)
        for (QAction* x : analysisActions_->actions()) {
            const QSignalBlocker block(x);
            x->setChecked(a != ViewAnalysis::None && x->objectName().endsWith(QString(analysisName(a)), Qt::CaseInsensitive));
        }
}

namespace {

const CommandSpec* ribbonSpec(const QString& object) { return commandSpec(object.toStdString()); }

QAction* ribbonRegistryAction(QMenu* m, const QString& object, const QString& iconName) {
    const CommandSpec* c = ribbonSpec(object);
    QAction* a = m->addAction(commandIcon(iconName), c ? commandMenuText(*c) : object);
    a->setObjectName(object);
    if (c && *c->tip) {
        a->setToolTip(commandTooltip(*c));
        m->setToolTipsVisible(true);
    }
    return a;
}

void ribbonSeparator(QWidget* page, QHBoxLayout* l) {
    auto* f = new QFrame(page);
    f->setObjectName("ribbonSeparator");
    f->setFrameShape(QFrame::VLine);
    f->setFrameShadow(QFrame::Sunken);
    l->addSpacing(2);
    l->addWidget(f);
    l->addSpacing(2);
}

}

QToolButton* MainWindow::addRibbonButton(QWidget* page, QHBoxLayout* l, const QString& name, std::function<void()> fn) {
    auto* b = new QToolButton(page);
    b->setObjectName("ribbon_" + name);
    const CommandSpec* c = ribbonSpec(b->objectName());
    b->setText(c ? commandTitle(*c) : name);
    b->setIcon(commandIcon(name));
    b->setIconSize(QSize(RIBBON_ICON_PX, RIBBON_ICON_PX));
    b->setToolButtonStyle(b->icon().isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
    b->setToolTip(c ? commandTooltip(*c) : name);
    b->setAutoRaise(true);
    b->setMinimumSize(RIBBON_ICON_PX + 12, RIBBON_ICON_PX + 12);
    connect(b, &QToolButton::clicked, this, std::move(fn));
    l->addWidget(b);
    buttons_[name] = b;
    return b;
}

QAction* MainWindow::addRibbonMenuItem(QToolButton* b, const QString& menuName, const QString& name, std::function<void()> fn) {
    QMenu* m = b->menu();
    if (!m) {
        m = new QMenu(b);
        m->setObjectName(menuName);
        b->setMenu(m);
        b->setPopupMode(QToolButton::MenuButtonPopup);
        b->setMinimumSize(RIBBON_ICON_PX + 24, RIBBON_ICON_PX + 12);
    }
    QAction* a = ribbonRegistryAction(m, "tool_" + name, name);
    connect(a, &QAction::triggered, this, std::move(fn));
    toolVariants_[name] = a;
    return a;
}

void MainWindow::addRibbonGroup(QWidget* page, QHBoxLayout* lay, const QString& gname, const std::vector<RibbonVariant>& vs) {
    using Variant = RibbonVariant;
    auto* b = new QToolButton(page);
    b->setObjectName("ribbon_" + gname);
    const CommandSpec* gc = ribbonSpec(b->objectName());
    b->setText(gc ? commandTitle(*gc) : gname);
    b->setToolButtonStyle(Qt::ToolButtonIconOnly);
    b->setIconSize(QSize(RIBBON_ICON_PX, RIBBON_ICON_PX));
    b->setAutoRaise(true);
    b->setMinimumSize(RIBBON_ICON_PX + 24, RIBBON_ICON_PX + 12);
    b->setPopupMode(QToolButton::MenuButtonPopup);
    auto* menu = new QMenu(b);
    menu->setObjectName(gname + "Menu");
    auto show = [b](const Variant& v) {
        b->setIcon(commandIcon(v.name));
        const CommandSpec* c = ribbonSpec("tool_" + v.name);
        b->setToolTip(c ? (!commandEffectiveKey(*c).isEmpty() ? commandFullTitle(*c) + " (" + commandKeyLabel(*c) + ")" : commandFullTitle(*c)) : v.name);
        b->setProperty("baseToolTip", b->toolTip());
        b->setProperty("variant", v.name);
    };
    for (const Variant& v : vs) {
        QAction* a = ribbonRegistryAction(menu, "tool_" + v.name, v.name);
        connect(a, &QAction::triggered, this, [v, show] {
            show(v);
            v.fn();
        });
        toolVariants_[v.name] = a;
    }
    b->setMenu(menu);
    show(vs.front());
    groupDefaults_.push_back([show, first = vs.front()] { show(first); });
    connect(b, &QToolButton::clicked, this, [this, b] {
        if (QAction* a = toolVariant(b->property("variant").toString())) a->trigger();
    });
    lay->addWidget(b);
    buttons_[gname] = b;
}

QWidget* MainWindow::buildPartRibbon() {
    auto* part = new QWidget;
    part->setObjectName("partRibbonPage");
    auto* pl = new QHBoxLayout(part);
    pl->setContentsMargins(4, 2, 4, 2);
    partRibbon_ = pl;
    addRibbonButton(part, pl, "sketch", [this] { cmdSketch(); });
    addRibbonButton(part, pl, "sketch3d", [this] { cmdSketch3d(); });
    addRibbonButton(part, pl, "importVectors", [this] { cmdImportVectors(); });
    addRibbonGroup(part, pl, "refPlaneGroup",
             {{"planeAuto", [this] { cmdRefGeom(true, "auto"); }},
              {"planeOffset", [this] { cmdRefGeom(true, "offset"); }},
              {"planeAngle", [this] { cmdRefGeom(true, "angle"); }},
              {"planeThreePoints", [this] { cmdRefGeom(true, "threePoints"); }},
              {"planeMid", [this] { cmdRefGeom(true, "mid"); }},
              {"planeNormalToCurve", [this] { cmdRefGeom(true, "normalToCurve"); }}});
    addRibbonGroup(part, pl, "refAxisGroup",
             {{"axisAuto", [this] { cmdRefGeom(false, "auto"); }},
              {"axisTwoPoints", [this] { cmdRefGeom(false, "twoPoints"); }},
              {"axisEdge", [this] { cmdRefGeom(false, "edge"); }},
              {"axisFace", [this] { cmdRefGeom(false, "face"); }},
              {"axisPlanes", [this] { cmdRefGeom(false, "planes"); }},
              {"csys", [this] { cmdCsys(); }},
              {"refPoint", [this] { cmdPoint(); }},
              {"paramCurve", [this] { cmdParam(false); }},
              {"paramSurface", [this] { cmdParam(true); }}});
    addRibbonButton(part, pl, "extrude", [this] { cmdExtrude(); });
    addRibbonButton(part, pl, "revolve", [this] { cmdRevolve(); });
    addRibbonButton(part, pl, "sweep", [this] { startFeature(sweep_); });
    addRibbonGroup(part, pl, "loftGroup",
          {{"loft", [this] { cmdLoft(); }}, {"draft", [this] { cmdDraft(); }}});
    addRibbonGroup(part, pl, "threadGroup",
          {{"thread", [this] { cmdThread(); }}, {"hole", [this] { cmdHole(); }}});
    addRibbonButton(part, pl, "gear", [this] { cmdGear(); });
    addRibbonButton(part, pl, "pulleyGroove", [this] { cmdPulleyGroove(); });
    addRibbonButton(part, pl, "freeform", [this] { cmdFreeform(); });
    addRibbonButton(part, pl, "fillet", [this] { cmdEdgeFeature(true); });
    addRibbonButton(part, pl, "chamfer", [this] { cmdEdgeFeature(false); });
    addRibbonButton(part, pl, "sheetRoundAll", [this] { cmdSheetRoundAll(); });
    addRibbonButton(part, pl, "shell", [this] { cmdShell(); });
    addRibbonButton(part, pl, "rib", [this] { startFeature(rib_); });
    addRibbonButton(part, pl, "thicken", [this] { cmdSheetOp(thicken_); });
    addRibbonButton(part, pl, "surfaceTrim", [this] { cmdSheetOp(surfaceTrim_); });
    addRibbonGroup(part, pl, "patternGroup",
          {{"patternLinear", [this] { cmdPattern(pattern_, "linear"); }},
           {"patternCircular", [this] { cmdPattern(pattern_, "circular"); }}});
    addRibbonButton(part, pl, "mirrorFeature", [this] { cmdPattern(mirror_, "linear"); });
    addRibbonButton(part, pl, "sheetMetal", [this] { cmdSheetMetal(); });
    auto* wall = addRibbonButton(part, pl, "sheetWall", [this] { startFeature(sheetWall_); });
    addRibbonMenuItem(wall, "sheetWallMenu", "sheetLoft", [this] { cmdSheetLoft(); });
    auto* flange = addRibbonButton(part, pl, "sheetFlange", [this] { cmdSheetFlange(false); });
    addRibbonMenuItem(flange, "sheetFlangeMenu", "sheetHem", [this] { cmdSheetFlange(true); });
    addRibbonMenuItem(flange, "sheetFlangeMenu", "sheetCorner", [this] { cmdSheetCorner(); });
    auto* bend = addRibbonButton(part, pl, "sheetBend", [this] {
        sheetBend_->setJogMode(false);
        startFeature(sheetBend_);
    });
    addRibbonMenuItem(bend, "sheetBendMenu", "sheetJog", [this] { cmdSheetJog(); });
    auto* cut = addRibbonButton(part, pl, "sheetCut", [this] { startFeature(sheetCut_); });
    addRibbonMenuItem(cut, "sheetCutMenu", "sheetForm", [this] { startFeature(sheetForm_); });
    addRibbonMenuItem(cut, "sheetCutMenu", "sheetFlatCut", [this] { cmdSheetFlatCut(); });
    addRibbonButton(part, pl, "sheetUnfold", [this] { cmdSheetUnfold(); })->setCheckable(true);
    addRibbonButton(part, pl, "section", [this] { cmdSection(); });
    addRibbonButton(part, pl, "measure", [this] { cmdMeasure(); });
    addRibbonGroup(part, pl, "roughnessGroup",
          {{"pmiRoughness", [this] { cmdAnnotation("roughness"); }},
           {"pmiRest", [this] { cmdRestRoughness(); }}});
    addRibbonGroup(part, pl, "geometricGroup",
          {{"pmiGeometric", [this] { cmdAnnotation("geometric"); }},
           {"pmiDatum", [this] { cmdAnnotation("datum"); }}});
    arrangePartRibbon(false);
    return part;
}

QWidget* MainWindow::buildSketchRibbon() {
    auto* sk = new QWidget;
    auto* sl = new QHBoxLayout(sk);
    sl->setContentsMargins(4, 2, 4, 2);
    auto* sel = addRibbonButton(sk, sl, "select", [this] { sketch_->setTool(SketchEditor::Tool::Select); });
    {
        auto* selMenu = new QMenu(sel);
        selMenu->setObjectName("selectMenu");
        QAction* all = ribbonRegistryAction(selMenu, "tool_selectAll", "selectAll");
        connect(all, &QAction::triggered, this, [this] { sketch_->selectAll(); });
        toolVariants_["selectAll"] = all;
        sel->setMenu(selMenu);
        sel->setPopupMode(QToolButton::MenuButtonPopup);
        sel->setMinimumSize(RIBBON_ICON_PX + 24, RIBBON_ICON_PX + 12);
    }
    addRibbonButton(sk, sl, "construction", [this] { sketch_->toggleConstruction(); });
    {
        auto* trim = addRibbonButton(sk, sl, "trim", [this] { sketch_->setTool(SketchEditor::Tool::Trim); });
        auto* trimMenu = new QMenu(trim);
        trimMenu->setObjectName("trimMenu");
        const std::pair<const char*, std::function<void()>> items[] = {
            {"extend", [this] { sketch_->startExtend(); }},
            {"split", [this] { sketch_->setTool(SketchEditor::Tool::Split); }},
            {"splitAll", [this] { sketch_->splitSelectionAtIntersections(); }},
            {"corner", [this] { sketch_->startCorner(); }}};
        for (const auto& [name, fn] : items) {
            QAction* a = ribbonRegistryAction(trimMenu, QString("tool_") + name, name);
            connect(a, &QAction::triggered, this, fn);
            toolVariants_[name] = a;
        }
        trim->setMenu(trimMenu);
        trim->setPopupMode(QToolButton::MenuButtonPopup);
        trim->setMinimumSize(RIBBON_ICON_PX + 24, RIBBON_ICON_PX + 12);
    }
    ribbonSeparator(sk, sl);
    addRibbonButton(sk, sl, "point", [this] { sketch_->setTool(SketchEditor::Tool::Point); });
    addRibbonButton(sk, sl, "line", [this] { sketch_->setTool(SketchEditor::Tool::Line); });
    addRibbonButton(sk, sl, "centerline", [this] { sketch_->setCenterlineTool(); });
    addRibbonGroup(sk, sl, "arcGroup",
          {{"tangentArc", [this] { sketch_->startTangentArc(); }},
           {"arc3", [this] { sketch_->setTool(SketchEditor::Tool::Arc3); }},
           {"arcCenter", [this] { sketch_->setTool(SketchEditor::Tool::ArcCenter); }}});
    addRibbonGroup(sk, sl, "circleGroup",
          {{"circle", [this] { sketch_->setTool(SketchEditor::Tool::Circle); }},
           {"circle3", [this] { sketch_->setTool(SketchEditor::Tool::Circle3); }},
           {"ellipse", [this] { sketch_->setTool(SketchEditor::Tool::Ellipse); }},
           {"ellipseArc", [this] { sketch_->setTool(SketchEditor::Tool::EllipseArc); }}});
    addRibbonGroup(sk, sl, "rectangleGroup",
          {{"rectangle", [this] { sketch_->setTool(SketchEditor::Tool::Rectangle); }},
           {"centerRectangle", [this] { sketch_->setTool(SketchEditor::Tool::CenterRectangle); }}});
    addRibbonGroup(sk, sl, "polygonGroup",
          {{"polygonInscribed", [this] { sketch_->setPolygonTool(true); }},
           {"polygonCircumscribed", [this] { sketch_->setPolygonTool(false); }},
           {"star", [this] { sketch_->setTool(SketchEditor::Tool::Star); }},
           {"slotCenters", [this] { sketch_->setSlotTool(SketchEditor::SlotMode::Centers); }},
           {"slotCenter", [this] { sketch_->setSlotTool(SketchEditor::SlotMode::Center); }},
           {"slotArc", [this] { sketch_->setSlotTool(SketchEditor::SlotMode::Arc); }}});
    addRibbonGroup(sk, sl, "splineGroup",
          {{"splineControl", [this] { sketch_->setTool(SketchEditor::Tool::SplineControl); }},
           {"splineThrough", [this] { sketch_->setTool(SketchEditor::Tool::SplineThrough); }},
           {"formulaCurve", [this] { sketch_->startFormulaCurve(); }}});
    addRibbonButton(sk, sl, "text", [this] { sketch_->setTool(SketchEditor::Tool::Text); });
    addRibbonGroup(sk, sl, "sketchFilletGroup",
          {{"sketchFillet", [this] { sketch_->startCornerTool(SketchEditor::Tool::SketchFillet); }},
           {"sketchChamfer", [this] { sketch_->startCornerTool(SketchEditor::Tool::SketchChamfer); }}});
    addRibbonButton(sk, sl, "offset", [this] { sketch_->startOffset(); });
    addRibbonGroup(sk, sl, "sketchPatternGroup",
          {{"sketchPatternLinear", [this] { sketch_->startPattern(false); }},
           {"sketchPatternCircular", [this] { sketch_->startPattern(true); }}});
    if (QToolButton* pg = buttons_["sketchPatternGroup"]) {
        pg->menu()->addSeparator();
        QAction* unlink = ribbonRegistryAction(pg->menu(), "tool_sketchUnlink", "sketchUnlink");
        connect(unlink, &QAction::triggered, this, [this] { sketch_->unlinkSelection(); });
        toolVariants_["sketchUnlink"] = unlink;
    }
    addRibbonButton(sk, sl, "mirror", [this] { sketch_->startMirror(); });
    addRibbonGroup(sk, sl, "sketchTransformGroup",
          {{"sketchMove", [this] { sketch_->setTool(SketchEditor::Tool::Move); }},
           {"sketchRotate", [this] { sketch_->setTool(SketchEditor::Tool::Rotate); }},
           {"sketchCopy", [this] { sketch_->setTool(SketchEditor::Tool::Copy); }},
           {"sketchScale", [this] { sketch_->setTool(SketchEditor::Tool::Scale); }}});
    addRibbonButton(sk, sl, "project", [this] { sketch_->setTool(SketchEditor::Tool::Project); });
    ribbonSeparator(sk, sl);
    {
        auto* dim = addRibbonButton(sk, sl, "dimension", [this] { sketch_->startDimensionFromSelection(); });
        auto* dimMenu = new QMenu(dim);
        dimMenu->setObjectName("dimensionToolMenu");
        auto fullyDefine = [this](bool splines) {
            auto r = api_sketch::of(model_->session()).sketchFullyDefine(sketch_->dimensionLabelLayout(), splines);
            if (!r) feedback_->fail(r.error());
            else if (r->empty()) showToast(text("ui.fullyDefine.none"));
            else showToast(text("ui.fullyDefine.done", {{"count", QString::number(r->size())}}));
            sketch_->refresh();
            sketch_->setTool(SketchEditor::Tool::Select);
        };
        for (const auto& [name, splines] : {std::pair<const char*, bool>{"fullyDefine", false}, {"fullyDefineAll", true}}) {
            QAction* a = ribbonRegistryAction(dimMenu, QString("tool_") + name, "fullyDefine");
            connect(a, &QAction::triggered, this, [fullyDefine, splines = splines] { fullyDefine(splines); });
            toolVariants_[name] = a;
        }
        dimMenu->addSeparator();
        QAction* under = ribbonRegistryAction(dimMenu, "tool_sketchUnderlay", "sketchUnderlay");
        connect(under, &QAction::triggered, this, &MainWindow::openUnderlayPanel);
        toolVariants_["sketchUnderlay"] = under;
        QAction* vec = ribbonRegistryAction(dimMenu, "tool_sketchImportVectors", "importVectors");
        connect(vec, &QAction::triggered, this, &MainWindow::openVectorImportPanel);
        toolVariants_["sketchImportVectors"] = vec;
        dimMenu->addSeparator();
        QAction* grid = ribbonRegistryAction(dimMenu, "tool_sketchGrid", "sketchGrid");
        grid->setCheckable(true);
        grid->setToolTip(grid->text() + QString::fromUtf8(" — ") + txt("ui.ribbon.sketchGridTip"));
        dimMenu->setToolTipsVisible(true);
        connect(grid, &QAction::triggered, this, [this] { sketch_->setGridOn(!sketch_->gridOn()); });
        toolVariants_["sketchGrid"] = grid;
        dim->setMenu(dimMenu);
        dim->setPopupMode(QToolButton::MenuButtonPopup);
        dim->setMinimumSize(RIBBON_ICON_PX + 24, RIBBON_ICON_PX + 12);
    }
    auto* consBtn = addRibbonButton(sk, sl, "constraints", [this] {
        if (auto* b = buttons_["constraints"]; b && b->menu()) b->showMenu();
    });
    auto* consMenu = new QMenu(consBtn);
    consMenu->setObjectName("constraintsMenu");
    for (const auto& c : sketchConstraintCommands()) {
        QAction* a = consMenu->addAction(commandIcon("constraint_" + c.type), c.menuText());
        a->setObjectName("actionConstraint_" + c.type);
        connect(a, &QAction::triggered, this, [this, t = c.type.toStdString()] { sketch_->applyConstraint(t); });
    }
    consMenu->addSeparator();
    QAction* show = ribbonRegistryAction(consMenu, "tool_showConstraints", "showConstraints");
    show->setCheckable(true);
    show->setChecked(true);
    connect(show, &QAction::triggered, this, [this] { sketch_->setConstraintsShown(!sketch_->constraintsShown()); });
    toolVariants_["showConstraints"] = show;
    consBtn->setMenu(consMenu);
    consBtn->setPopupMode(QToolButton::InstantPopup);
    for (const QString& n : sketchToolButtonNames()) {
        buttons_[n]->setCheckable(true);
        connect(buttons_[n], &QToolButton::clicked, this, [this] { syncSketchToolButtons(); });
    }
    sl->addStretch(1);
    auto* exit = addRibbonButton(sk, sl, "exitSketch", [this] { cmdExitSketch(); });
    QFont f = exit->font();
    f.setBold(true);
    exit->setFont(f);
    return sk;
}

void MainWindow::buildAssemblyRibbon() {
    auto* asmTab = new QWidget;
    auto* al = new QHBoxLayout(asmTab);
    al->setContentsMargins(4, 2, 4, 2);
    auto* insertBtn = addRibbonButton(asmTab, al, "insert", [this] {
        if (auto* b = buttons_["insert"]; b && b->menu()) b->showMenu();
    });
    insertMenu_ = new QMenu(insertBtn);
    insertMenu_->setObjectName("insertMenu");
    insertBtn->setMenu(insertMenu_);
    insertBtn->setPopupMode(QToolButton::InstantPopup);
    addRibbonButton(asmTab, al, "mate", [this] { cmdMate(); });
    ribbonSeparator(asmTab, al);
    addRibbonButton(asmTab, al, "asmSketch", [this] { cmdSketch(); });
    addRibbonButton(asmTab, al, "asmPlane", [this] { cmdRefGeom(true, "offset"); });
    addRibbonButton(asmTab, al, "asmAxis", [this] { cmdRefGeom(false, "twoPoints"); });
    addRibbonButton(asmTab, al, "asmCut", [this] { cmdExtrude(); });
    addRibbonButton(asmTab, al, "asmRevolveCut", [this] { cmdRevolve(); });
    addRibbonButton(asmTab, al, "asmFeaturePattern", [this] { cmdPattern(pattern_, "linear"); });
    auto* solution = addRibbonButton(asmTab, al, "asmSolution", [this] { cmdSolution(); });
    addRibbonMenuItem(solution, "asmSolutionMenu", "asmHole", [this] { cmdHole(); });
    addRibbonButton(asmTab, al, "weld", [this] { cmdWeld(); });
    addRibbonButton(asmTab, al, "asmFrame", [this] { cmdFrame(); });
    addRibbonButton(asmTab, al, "asmPattern", [this] { cmdInstancePattern(); });
    addRibbonButton(asmTab, al, "asmDrive", [this] { cmdAsmDrive(); });
    ribbonSeparator(asmTab, al);
    addRibbonButton(asmTab, al, "sectionAsm", [this] { cmdSection(); });
    addRibbonButton(asmTab, al, "asmRoughness", [this] { cmdAnnotation("roughness"); });
    addRibbonGroup(asmTab, al, "asmGeometricGroup",
          {{"asmPmiGeometric", [this] { cmdAnnotation("geometric"); }},
           {"asmPmiDatum", [this] { cmdAnnotation("datum"); }}});
    ribbonSeparator(asmTab, al);
    addRibbonButton(asmTab, al, "interference", [this] { cmdInterference(); });
    addRibbonButton(asmTab, al, "clearance", [this] { cmdClearance(); });
    addRibbonButton(asmTab, al, "elasticElements", [this] { cmdElasticElements(); });
    addRibbonButton(asmTab, al, "asmMeasure", [this] { cmdMeasure(); });
    {
        auto* ex = addRibbonButton(asmTab, al, "exploded", [this] { cmdExploded(); });
        ex->setCheckable(true);
        auto* exMenu = new QMenu(ex);
        exMenu->setObjectName("explodedMenu");
        QAction* again = ribbonRegistryAction(exMenu, "tool_explodeReset", "explodeReset");
        connect(again, &QAction::triggered, this, [this] { cmdExplodeReset(); });
        toolVariants_["explodeReset"] = again;
        exMenu->addSeparator();
        QAction* addView = ribbonRegistryAction(exMenu, "tool_explodedViewAdd", "exploded");
        connect(addView, &QAction::triggered, this, [this] { cmdExplodedViewAdd(); });
        toolVariants_["explodedViewAdd"] = addView;
        QAction* delView = ribbonRegistryAction(exMenu, "tool_explodedViewDelete", "exploded");
        connect(delView, &QAction::triggered, this, [this] { cmdExplodedViewDelete(); });
        toolVariants_["explodedViewDelete"] = delView;
        QAction* lines = ribbonRegistryAction(exMenu, "tool_explodeLines", "exploded");
        lines->setCheckable(true);
        connect(lines, &QAction::triggered, this, [this] { cmdExplodeLines(); });
        toolVariants_["explodeLines"] = lines;
        explodedMenu_ = exMenu;
        connect(exMenu, &QMenu::aboutToShow, this, [this] { rebuildExplodedMenu(); });
        ex->setMenu(exMenu);
        ex->setPopupMode(QToolButton::MenuButtonPopup);
        ex->setMinimumSize(RIBBON_ICON_PX + 24, RIBBON_ICON_PX + 12);
    }
    addRibbonButton(asmTab, al, "asmProperties", [this] {
        if (mode_ != Mode::Part || !assemblyActive()) return;
        propertiesPanel_->setInstance(tree_->selectedInstance().value_or(std::string()));
        setMode(Mode::Properties);
    });
    ribbonSeparator(asmTab, al);
    addRibbonButton(asmTab, al, "newSpecification", [this] {
        if (auto r = api_elements::of(model_->session()).addElement("specification"); !r) feedback_->fail(r.error());
    });
    al->addStretch(1);
    ribbon_->addTab(asmTab, txt("ui.common.assembly"));
}

void MainWindow::buildMachiningRibbon() {
    cam_ = new app_cam::MachiningMode(model_->session(), *view_, this);
    ribbon_->addTab(cam_->ribbonTab(), QString::fromUtf8(txt("ui.ribbon.machining")));
    ribbon_->setTabVisible(RIBBON_TAB_MACHINING, false);
    camDock_ = new QDockWidget(QString::fromUtf8(txt("ui.ribbon.machining")), this);
    camDock_->setObjectName("camDock");
    camDock_->setWidget(cam_->panel());
    addDockWidget(Qt::RightDockWidgetArea, camDock_);
    camDock_->hide();
    connect(cam_, &app_cam::MachiningMode::sceneChanged, this, [this] { rebuildScene(); });
}

void MainWindow::buildDrawingRibbon() {
    auto* drwTab = new QWidget;
    auto* dl = new QHBoxLayout(drwTab);
    dl->setContentsMargins(4, 2, 4, 2);
    auto* tb = addRibbonButton(drwTab, dl, "titleBlock", [this] {
        const bool on = buttons_["titleBlock"]->isChecked();
        showDrawingPanel(on, on);
    });
    tb->setCheckable(true);
    tb->setChecked(true);
    addRibbonMenuItem(tb, "titleBlockMenu", "addSheet", [this] {
        auto r = api_drawing::drawingsOf(model_->session()).addSheet();
        if (!r) feedback_->fail(r.error());
        else selectSheet(*r);
    });
    ribbonSeparator(drwTab, dl);
    auto* baseViewBtn = addRibbonButton(drwTab, dl, "baseView", [this] {
        if (auto* b = buttons_["baseView"]; b && b->menu()) b->showMenu();
    });
    baseViewMenu_ = new QMenu(baseViewBtn);
    baseViewMenu_->setObjectName("baseViewMenu");
    baseViewBtn->setMenu(baseViewMenu_);
    baseViewBtn->setPopupMode(QToolButton::InstantPopup);
    auto* threeBtn = addRibbonButton(drwTab, dl, "threeViews", [this] {
        if (auto* b = buttons_["threeViews"]; b && b->menu()) b->showMenu();
    });
    threeViewsMenu_ = new QMenu(threeBtn);
    threeViewsMenu_->setObjectName("threeViewsMenu");
    threeBtn->setMenu(threeViewsMenu_);
    threeBtn->setPopupMode(QToolButton::InstantPopup);
    addRibbonGroup(drwTab, dl, "projectedViewGroup",
          {{"projectedView", [this] { cmdProjectedView(); }},
           {"auxView", [this] { cmdAuxView(); }},
           {"localView", [this] { cmdLocalView(); }},
           {"detailView", [this] { cmdSectionView(true); }}});
    addRibbonGroup(drwTab, dl, "sectionViewGroup",
          {{"sectionView", [this] { cmdSectionView(false); }},
           {"steppedSection", [this] { cmdSteppedSection(); }},
           {"brokenSection", [this] { cmdBrokenSection(); }},
           {"localSection", [this] { cmdLocalSection(); }}});
    addRibbonButton(drwTab, dl, "viewBreak", [this] { cmdViewBreak(); });
    ribbonSeparator(drwTab, dl);
    auto* dimBtn = addRibbonButton(drwTab, dl, "drawingDimension", [this] {
        if (!drawingActive()) return;
        const bool on = buttons_["drawingDimension"]->isChecked();
        if (on) setDrawingTool(DrawingTool::None);
        dims_->setActive(on);
    });
    dimBtn->setCheckable(true);
    addRibbonMenuItem(dimBtn, "drawingDimensionMenu", "dimBaseline", [this] { cmdDimensionGroup("baseline"); });
    addRibbonMenuItem(dimBtn, "drawingDimensionMenu", "dimChain", [this] { cmdDimensionGroup("chain"); });
    addRibbonMenuItem(dimBtn, "drawingDimensionMenu", "dimOrdinate", [this] { cmdDimensionGroup("ordinate"); });
    addRibbonMenuItem(dimBtn, "drawingDimensionMenu", "dimHoleCallout", [this] { cmdHoleCallout(); });
    auto* modelDims = addRibbonButton(drwTab, dl, "modelDimensions", [this] { cmdModelDimensions(); });
    addRibbonMenuItem(modelDims, "modelDimensionsMenu", "modelMarks", [this] { cmdModelMarks(); });
    addRibbonMenuItem(modelDims, "modelDimensionsMenu", "placeBalloons", [this] { cmdPlaceBalloons(); });
    auto* undimBtn = addRibbonButton(drwTab, dl, "showUndimensioned", [this] {
        if (dims_) dims_->setShowUndimensioned(buttons_["showUndimensioned"]->isChecked());
    });
    undimBtn->setCheckable(true);
    addRibbonButton(drwTab, dl, "drawingMeasure", [this] { cmdDrawingMeasure(); })->setCheckable(true);
    ribbonSeparator(drwTab, dl);
    auto* rough = addRibbonButton(drwTab, dl, "drawingRoughness", [this] { cmdDrawingMark("roughness"); });
    addRibbonMenuItem(rough, "drawingRoughnessMenu", "drawingRestRoughness",
                [this] { cmdDrawingRestRoughness(); });
    auto* geo = addRibbonButton(drwTab, dl, "drawingGeometric", [this] { cmdDrawingMark("geometric"); });
    addRibbonMenuItem(geo, "drawingGeometricMenu", "drawingDatum", [this] { cmdDrawingMark("datum"); });
    addRibbonButton(drwTab, dl, "drawingBalloon", [this] { cmdDrawingBalloon(); });
    addRibbonButton(drwTab, dl, "drawingEdgeMark", [this] { cmdDrawingSign("edgeMark"); });
    addRibbonButton(drwTab, dl, "drawingCenterHole", [this] { cmdDrawingSign("centerHole"); });
    addRibbonButton(drwTab, dl, "drawingMassCenter", [this] { cmdDrawingSign("massCenter"); });
    addRibbonButton(drwTab, dl, "partsList", [this] { cmdPartsList(); });
    ribbonSeparator(drwTab, dl);
    addRibbonButton(drwTab, dl, "drawingSelect", [this] { cmdDrawingSelect(); });
    auto* textBtn = addRibbonButton(drwTab, dl, "sheetText", [this] {
        if (texts_) texts_->setPlacing(buttons_["sheetText"]->isChecked());
    });
    textBtn->setCheckable(true);
    auto* tableBtn = addRibbonButton(drwTab, dl, "sheetTable", [this] {
        if (tables_) tables_->setPlacing(buttons_["sheetTable"]->isChecked());
    });
    tableBtn->setCheckable(true);
    addRibbonGroup(drwTab, dl, "drawingConsGroup",
          {{"consLine", [this] { if (drawingActive()) cons_->setPlacing("line"); }},
           {"consCircle", [this] { if (drawingActive()) cons_->setPlacing("circle"); }},
           {"consArc", [this] { if (drawingActive()) cons_->setPlacing("arc"); }},
           {"consPitch", [this] { if (drawingActive()) cons_->setPlacing("pitchCircle"); }},
           {"consAxis", [this] { if (drawingActive()) cons_->setPlacing("axis"); }}});
    dl->addStretch(1);
    ribbon_->addTab(drwTab, txt("ui.ribbon.drawing"));
}

void MainWindow::buildAnalysisRibbon() {
    auto* tab = new QWidget;
    auto* l = new QHBoxLayout(tab);
    l->setContentsMargins(4, 2, 4, 2);
    addRibbonButton(tab, l, "study", [this] { cmdStudy(); });
    addRibbonButton(tab, l, "studyResult", [this] { cmdStudyResult(); })->setCheckable(true);
    l->addStretch(1);
    ribbon_->addTab(tab, txt("ui.ribbon.analysis"));
}

void MainWindow::buildMotionRibbon() {
    auto* tab = new QWidget;
    auto* l = new QHBoxLayout(tab);
    l->setContentsMargins(4, 2, 4, 2);
    addRibbonButton(tab, l, "motion", [this] { cmdMotionNew(); });
    addRibbonButton(tab, l, "motionRock", [this] { cmdMotionRock(); });
    addRibbonButton(tab, l, "motionExtremes", [this] { cmdMotionExtremes(); });
    addRibbonButton(tab, l, "motionVideo", [this] {
        if (!motionOpen()) {
            const auto d = api::core(model_->session()).document().document;
            if (d->active().motions().empty()) return showToast(txt("ui.motion.noStudy"), ToastKind::Warning);
            openMotion(d->active().motions().back().id());
        }
        if (auto* b = motion_->commandPanel()->findChild<QPushButton*>("motionVideo")) b->click();
    });
    l->addStretch(1);
    ribbon_->addTab(tab, txt("ui.ribbon.motionTab"));
}

void MainWindow::buildQuickAccess() {
    auto* quick = new QWidget;
    auto* ql = new QHBoxLayout(quick);
    ql->setContentsMargins(2, 0, 8, 0);
    ql->setSpacing(0);
    addRibbonButton(quick, ql, "new", [this] { cmdNew(); });
    addRibbonButton(quick, ql, "open", [this] { cmdOpen(); });
    auto* save = addRibbonButton(quick, ql, "save", [this] { cmdSave(); });
    auto* saveMenu = new QMenu(save);
    QAction* saveAs = ribbonRegistryAction(saveMenu, "actionSaveAsQuick", "save");
    connect(saveAs, &QAction::triggered, this, [this] { cmdSaveAs(); });
    save->setMenu(saveMenu);
    save->setPopupMode(QToolButton::MenuButtonPopup);
    addRibbonButton(quick, ql, "undo", [this] { cmdUndo(); });
    addRibbonButton(quick, ql, "redo", [this] { cmdRedo(); });
    addRibbonButton(quick, ql, "rebuild", [this] {
        if (api::core(model_->session()).rebuild()) model_->noteRecomputeRequested();
    });
    ribbonSeparator(quick, ql);
    auto* newPart = addRibbonButton(quick, ql, "newPart", [this] { tree_->addPart(); });
    {
        auto* m = new QMenu(newPart);
        m->setObjectName("newPartMenu");
        QAction* plain = ribbonRegistryAction(m, "actionNewPlainPart", "newPart");
        connect(plain, &QAction::triggered, this, [this] { tree_->addPart(); });
        QAction* sheet = ribbonRegistryAction(m, "actionNewSheetPart", "sheetMetal");
        connect(sheet, &QAction::triggered, this, [this] { tree_->addPart(true); });
        newPart->setMenu(m);
        newPart->setPopupMode(QToolButton::MenuButtonPopup);
    }
    addRibbonButton(quick, ql, "newAssembly", [this] {
        if (auto r = api_elements::of(model_->session()).addElement("assembly"); !r) feedback_->fail(r.error());
    });
    auto* newMachining = addRibbonButton(quick, ql, "newMachining", [this] {
        const auto held = api::core(model_->session()).document().document;
        if (auto r = api_cam::of(model_->session()).addMachining(held->active().id()); !r) feedback_->fail(r.error());
    });
    newMachining->setText(QString::fromUtf8(txt("ui.cam.new")));
    newMachining->setToolTip(QString::fromUtf8(txt("ui.cam.new")));
    addRibbonButton(quick, ql, "newDrawing", [this] {
        auto& s = model_->session();
        api::Json def = api::Json::object();
        const auto nd = newDrawingDefinition(appSettings_->value("drawing/standard").toString(), appSettings_->value("drawing/projection").toString());
        if (!nd.standard.empty()) def["standard"] = nd.standard;
        if (!nd.projection.empty()) def["projection"] = nd.projection;
        api::core(s).beginGroup("undo.addElement");
        auto r = api_elements::of(s).addElement("drawing");
        if (r && !def.empty())
            if (auto u = api_drawing::drawingsOf(s).updateDrawing(def); !u) feedback_->fail(u.error());
        if (const auto tb = appSettings_->titleBlockDefaults(); r && !tb.empty()) {
            const auto held = api::core(s).document().document;
            if (held && held->active().isDrawing() && !held->active().sheets().empty()) {
                const std::string sheetId = held->active().sheets().front().id();
                api::Json j = api::Json::object();
                for (const auto& [k, v] : tb) j[k] = v;
                if (auto u = api_drawing::drawingsOf(s).updateSheet(sheetId, api::Json{{"titleBlock", j}}); !u) feedback_->fail(u.error());
            }
        }
        api::core(s).endGroup();
        if (!r) feedback_->fail(r.error());
    });
    ribbon_->setCornerWidget(quick, Qt::TopLeftCorner);
}

void MainWindow::buildViewCorner() {
    auto* viewBox = new QWidget;
    auto* vl = new QHBoxLayout(viewBox);
    vl->setContentsMargins(8, 0, 2, 0);
    vl->setSpacing(0);
    auto* iso = addRibbonButton(viewBox, vl, "isoView", [this] { standardViewFit(StandardView::Iso); });
    iso->setIcon(commandIcon("views"));
    iso->setToolButtonStyle(Qt::ToolButtonIconOnly);
    {
        auto* isoMenu = new QMenu(iso);
        isoMenu->setObjectName("isoViewMenu");
        const StandardView isoViews[] = {StandardView::Front, StandardView::Back, StandardView::Left, StandardView::Right,
                                         StandardView::Top,   StandardView::Bottom, StandardView::Iso};
        int isoK = 1;
        for (const StandardView sv : isoViews) {
            const QString object = QString("isoView%1").arg(isoK++);
            const CommandSpec* c = ribbonSpec(object);
            QAction* a = isoMenu->addAction(c ? commandTitle(*c) : object);
            a->setObjectName(object);
            connect(a, &QAction::triggered, this, [this, sv] { standardViewFit(sv); });
        }
        isoMenu->addSeparator();
        const CommandSpec* pc = ribbonSpec("isoViewPerspective");
        perspectiveAction_ = isoMenu->addAction(pc ? commandTitle(*pc) : QString("isoViewPerspective"));
        perspectiveAction_->setObjectName("isoViewPerspective");
        perspectiveAction_->setCheckable(true);
        perspectiveAction_->setShortcuts(pc ? commandShortcuts(*pc) : QList<QKeySequence>{QKeySequence("Ctrl+9")});
        perspectiveAction_->setProperty("keyAction", true);
        perspectiveAction_->setShortcutContext(Qt::WindowShortcut);
        addAction(perspectiveAction_);
        connect(perspectiveAction_, &QAction::toggled, this, [this](bool on) { setPerspective(on); });
        const CommandSpec* fc = ribbonSpec("viewShowForces");
        forcesAction_ = isoMenu->addAction(fc ? commandTitle(*fc) : QString("viewShowForces"));
        forcesAction_->setObjectName("viewShowForces");
        forcesAction_->setCheckable(true);
        connect(forcesAction_, &QAction::toggled, this, [this](bool) { rebuildScene(); });
        iso->setMenu(isoMenu);
        iso->setPopupMode(QToolButton::MenuButtonPopup);
    }
    addRibbonButton(viewBox, vl, "fit", [this] { view_->fitAll(true); });
    auto* styleBtn = addRibbonButton(viewBox, vl, "displayStyle", [this] {
        if (auto* b = buttons_["displayStyle"]; b && b->menu()) b->showMenu();
    });
    auto* styleBtnMenu = new QMenu(styleBtn);
    styleBtnMenu->setObjectName("displayStyleMenu");
    styleActions_ = new QActionGroup(this);
    const std::pair<DisplayStyle, const char*> styles[] = {{DisplayStyle::ShadedEdges, txt("ui.common.shadedWithEdges")},
                                                           {DisplayStyle::Shaded, txt("ui.common.shaded")},
                                                           {DisplayStyle::HiddenRemoved, txt("ui.common.hiddenLinesRemoved")},
                                                           {DisplayStyle::HiddenDashed, txt("ui.common.hiddenLinesDashed")},
                                                           {DisplayStyle::Wireframe, txt("ui.common.wireframe")},
                                                           {DisplayStyle::Textured, txt("ui.view.styleTextured")}};
    for (const auto& [st, label] : styles) {
        const QString n = styleName(st);
        QAction* a = styleBtnMenu->addAction(commandIcon("style_" + n), QString::fromUtf8(label));
        a->setObjectName("actionStyle" + n.left(1).toUpper() + n.mid(1));
        a->setCheckable(true);
        styleActions_->addAction(a);
        connect(a, &QAction::triggered, this, [this, st = st] { setDisplayStyle(st); });
    }
    styleBtnMenu->addSeparator();
    analysisActions_ = new QActionGroup(this);
    analysisActions_->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    for (const ViewAnalysis an : {ViewAnalysis::Draft, ViewAnalysis::Curvature, ViewAnalysis::Zebra}) {
        const QString n = analysisName(an);
        QAction* a = ribbonRegistryAction(styleBtnMenu, "actionAnalysis" + n.left(1).toUpper() + n.mid(1), "analysis_" + n);
        a->setCheckable(true);
        analysisActions_->addAction(a);
        connect(a, &QAction::triggered, this, [this, an, a] { setViewAnalysis(a->isChecked() ? an : ViewAnalysis::None); });
    }
    styleBtnMenu->addSeparator();
    QAction* partAnnotations = ribbonRegistryAction(styleBtnMenu, "actionPartAnnotations", "pmiRoughness");
    partAnnotations->setCheckable(true);
    connect(partAnnotations, &QAction::toggled, this, [this](bool on) {
        partAnnotations_ = on;
        refreshAnnotations();
    });
    styleBtn->setMenu(styleBtnMenu);
    styleBtn->setPopupMode(QToolButton::InstantPopup);
    {
        DisplayStyle initial = DisplayStyle::ShadedEdges;
        if (auto s = styleFromName(appSettings_->displayStyle().toStdString())) initial = *s;
        setDisplayStyle(initial);
    }
    auto* filterBtn = addRibbonButton(viewBox, vl, "selectionFilter", [this] { setSelectionFilter(SelectionFilter::All); });
    {
        auto* m = new QMenu(filterBtn);
        m->setObjectName("selectionFilterMenu");
        filterActions_ = new QActionGroup(this);
        for (SelectionFilter f : allSelectionFilters()) {
            QAction* a = m->addAction(commandIcon(selectionFilterIcon(f)), QString::fromUtf8(txt(selectionFilterLabel(f))));
            a->setObjectName(QString("actionSelFilter") + selectionFilterName(f));
            a->setCheckable(true);
            a->setChecked(f == SelectionFilter::All);
            a->setShortcutContext(Qt::WindowShortcut);
            filterActions_->addAction(a);
            addAction(a);
            connect(a, &QAction::triggered, this, [this, f] { setSelectionFilter(f); });
        }
        filterBtn->setMenu(m);
        filterBtn->setPopupMode(QToolButton::MenuButtonPopup);
        filterBtn->setIcon(commandIcon(selectionFilterIcon(SelectionFilter::All)));
        filterBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
        applyFilterKeys();
    }
    addRibbonButton(viewBox, vl, "variables", [this] {
        variables_->widget()->setVisible(!variables_->widget()->isVisible());
        if (variables_->widget()->isVisible()) openSidePanel(variables_->widget(), RIGHT_PANEL_W);
    });
    ribbon_->setCornerWidget(viewBox, Qt::TopRightCorner);
}

void MainWindow::buildMoldRibbon() {
    auto* tab = new QWidget;
    tab->setObjectName("moldRibbonPage");
    auto* l = new QHBoxLayout(tab);
    l->setContentsMargins(4, 2, 4, 2);
    addRibbonButton(tab, l, "moldDraftAnalysis", [this] { cmdDraftAnalysis(); });
    addRibbonButton(tab, l, "moldPartingLine", [this] { cmdMoldFeature(doc::FeatureType::PartingLine); });
    addRibbonButton(tab, l, "moldMold", [this] { cmdMoldFeature(doc::FeatureType::Mold); });
    addRibbonButton(tab, l, "moldSide", [this] { cmdMoldFeature(doc::FeatureType::MoldSide); });
    addRibbonButton(tab, l, "moldInsert", [this] { cmdMoldFeature(doc::FeatureType::MoldInsert); });
    addRibbonButton(tab, l, "moldFeed", [this] { cmdMoldFeature(doc::FeatureType::MoldFeed); });
    addRibbonButton(tab, l, "moldAssemble", [this] { cmdAssembleMold(); });
    addRibbonButton(tab, l, "moldOpening", [this] { cmdMoldOpening(); });
    addRibbonButton(tab, l, "moldCheck", [this] { cmdMoldCheck(); });
    addRibbonButton(tab, l, "moldDrawing", [this] { cmdMoldDrawing(); });
    l->addStretch(1);
    ribbon_->addTab(tab, txt("ui.ribbon.mold"));
}

void MainWindow::buildRibbon() {
    QWidget* part = buildPartRibbon();
    QWidget* sk = buildSketchRibbon();
    ribbon_->addTab(part, txt("ui.common.part"));
    ribbon_->addTab(sk, txt("ui.common.sketch"));
    buildAssemblyRibbon();
    buildDrawingRibbon();
    buildAnalysisRibbon();
    buildMachiningRibbon();
    buildMotionRibbon();
    buildMoldRibbon();
    buildQuickAccess();
    buildViewCorner();
    ribbon_->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ribbon_->tabBar(), &QWidget::customContextMenuRequested, this,
            [this](const QPoint& p) { showRibbonTabsMenu(ribbon_->tabBar()->mapToGlobal(p)); });
    applyRibbonTabs();
    const int tabH = ribbon_->tabBar()->sizeHint().height();
    for (const char* n : {"new", "open", "save", "undo", "redo", "rebuild", "newPart", "newAssembly", "newDrawing", "isoView", "fit", "displayStyle", "selectionFilter", "variables"}) {
        QToolButton* b = buttons_[n];
        b->setIconSize(QSize(QUICK_ICON_PX, QUICK_ICON_PX));
        b->setMinimumSize(0, 0);
        b->setFixedSize(std::max(tabH, QUICK_ICON_PX + 6) + (b->menu() ? 10 : 0), std::max(tabH, QUICK_ICON_PX + 6));
    }
}

const std::vector<QString>& MainWindow::sketchToolButtonNames() {
    static const std::vector<QString> names = {"select", "construction", "trim", "point", "line", "centerline", "rectangleGroup",
                                               "polygonGroup", "circleGroup", "arcGroup", "splineGroup", "text", "mirror", "sketchTransformGroup", "sketchFilletGroup", "sketchPatternGroup",
                                               "offset", "project", "dimension", "constraints"};
    return names;
}

void MainWindow::syncSketchToolButtons() {
    using Tool = SketchEditor::Tool;
    QString active;
    if (mode_ == Mode::Sketch) {
        switch (sketch_->tool()) {
            case Tool::Select: active = "select"; break;
            case Tool::Construction: active = "construction"; break;
            case Tool::Trim:
            case Tool::Extend:
            case Tool::Split:
            case Tool::Corner: active = "trim"; break;
            case Tool::Point: active = "point"; break;
            case Tool::Line: active = sketch_->centerline() ? "centerline" : "line"; break;
            case Tool::Rectangle:
            case Tool::CenterRectangle: active = "rectangleGroup"; break;
            case Tool::Polygon:
            case Tool::Star:
            case Tool::Slot: active = "polygonGroup"; break;
            case Tool::Circle:
            case Tool::Circle3:
            case Tool::Ellipse:
            case Tool::EllipseArc: active = "circleGroup"; break;
            case Tool::Arc3:
            case Tool::ArcCenter:
            case Tool::TangentArc: active = "arcGroup"; break;
            case Tool::SplineControl:
            case Tool::SplineThrough: active = "splineGroup"; break;
            case Tool::Text: active = "text"; break;
            case Tool::Mirror: active = "mirror"; break;
            case Tool::Move:
            case Tool::Rotate:
            case Tool::Copy:
            case Tool::Scale: active = "sketchTransformGroup"; break;
            case Tool::PatternLinear:
            case Tool::PatternCircular: active = "sketchPatternGroup"; break;
            case Tool::SketchFillet:
            case Tool::SketchChamfer: active = "sketchFilletGroup"; break;
            case Tool::Offset: active = "offset"; break;
            case Tool::Project: active = "project"; break;
            case Tool::Dimension: active = "dimension"; break;
            case Tool::Constraint: active = "constraints"; break;
        }
    }
    const bool constructionOn = mode_ == Mode::Sketch && sketch_->constructionMode();
    for (const QString& n : sketchToolButtonNames())
        if (QToolButton* b = ribbonButton(n)) b->setChecked(n == active || (n == "construction" && constructionOn));
}

}
