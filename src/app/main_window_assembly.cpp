// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/busy_indicator_api.h"
#include "app/main_window.h"

#include "app_widgets/captions.h"
#include "app_library/candidates_api.h"
#include "app/document_hub.h"

#include "app/part_tool.h"
#include "api_sketch/sketch_ops.h"
#include "api/core.h"
#include "api_assembly/assembly_state.h"
#include "api_net/server.h"
#include "api_elements/elements.h"
#include "api_exchange_freecad/freecad.h"
#include "api_features/features.h"
#include "api_geometry/geometry.h"
#include "api_links/links.h"
#include "api_sections/sections.h"
#include "api_variables/variables.h"
#include "app_view/scene.h"
#include "app_widgets/selection_field_api.h"

#include "app_service/constraint_commands.h"
#include "app_widgets/hotkeys_table.h"
#include "app_widgets/icons.h"
#include "app_widgets/keys.h"
#include "app_widgets/messages.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/theme.h"
#include "app_assembly/mate_logic_api.h"
#include "app_assembly/motion_panel_api.h"
#include "app_features/measure_panel_api.h"
#include "app_features/study_panel_api.h"

#include <algorithm>

#include <QApplication>
#include <QMenu>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTabBar>
#include <QTimer>

#include "app/app_data.h"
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
#include <QTreeWidgetItemIterator>

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <numbers>
#include <tuple>

namespace construe::app {

bool MainWindow::assemblyActive() const { return model_->doc()->active().isAssembly(); }

PickTarget MainWindow::assemblyPick(PickTarget t) const {
    if (!assemblyActive() || t.body.empty()) return t;
    if (t.kind != PickTarget::Kind::Face && t.kind != PickTarget::Kind::Edge && t.kind != PickTarget::Kind::Vertex) return t;
    const auto slash = t.body.rfind('/');
    if (slash == std::string::npos) return t;
    const std::string path = t.body.substr(0, slash);
    if (t.name.rfind(path + "/", 0) != 0) t.name = path + "/" + t.name;
    return t;
}

void MainWindow::updateElementKindUi() {
    if (measure_ && measure_->widget()->isVisible() && api::core(model_->session()).document().document->active().id() != measureElement_) measure_->widget()->hide();
    if (study_ && !study_->study().empty()) {
        const auto held = api::core(model_->session()).document().document;
        const auto& act = held->active();
        if (std::none_of(act.studies().begin(), act.studies().end(), [&](const Json& st) { return st.value("id", std::string()) == study_->study(); }))
            study_->close();
    }
    const bool asmActive = assemblyActive();
    const bool drwActive = drawingActive();
    {
        const auto held = api::core(model_->session()).document().document;
        const auto& el = held->active();
        ribbon_->setTabVisible(RIBBON_TAB_ANALYSIS, !el.isDrawing() && !el.isSpecification());
        ribbon_->setTabVisible(RIBBON_TAB_MOTION, el.kind() == "assembly");
        if (motionOpen() && (el.kind() != "assembly" || std::none_of(el.motions().begin(), el.motions().end(), [&](const doc::MotionStudy& m) {
                                                         return m.id() == motion_->study();
                                                     })))
            closeMotion();
    }
    if (asmActive) rebuildInsertMenu();
    syncExplodedButton();
    refreshDrawing();
    updateAvailability();
    followRibbonMode();
}

void MainWindow::followRibbonMode() {
    if (!ribbon_) return;
    const int modeTab = ribbonTabForMode(mode_, ribbonElement(), study_ && !study_->study().empty(), motionOpen());
    if (cam_) {
        const auto held = api::core(model_->session()).document().document;
        const bool machining = held->active().isMachining();
        cam_->sync();
        ribbon_->setTabVisible(RIBBON_TAB_MACHINING, machining);
        if (camDock_) camDock_->setVisible(machining);
    }
    const bool autoSwitch = !appSettings_ || appSettings_->autoSwitchPanels();
    const int current = ribbon_->currentIndex();
    const int want = ribbonTabAfterModeChange(ribbonModeTab_, modeTab, current, autoSwitch);
    ribbonModeTab_ = modeTab;
    applyRibbonTabs();
    if (want != ribbon_->currentIndex() && ribbon_->isTabVisible(want)) ribbon_->setCurrentIndex(want);
}

void MainWindow::applyRibbonTabs() {
    if (!ribbon_) return;
    const QStringList hidden = appSettings_ ? appSettings_->value("view/hiddenRibbonTabs").toStringList() : QStringList();
    const bool autoSwitch = !appSettings_ || appSettings_->autoSwitchPanels();
    const int current = ribbon_->currentIndex();
    const int n = std::min(ribbon_->count(), int(std::size(app::RIBBON_TABS)));
    int firstShown = -1;
    for (int i = 0; i < n; ++i) {
        const bool shown = !hidden.contains(QLatin1String(app::RIBBON_TABS[i].id)) || (autoSwitch && i == ribbonModeTab_);
        if (ribbon_->isTabVisible(i) != shown) ribbon_->setTabVisible(i, shown);
        if (shown && firstShown < 0) firstShown = i;
    }
    if (current >= 0 && ribbon_->isTabVisible(current)) {
        if (ribbon_->currentIndex() != current) ribbon_->setCurrentIndex(current);
        return;
    }
    const int to = ribbonModeTab_ >= 0 && ribbonModeTab_ < n && ribbon_->isTabVisible(ribbonModeTab_) ? ribbonModeTab_ : firstShown;
    if (to >= 0) ribbon_->setCurrentIndex(to);
}

void MainWindow::showRibbonTabsMenu(const QPoint& globalPos) {
    if (!appSettings_) return;
    const QStringList hidden = appSettings_->value("view/hiddenRibbonTabs").toStringList();
    QMenu menu(this);
    menu.setObjectName("ribbonTabsMenu");
    for (const auto& t : app::RIBBON_TABS) {
        const QString id = QLatin1String(t.id);
        QAction* a = menu.addAction(txt(t.label));
        a->setObjectName(QString("ribbonTab_") + t.id);
        a->setCheckable(true);
        a->setChecked(!hidden.contains(id));
        a->setEnabled(!app::ribbonTabLastShown(hidden, id));
        connect(a, &QAction::toggled, this, [this, id](bool on) {
            appSettings_->set("view/hiddenRibbonTabs", app::ribbonTabsHidden(appSettings_->value("view/hiddenRibbonTabs").toStringList(), id, !on));
        });
    }
    menu.addSeparator();
    QAction* all = menu.addAction(txt("ui.ribbon.tabsShowAll"));
    all->setObjectName("ribbonTabsShowAll");
    all->setEnabled(!hidden.isEmpty());
    connect(all, &QAction::triggered, this, [this] { appSettings_->set("view/hiddenRibbonTabs", QStringList()); });
    menu.exec(globalPos);
}

void MainWindow::rebuildInsertMenu() {
    for (QAction* old : insertMenu_->actions()) {
        insertMenu_->removeAction(old);
        old->deleteLater();
    }
    const auto d = api::core(model_->session()).document().document;
    std::vector<app_library::ComponentCandidate> all;
    for (const auto& e : d->elements()) all.push_back({e.id(), e.name(), e.kind()});
    for (const auto& e : app_library::componentCandidates(all, [&](const std::string& el) { return api_assembly::of(model_->session()).insertWouldCycle(el); })) {
        QAction* a = insertMenu_->addAction(commandIcon(e.kind == "assembly" ? "assembly" : "part"), QString::fromStdString(e.name));
        a->setObjectName(QString("insert_%1").arg(d->elementIndex(e.id) + 1));
        connect(a, &QAction::triggered, this, [this, id = e.id] {
            const bool nonEmpty = !api::core(model_->session()).document().document->active().instances().empty();
            auto r = api_assembly::of(model_->session()).insertInstance(api::Json{{"element", id}});
            if (!r) feedback_->fail(r.error());
            else if (nonEmpty) startMateSeries(*r);
        });
    }
    insertMenu_->addSeparator();
    QAction* ic = insertMenu_->addAction(commandIcon("part"), txt("ui.assembly.newPartInContext"));
    ic->setObjectName("insertInContext");
    connect(ic, &QAction::triggered, this, [this] {
        auto r = api_assembly::of(model_->session()).insertPartInContext();
        if (!r) {
            feedback_->fail(r.error());
            return;
        }
        editPartInContext((*r)["element"].get<std::string>());
    });
    QAction* ff = insertMenu_->addAction(txt("ui.common.fromFile"));
    ff->setObjectName("insertFromFile");
    connect(ff, &QAction::triggered, this, [this] { insertFromFile(); });
    QAction* fl = insertMenu_->addAction(commandIcon("insertFromLibrary"), txt("ui.assembly.fromLibrary"));
    fl->setObjectName("insertFromLibrary");
    connect(fl, &QAction::triggered, this, [this] { openLibrary(); });
    insertMenu_->setToolTipsVisible(true);
    updateAvailability();
}

void MainWindow::openInstanceFromAssembly(const std::string& instanceId) {
    const auto a = api_assembly::of(model_->session()).assembly();
    const auto* e = a ? a->find(instanceId) : nullptr;
    if (!e) return;
    if (doc::isLibraryRef(e->file)) {
        if (e->path.find('/') == std::string::npos) openLibraryReplace(instanceId);
        else showToast(text("ui.library.noOpen", {{"name", QString::fromStdString(e->name)}}));
        return;
    }
    if (e->error) return;
    if (e->file.empty()) {
        const std::string elementId = e->element;
        openElementInThisWindow(elementId);
        return;
    }
    const QString path = QString::fromStdString(e->file);
    MainWindow* w = windowFor(path);
    if (!w) {
        w = new MainWindow(testMode_);
        w->setAttribute(Qt::WA_DeleteOnClose);
        w->openPath(path);
        w->show();
    }
    api_elements::of(w->model().session()).setActiveElement(e->element);
    w->raise();
    w->activateWindow();
}

MainWindow* MainWindow::windowFor(const QString& path) {
    const QString want = QFileInfo(path).absoluteFilePath();
    for (QWidget* t : QApplication::topLevelWidgets())
        if (auto* w = qobject_cast<MainWindow*>(t))
            if (auto p = api::core(w->model().session()).path(); p && QFileInfo(QString::fromStdString(*p)).absoluteFilePath() == want) return w;
    return nullptr;
}

void MainWindow::insertFromFile() {
    if (!api::core(model_->session()).path()) {
        feedback_->fail(Error("API_NO_PATH"));
        return;
    }
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    const QString path = QFileDialog::getOpenFileName(this, txt("ui.assembly.insertFromFile"), {},
                                                      QString(txt("ui.common.construeDocumentConstrue")) + ";;FreeCAD (*.FCStd)", nullptr, opt);
    if (path.isEmpty()) return;
    const bool freecad = path.endsWith(".fcstd", Qt::CaseInsensitive);
    auto d = freecad ? api_exchange_freecad::of(model_->session()).fcstdElements(path.toStdString()) : api_links::of(model_->session()).fileElements(path.toStdString());
    if (!d) {
        feedback_->fail(d.error(), FailDetails().onFile(path));
        return;
    }
    d->erase(std::remove_if(d->begin(), d->end(), [](const auto& e) { return !app_library::isComponentKind(e.kind); }), d->end());
    if (d->empty()) {
        feedback_->fail(Error("API_NOT_COMPONENT"));
        return;
    }
    std::string element;
    if (d->size() == 1) {
        element = d->front().id;
    } else {
        QMenu menu(this);
        menu.setObjectName("insertFileMenu");
        for (const auto& e : *d) {
            QAction* a = menu.addAction(commandIcon(e.kind == "assembly" ? "assembly" : "part"), QString::fromStdString(e.name));
            a->setData(QString::fromStdString(e.id));
        }
        QAction* chosen = menu.exec(QCursor::pos());
        if (!chosen) return;
        element = chosen->data().toString().toStdString();
    }
    const bool nonEmpty = !api::core(model_->session()).document().document->active().instances().empty();
    if (freecad) {
        auto r = api_exchange_freecad::of(model_->session()).insertFromFcstd(path.toStdString(), element);
        if (!r) {
            feedback_->fail(r.error(), FailDetails().onFile(path));
            return;
        }
        if (!fcstdReport_) {
            fcstdReport_ = app_service::createExchangeReportWindow(this);
            registerSeparateWindow(fcstdReport_->widget());
        }
        fcstdReport_->open(text("ui.fcstdReport.insert", {{"file", QFileInfo(path).fileName()}}).toStdString(), r->entries);
        if (nonEmpty && !r->instance.empty()) startMateSeries(r->instance);
        return;
    }
    auto r = api_assembly::of(model_->session()).insertInstance(api::Json{{"file", path.toStdString()}, {"element", element}});
    if (!r) feedback_->fail(r.error());
    else if (nonEmpty) startMateSeries(*r);
}

void MainWindow::checkLinks() {
    const auto changed = api_links::of(model_->session()).linkChanges();
    QStringList names;
    for (const auto& p : changed) names << QFileInfo(QString::fromStdString(p)).fileName();
    if (names.isEmpty() || names == notifiedLinks_) {
        if (names.isEmpty()) notifiedLinks_.clear();
        return;
    }
    notifiedLinks_ = names;
    showToast(text("ui.links.changed", {{"files", names.join(", ")}}), false, {{text("action.refreshLinks"), [this] {
                  notifiedLinks_.clear();
                  if (auto r = api_links::of(model_->session()).refreshLinks(); !r) feedback_->fail(r.error());
                  else model_->noteRecomputeRequested();
              }}});
}

void MainWindow::editPartInContext(const std::string& partId) {
    const auto d = api::core(model_->session()).document().document;
    const std::string from = d->active().id();
    const QString asmName = QString::fromStdString(d->active().name());
    const int i = d->elementIndex(partId);
    if (i < 0) return;
    const QString name = QString::fromStdString(d->elements()[size_t(i)].name());
    if (auto r = api_elements::of(model_->session()).setActiveElement(partId); !r) {
        feedback_->fail(r.error());
        return;
    }
    contextPart_ = partId;
    contextAssembly_ = from;
    showToast(text("ui.context.editing", {{"name", name}, {"assembly", asmName}}), false,
              {{text("action.backToAssembly"), [this, from] { api_elements::of(model_->session()).setActiveElement(from); }}});
}

void MainWindow::exitPartContext() {
    const std::string to = contextAssembly_;
    contextPart_.clear();
    contextAssembly_.clear();
    if (to.empty()) return;
    if (auto r = api_elements::of(model_->session()).setActiveElement(to); !r) feedback_->fail(r.error());
}

void MainWindow::editInstanceInContext(const std::string& instanceId) {
    const auto d = api::core(model_->session()).document().document;
    const std::string asmId = d->active().id();
    std::string part;
    for (const auto& in : d->active().instances())
        if (in.id() == instanceId) part = in.refElement();
    if (part.empty()) return;
    if (auto r = api_assembly::of(model_->session()).setPartContext(part, api::Json{{"assembly", asmId}, {"instance", instanceId}}); !r) {
        feedback_->fail(r.error(), FailDetails().in(d.get()));
        return;
    }
    editPartInContext(part);
}

void MainWindow::openElementInThisWindow(const std::string& elementId) {
    const auto d = api::core(model_->session()).document().document;
    const std::string from = d->active().id();
    const int i = d->elementIndex(elementId);
    if (i < 0) return;
    const QString name = QString::fromStdString(d->elements()[size_t(i)].name());
    if (auto r = api_elements::of(model_->session()).setActiveElement(elementId); !r) {
        feedback_->fail(r.error());
        return;
    }
    showToast(text("ui.assembly.back", {{"name", name}}), false, {{text("action.backToAssembly"), [this, from] { api_elements::of(model_->session()).setActiveElement(from); }}});
}

static std::map<std::string, api::Placement> previewPlacements(const std::map<std::string, regen::Motion3>& solved) {
    std::map<std::string, api::Placement> from;
    for (const auto& [id, w] : solved) {
        const Eigen::Quaterniond qw(w.R);
        from[id] = {{w.t.x(), w.t.y(), w.t.z()}, {qw.w(), qw.x(), qw.y(), qw.z()}};
    }
    return from;
}

bool MainWindow::instanceDragBegin(const std::string& instance, const QPoint& press) {
    const auto a = api_assembly::of(model_->session()).assembly();
    const auto* e = a ? a->find(instance) : nullptr;
    if (!e) return false;
    if (!e->pattern.empty()) {
        showToast(text("ui.instance.copyNoDrag"));
        return false;
    }
    if (e->fixed && !(a->exploded && !e->connection.empty())) {
        showToast(text("ui.instance.fixed"));
        return false;
    }
    dragInstance_ = instance;
    dragStart_ = dragMotion_ = e->world;
    BBox3 bb;
    bb.setEmpty();
    for (const auto& b : view_->bodies())
        if (b.mesh.bodyId.rfind(instance + "/", 0) == 0)
            for (size_t i = 0; i + 2 < b.mesh.positions.size(); i += 3)
                bb.extend(Point3(b.mesh.positions[i], b.mesh.positions[i + 1], b.mesh.positions[i + 2]));
    dragCenter_ = bb.isEmpty() ? Point3(e->world.t) : Point3(bb.center());
    pullStart_ = Vec3(dragCenter_);
    if (const auto q = view_->pointUnder(press)) pullStart_ = Vec3(q->x(), q->y(), q->z());
    pullGrab_ = e->world.R.transpose() * (pullStart_ - e->world.t);
    dragSolved_.clear();
    return true;
}

void MainWindow::instanceDragUpdate(const QPoint& d, bool rotate) {
    if (dragInstance_.empty()) return;
    const Camera& cam = view_->camera();
    auto V = [](const QVector3D& v) { return Vec3(v.x(), v.y(), v.z()); };
    const Vec3 right = V(cam.right()), up = V(cam.up).normalized();
    if (!rotate) {
        const Vec3 target = pullStart_ + (right * d.x() - up * d.y()) * cam.mmPerPx();
        const auto from = previewPlacements(dragSolved_);
        auto pv = api_assembly::of(model_->session()).previewInstancePull(dragInstance_, pullGrab_, target, from.empty() ? nullptr : &from);
        if (pv) {
            dragSolved_.clear();
            for (const auto& [id, p] : *pv) dragSolved_[id] = api_assembly::AssemblyState::motionOf(p);
            if (auto it = dragSolved_.find(dragInstance_); it != dragSolved_.end()) dragMotion_ = it->second;
        }
        rebuildScene();
        return;
    }
    regen::Motion3 delta;
    const Eigen::Matrix3d Rd = (Eigen::AngleAxisd(d.x() * 0.01, up) * Eigen::AngleAxisd(d.y() * 0.01, right)).toRotationMatrix();
    delta.R = Rd;
    delta.t = Vec3(dragCenter_) - Rd * Vec3(dragCenter_);
    dragMotion_ = delta * dragStart_;
    dragSolved_.clear();
    const Eigen::Quaterniond q(dragMotion_.R);
    if (auto pv = api_assembly::of(model_->session()).previewInstanceDrag(dragInstance_, {{dragMotion_.t.x(), dragMotion_.t.y(), dragMotion_.t.z()}, {q.w(), q.x(), q.y(), q.z()}}))
        for (const auto& [id, p] : *pv) dragSolved_[id] = api_assembly::AssemblyState::motionOf(p);
    rebuildScene();
}

void MainWindow::instanceDragEnd() {
    if (dragInstance_.empty()) return;
    const std::string id = dragInstance_;
    std::map<std::string, regen::Motion3> moved = dragSolved_;
    if (!moved.count(id)) moved[id] = dragMotion_;
    dragInstance_.clear();
    dragSolved_.clear();
    commitInstancePlacements(moved);
}

void MainWindow::instanceDragCancel() {
    if (dragInstance_.empty()) return;
    dragInstance_.clear();
    dragSolved_.clear();
    rebuildScene();
}

void MainWindow::commitInstancePlacements(const std::map<std::string, regen::Motion3>& moved) {
    std::map<std::string, api::Placement> pos;
    const auto a = api_assembly::of(model_->session()).assembly();
    for (const auto& [mid, m] : moved) {
        const auto* e = a ? a->find(mid) : nullptr;
        if (!e || (e->fixed && !(a->exploded && !e->connection.empty()))) continue;
        if ((e->world.t - m.t).norm() <= 1e-9 && (e->world.R - m.R).norm() <= 1e-12) continue;
        const Eigen::Quaterniond q(m.R);
        pos[mid] = {{m.t.x(), m.t.y(), m.t.z()}, {q.w(), q.x(), q.y(), q.z()}};
    }
    committedMotions_.clear();
    if (!pos.empty()) {
        if (auto r = api_assembly::of(model_->session()).moveInstances(pos); !r) {
            feedback_->fail(r.error());
        } else {
            committedMotions_ = moved;
            committedRevision_ = api::core(model_->session()).revision();
        }
    }
    rebuildScene();
}

std::string MainWindow::matedInstance() const {
    const auto d = api::core(model_->session()).document().document;
    std::vector<std::string> order;
    for (const auto& in : d->active().instances()) order.push_back(in.id());
    const auto a = api_assembly::of(model_->session()).assembly();
    return matedInstanceOf(
        mate_->refs(), mateSeries_, order,
        [&](const std::string& unit) {
            const auto* e = a ? a->find(unit) : nullptr;
            return !e || e->fixed;
        },
        [&](const std::string& ref) { return a ? mateRefUnitOf(*a, ref) : api_assembly::AssemblyState::refTopInstance(ref); });
}

std::optional<std::string> MainWindow::freeManipInstance() const {
    if ((mode_ != Mode::Part && mode_ != Mode::Mate) || !assemblyActive()) return std::nullopt;
    if (!pullInstance_.empty()) return pullInstance_;
    std::string top;
    const auto a = api_assembly::of(model_->session()).assembly();
    if (mode_ == Mode::Mate) {
        top = matedInstance();
        if (top.find('/') != std::string::npos)
            return a && nestedManipUnit(*a, top) == top ? std::optional<std::string>(top) : std::nullopt;
    } else {
        if (!freeManipGroup().empty()) return std::nullopt;
        if (!manipNested_.empty() && a && nestedManipUnit(*a, manipNested_) == manipNested_ && !view_->selection().empty() &&
            std::all_of(view_->selection().begin(), view_->selection().end(),
                        [&](const PickTarget& s) { return !s.body.empty() && topInstanceOf(s.body) == topInstanceOf(manipNested_); }))
            return manipNested_;
        if (view_->selection().empty() && a)
            for (auto* it : tree_->treeWidget()->selectedItems())
                if (it->data(0, FeatureTreeRole::KindRole).toString() == "subinstance")
                    if (const std::string u = nestedManipUnit(*a, it->data(0, FeatureTreeRole::IdRole).toString().toStdString()); !u.empty())
                        return u;
        if (const auto t = tree_->selectedInstance()) top = topInstanceOf(*t);
        for (auto* it : tree_->treeWidget()->selectedItems())
            if (top.empty() && it->data(0, FeatureTreeRole::KindRole).toString() == "subinstance") {
                top = topInstanceOf(it->data(0, FeatureTreeRole::IdRole).toString().toStdString());
            }
        for (const auto& sel : view_->selection()) {
            if (sel.body.empty()) return std::nullopt;
            const std::string p = topInstanceOf(sel.body);
            if (!top.empty() && top != p) return std::nullopt;
            top = p;
        }
    }
    if (top.empty()) return std::nullopt;
    return movableInstance(top) ? std::optional<std::string>(top) : std::nullopt;
}

void MainWindow::noteInstanceClick(const std::set<PickTarget>& before, const PickTarget& t, bool add) {
    const std::string was = manipNested_;
    manipNested_.clear();
    if (add || t.body.empty() || mode_ != Mode::Part || !assemblyActive()) return;
    const std::string top = topInstanceOf(t.body);
    for (const auto& b : before)
        if (b.body.empty() || topInstanceOf(b.body) != top) return;
    if (before.empty() && was.empty()) return;
    const auto a = api_assembly::of(model_->session()).assembly();
    if (a) manipNested_ = nestedManipUnit(*a, t.body);
}

bool MainWindow::movableInstance(const std::string& id) const {
    const auto a = api_assembly::of(model_->session()).assembly();
    return movableEntry(a ? a->find(id) : nullptr);
}

namespace {
std::optional<Point3> shownCenter(const View& v, const std::string& instance) {
    BBox3 bb;
    bb.setEmpty();
    for (const auto& b : v.bodies())
        if (b.mesh.bodyId.rfind(instance + "/", 0) == 0)
            for (size_t i = 0; i + 2 < b.mesh.positions.size(); i += 3)
                bb.extend(Point3(b.mesh.positions[i], b.mesh.positions[i + 1], b.mesh.positions[i + 2]));
    if (bb.isEmpty()) return std::nullopt;
    return Point3(bb.center());
}
}

static std::optional<Point3> shownGroupCenter(const View& v, const std::vector<std::string>& group) {
    BBox3 bb;
    bb.setEmpty();
    for (const auto& b : v.bodies())
        for (const auto& id : group)
            if (b.mesh.bodyId.rfind(id + "/", 0) == 0)
                for (size_t i = 0; i + 2 < b.mesh.positions.size(); i += 3)
                    bb.extend(Point3(b.mesh.positions[i], b.mesh.positions[i + 1], b.mesh.positions[i + 2]));
    if (bb.isEmpty()) return std::nullopt;
    return Point3(bb.center());
}

std::optional<QPointF> MainWindow::freeManipulatorScreen() const {
    std::optional<Point3> c;
    if (const auto id = freeManipInstance()) c = shownCenter(*view_, *id);
    else if (const auto g = freeManipGroup(); !g.empty()) c = shownGroupCenter(*view_, g);
    if (!c) return std::nullopt;
    return view_->camera().project(QVector3D(float(c->x()), float(c->y()), float(c->z())));
}

std::vector<std::string> MainWindow::freeManipGroup() const {
    if (mode_ != Mode::Part || !assemblyActive()) return {};
    if (!pullGroup0_.empty()) {
        std::vector<std::string> g;
        for (const auto& [id, m] : pullGroup0_) g.push_back(id);
        return g;
    }
    const auto a = api_assembly::of(model_->session()).assembly();
    if (!a) return {};
    std::vector<std::string> tops;
    if (!view_->selection().empty()) {
        for (const auto& sel : view_->selection()) {
            if (sel.body.empty()) return {};
            tops.push_back(moveUnitOf(*a, sel.body));
        }
    } else {
        for (auto* it : tree_->treeWidget()->selectedItems()) {
            const QString kind = it->data(0, FeatureTreeRole::KindRole).toString();
            const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
            if (kind == "instance") tops.push_back(topInstanceOf(id));
            else if (kind == "subinstance" && moveUnitOf(*a, id) == id) tops.push_back(id);
        }
    }
    return manipGroupOf(tops, [&](const std::string& id) { return movableUnit(*a, id); });
}

std::optional<QRectF> MainWindow::selectionBox() const { return partTool_ ? partTool_->selectionBox() : std::nullopt; }

void MainWindow::boxSelectInstances(const QRectF& box, bool window, bool add, const QPoint& release) {
    const Camera& cam = view_->camera();
    const auto a = api_assembly::of(model_->session()).assembly();
    auto unitOf = [&](const std::string& body) { return a ? moveUnitOf(*a, body) : topInstanceOf(body); };
    std::map<std::string, std::vector<QPointF>> projected;
    for (const auto& b : view_->bodies()) {
        if (b.mesh.bodyId.find('/') == std::string::npos) continue;
        auto& pts = projected[unitOf(b.mesh.bodyId)];
        for (size_t i = 0; i + 2 < b.mesh.positions.size(); i += 3)
            pts.push_back(cam.project(QVector3D(b.mesh.positions[i], b.mesh.positions[i + 1], b.mesh.positions[i + 2])));
    }
    const auto chosen = instancesInBox(box, window, projected);
    if (!selectionFilterPasses(selFilter_, PickTarget::Kind::Face)) {
        const QSignalBlocker block(tree_->treeWidget());
        if (!add) {
            view_->setSelection({});
            tree_->treeWidget()->clearSelection();
        }
        for (QTreeWidgetItemIterator i(tree_->treeWidget()); *i; ++i) {
            const QString k = (*i)->data(0, FeatureTreeRole::KindRole).toString();
            const std::string id = (*i)->data(0, FeatureTreeRole::IdRole).toString().toStdString();
            if ((k == "instance" || k == "subinstance") && std::find(chosen.begin(), chosen.end(), id) != chosen.end()) (*i)->setSelected(true);
        }
        manipNested_.clear();
        tree_->treeWidget()->viewport()->update();
        updateAvailability();
        view_->update();
        viewSelectionPicked(release);
        return;
    }
    std::set<PickTarget> sel = add ? view_->selection() : std::set<PickTarget>{};
    for (const auto& b : view_->bodies()) {
        if (!b.pickable || b.mesh.bodyId.find('/') == std::string::npos) continue;
        if (std::find(chosen.begin(), chosen.end(), unitOf(b.mesh.bodyId)) == chosen.end()) continue;
        for (const auto& fr : b.mesh.faceRanges) sel.insert({PickTarget::Kind::Face, b.mesh.bodyId, fr.name});
    }
    manipNested_.clear();
    view_->setSelection(sel);
    {
        const QSignalBlocker block(tree_->treeWidget());
        tree_->treeWidget()->clearSelection();
    }
    tree_->treeWidget()->viewport()->update();
    viewSelectionPicked(release);
}

bool MainWindow::freeManipBegin(const QPoint& press) {
    const auto id = freeManipInstance();
    if (!id) return groupManipBegin(press);
    const auto c = shownCenter(*view_, *id);
    const auto a = api_assembly::of(model_->session()).assembly();
    const auto* e = a ? a->find(*id) : nullptr;
    if (!c || !e) return false;
    pullInstance_ = *id;
    pullStart_ = Vec3(*c);
    pullWorld0_ = e->world;
    const QPointF cs = view_->camera().project(QVector3D(float(c->x()), float(c->y()), float(c->z())));
    const QPointF off = QPointF(press) - cs;
    const ManipGrip g = manipGripAt(off, FREE_MANIP_PX);
    pullGrip_ = g.kind == ManipGrip::Kind::Ring ? PullGrip::Ring : g.kind == ManipGrip::Kind::Arrow ? PullGrip::Arrow : PullGrip::Free;
    pullAxis_ = g.axis;
    pullGrab_ = e->world.R.transpose() * (pullStart_ - e->world.t);
    pullPress_ = press;
    pullTurn_.start(cs, QPointF(press));
    pullTurnApplied_ = 0;
    dragSolved_.clear();
    return true;
}

bool MainWindow::groupManipBegin(const QPoint& press) {
    const auto g = freeManipGroup();
    if (g.empty()) return false;
    const auto c = shownGroupCenter(*view_, g);
    const auto a = api_assembly::of(model_->session()).assembly();
    if (!c || !a) return false;
    std::map<std::string, regen::Motion3> start;
    for (const auto& id : g) {
        const auto* e = a->find(id);
        if (!e) return false;
        start[id] = e->world;
    }
    pullGroup0_ = std::move(start);
    pullGroupCentre_ = Vec3(*c);
    const QPointF cs = view_->camera().project(QVector3D(float(c->x()), float(c->y()), float(c->z())));
    const ManipGrip grip = manipGripAt(QPointF(press) - cs, FREE_MANIP_PX);
    pullGrip_ = grip.kind == ManipGrip::Kind::Ring ? PullGrip::Ring : grip.kind == ManipGrip::Kind::Arrow ? PullGrip::Arrow : PullGrip::Free;
    pullAxis_ = grip.axis;
    pullPress_ = press;
    pullTurn_.start(cs, QPointF(press));
    pullTurnApplied_ = 0;
    dragSolved_ = pullGroup0_;
    return true;
}

void MainWindow::groupManipUpdate(const QPoint& pos) {
    const Camera& cam = view_->camera();
    auto V = [](const QVector3D& v) { return Vec3(v.x(), v.y(), v.z()); };
    const Vec3 right = V(cam.right()), up = V(cam.up).normalized();
    regen::Motion3 delta;
    if (pullGrip_ == PullGrip::Ring) {
        const double acc = pullTurn_.update(QPointF(pos));
        delta.R = Eigen::AngleAxisd(acc, right.cross(up).normalized()).toRotationMatrix();
        delta.t = pullGroupCentre_ - delta.R * pullGroupCentre_;
    } else {
        QPointF d = QPointF(pos - pullPress_);
        if (pullGrip_ == PullGrip::Arrow) d = pullAxis_ * (d.x() * pullAxis_.x() + d.y() * pullAxis_.y());
        delta.t = (right * d.x() - up * d.y()) * cam.mmPerPx();
    }
    dragSolved_ = groupMoved(pullGroup0_, delta);
    rebuildScene();
}

void MainWindow::freeManipUpdate(const QPoint& pos) {
    if (!pullGroup0_.empty()) return groupManipUpdate(pos);
    if (pullInstance_.empty()) return;
    const Camera& cam = view_->camera();
    auto V = [](const QVector3D& v) { return Vec3(v.x(), v.y(), v.z()); };
    const Vec3 right = V(cam.right()), up = V(cam.up).normalized();
    if (pullGrip_ == PullGrip::Ring) {
        const double acc = pullTurn_.update(QPointF(pos));
        const double dphi = acc - pullTurnApplied_;
        if (std::abs(dphi) < 1e-9) return;
        pullTurnApplied_ = acc;
        const auto cur = dragSolved_.find(pullInstance_);
        const regen::Motion3 base = cur != dragSolved_.end() ? cur->second : pullWorld0_;
        const Vec3 centre = base.apply(pullGrab_);
        const Vec3 axis = right.cross(up).normalized();
        regen::Motion3 turn;
        turn.R = Eigen::AngleAxisd(dphi, axis).toRotationMatrix();
        turn.t = centre - turn.R * centre;
        const regen::Motion3 m = turn * base;
        const Eigen::Quaterniond q(m.R);
        const auto from = previewPlacements(dragSolved_);
        if (auto pv = api_assembly::of(model_->session()).previewInstanceDrag(pullInstance_, {{m.t.x(), m.t.y(), m.t.z()}, {q.w(), q.x(), q.y(), q.z()}},
                                                            from.empty() ? nullptr : &from)) {
            dragSolved_.clear();
            for (const auto& [id, p] : *pv) dragSolved_[id] = api_assembly::AssemblyState::motionOf(p);
        }
        rebuildScene();
        return;
    }
    QPointF d = QPointF(pos - pullPress_);
    if (pullGrip_ == PullGrip::Arrow) d = pullAxis_ * (d.x() * pullAxis_.x() + d.y() * pullAxis_.y());
    const Vec3 target = pullStart_ + (right * d.x() - up * d.y()) * cam.mmPerPx();
    const auto from = previewPlacements(dragSolved_);
    if (auto pv = api_assembly::of(model_->session()).previewInstancePull(pullInstance_, pullGrab_, target, from.empty() ? nullptr : &from)) {
        dragSolved_.clear();
        for (const auto& [id, p] : *pv) dragSolved_[id] = api_assembly::AssemblyState::motionOf(p);
    }
    rebuildScene();
}

void MainWindow::freeManipCancel() {
    if (pullInstance_.empty() && pullGroup0_.empty()) return;
    pullInstance_.clear();
    pullGroup0_.clear();
    dragSolved_.clear();
    rebuildScene();
}

void MainWindow::freeManipEnd() {
    if (pullInstance_.empty() && pullGroup0_.empty()) return;
    const auto moved = dragSolved_;
    pullInstance_.clear();
    pullGroup0_.clear();
    dragSolved_.clear();
    matePreview_.clear();
    commitInstancePlacements(moved);
}

void MainWindow::cmdInterference() {
    if (mode_ != Mode::Part || !assemblyActive() || interferencePending()) return;
    auto& s = model_->session();
    if (!interferenceMirror_) interferenceMirror_ = api::core(s).mirror();
    else api::core(*interferenceMirror_).mirrorOf(s);
    const uint64_t revision = api::core(s).revision();
    interferenceFound_.reset();
    interferenceTask_ = app_widgets::createBusyTask([this] { interferenceFound_.emplace(api_assembly::of(*interferenceMirror_).interferences()); },
                                                    "interferences", api_net::UI_BLOCK_LIMIT_MS, this, [this, revision] { showInterferences(revision); });
    if (interferenceTask_->ended()) showInterferences(revision);
}

void MainWindow::showInterferences(uint64_t revision) {
    if (!interferenceFound_) return;
    auto r = std::move(*interferenceFound_);
    interferenceFound_.reset();
    if (mode_ != Mode::Part || !assemblyActive()) return;
    if (api::core(model_->session()).revision() != revision) return cmdInterference();
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    interferences_ = *r;
    if (interferences_.empty()) {
        showToast(text("ui.interference.none"));
        return;
    }
    const auto a = api_assembly::of(model_->session()).assembly();
    auto nameOf = [&](const std::string& p) {
        const auto* e = a ? a->find(p) : nullptr;
        return e ? QString::fromStdString(e->name) : QString::fromStdString(p);
    };
    {
        const QSignalBlocker b(interferenceList_);
        interferenceList_->clear();
        for (const auto& x : interferences_)
            interferenceList_->addItem(QString::fromUtf8(txt("ui.assembly.nNNMm")).arg(nameOf(x.a), nameOf(x.b), formatNumber(x.volume)));
    }
    clearanceShown_ = false;
    setMode(Mode::Interference);
    interferenceList_->setCurrentRow(0);
    updateTabSlotOffer(0);
}

void MainWindow::cmdElasticElements() {
    if (!assemblyActive()) return;
    if (!elasticTable_) {
        elasticTable_ = app_assembly::createElasticTable(model_->session(), this);
        elasticTable_->onSelect(this, [this](const QString& path) { selectInstanceLevel(path.toStdString()); });
    }
    elasticTable_->refresh();
    elasticTable_->widget()->show();
    elasticTable_->widget()->raise();
}

void MainWindow::cmdClearance() {
    if (mode_ != Mode::Part || !assemblyActive() || clearancePending()) return;
    clearanceShown_ = true;
    clearances_.clear();
    {
        const QSignalBlocker b(clearanceList_);
        clearanceList_->clear();
    }
    clearanceNone_->hide();
    setMode(Mode::Interference);
    runClearances();
}

void MainWindow::runClearances() {
    if (clearancePending()) return;
    const std::optional<double> gap = parseDecimal(clearanceGap_->text());
    if (!gap || !(*gap > 0)) {
        showToast(text("ui.clearance.gapInvalid"), true);
        return;
    }
    auto& s = model_->session();
    if (!clearanceMirror_) clearanceMirror_ = api::core(s).mirror();
    else api::core(*clearanceMirror_).mirrorOf(s);
    const uint64_t revision = api::core(s).revision();
    const double g = *gap;
    clearanceFound_.reset();
    clearanceTask_ = app_widgets::createBusyTask([this, g] { clearanceFound_.emplace(api_assembly::of(*clearanceMirror_).clearances(g)); },
                                                 "clearances", api_net::UI_BLOCK_LIMIT_MS, this, [this, revision, g] { showClearances(revision, g); });
    if (clearanceTask_->ended()) showClearances(revision, g);
}

void MainWindow::showClearances(uint64_t revision, double gap) {
    if (!clearanceFound_) return;
    auto r = std::move(*clearanceFound_);
    clearanceFound_.reset();
    if (mode_ != Mode::Interference || !clearanceShown_ || !assemblyActive()) return;
    if (api::core(model_->session()).revision() != revision) return runClearances();
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    clearances_ = *r;
    const auto a = api_assembly::of(model_->session()).assembly();
    auto nameOf = [&](const std::string& p) {
        const auto* e = a ? a->find(p) : nullptr;
        return e ? QString::fromStdString(e->name) : QString::fromStdString(p);
    };
    {
        const QSignalBlocker b(clearanceList_);
        clearanceList_->clear();
        for (const auto& x : clearances_)
            clearanceList_->addItem(QString::fromUtf8(txt("ui.clearance.pair")).arg(nameOf(x.a), nameOf(x.b), formatNumber(x.distance)));
    }
    clearanceNone_->setText(QString::fromUtf8(txt("ui.clearance.none")).arg(formatNumber(gap)));
    clearanceNone_->setVisible(clearances_.empty());
    highlight_.clear();
    if (!clearances_.empty()) clearanceList_->setCurrentRow(0);
    else rebuildScene();
}

void MainWindow::updateTabSlotOffer(int row) {
    bool offer = false;
    if (row >= 0 && row < int(interferences_.size())) {
        auto z = api_assembly::of(model_->session()).tabSlotZones(interferences_[size_t(row)].a, interferences_[size_t(row)].b);
        offer = z && *z > 0;
    }
    interferenceTabSlot_->setVisible(offer);
}

void MainWindow::cmdMakeTabSlot() {
    const int row = interferenceList_->currentRow();
    if (mode_ != Mode::Interference || row < 0 || row >= int(interferences_.size())) return;
    const auto& x = interferences_[size_t(row)];
    auto r = api_features::of(model_->session()).addFeature({{"type", "tabSlot"}, {"parts", {x.a, x.b}}});
    if (!r) return feedback_->fail(r.error());
    highlight_.clear();
    setMode(Mode::Part);
    tree_->rebuild(*r);
    showToast(text("ui.tabSlot.made"));
}

std::string mateRefOf(const PickTarget& t, const doc::Element& el) {
    if ((t.kind == PickTarget::Kind::Plane || t.kind == PickTarget::Kind::Axis || t.kind == PickTarget::Kind::Origin) && !t.body.empty())
        return t.body + "/" + t.name;
    if (t.kind == PickTarget::Kind::Plane && t.name.rfind("plane:", 0) == 0) return t.name;
    if (t.kind == PickTarget::Kind::Axis && t.name.rfind("axis:", 0) == 0) return t.name;
    if (t.kind == PickTarget::Kind::Plane || t.kind == PickTarget::Kind::Axis)
        if (const auto f = el.find(t.name))
            if (f->type() == (t.kind == PickTarget::Kind::Plane ? doc::FeatureType::Plane : doc::FeatureType::Axis)) return t.name;
    if (t.kind == PickTarget::Kind::Origin)
        if (const auto c = csysPartOf(t.name); c && c->part.empty()) return c->csys;
    if (t.kind == PickTarget::Kind::Plane || t.kind == PickTarget::Kind::Origin)
        if (const auto f = el.find(t.name); f && f->type() == doc::FeatureType::Csys) return t.name;
    if (t.kind == PickTarget::Kind::Origin)
        if (const auto p = refPointOf(t.name)) return *p;
    if (t.kind == PickTarget::Kind::Origin) return "origin";
    if (t.kind == PickTarget::Kind::SketchEntity) return t.body + ":" + t.name;
    if (t.kind == PickTarget::Kind::Plane)
        if (const auto f = el.find(t.name); f && f->sketchData()) return t.name;
    if ((t.kind == PickTarget::Kind::Face || t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Vertex) && !t.body.empty()) {
        const auto slash = t.body.rfind('/');
        if (slash == std::string::npos) return {};
        return t.body.substr(0, slash) + "/" + t.name;
    }
    return {};
}

void MainWindow::cmdMate() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    std::vector<std::string> refs;
    std::map<std::string, PickTarget> targets;
    const auto d = api::core(model_->session()).document().document;
    for (const auto& t : view_->selection())
        if (auto r = mateRefOf(t, d->active()); !r.empty() && refs.size() < 2) {
            refs.push_back(r);
            targets[r] = t;
        }
    mate_->start(std::nullopt, refs);
    setMode(Mode::Mate);
    for (const auto& [r, t] : targets) mate_->commandPanel()->rememberTarget(r, t);
    syncPanelSelection();
    mateChanged();
}

void MainWindow::editMate(const std::string& id) {
    if (mode_ != Mode::Part) return;
    const auto d = api::core(model_->session()).document().document;
    for (const auto& m : d->active().mates())
        if (m.id() == id) {
            mate_->start(id, {m.refs()[0], m.refs()[1]}, m.type(), m.value().value_or(""));
            mate_->setOptions(m.nonParallel(), m.contact());
            mate_->setNoRotation(m.noRotation());
            mate_->setTolerance(m.tolerances() && m.tolerances()->contains("value") ? &(*m.tolerances())["value"] : nullptr);
            mate_->setRefModes(m.refModes());
            setMode(Mode::Mate);
            syncPanelSelection();
            mateChanged();
            return;
        }
}

QString MainWindow::mateRefLabel(const std::string& ref) const {
    std::optional<PickTarget::Kind> kind;
    if (ref.find('/') != std::string::npos && !api_assembly::AssemblyState::partConstructionName(ref))
        if (const auto t = pickTargetOfRef(ref)) kind = t->kind;
    return objectCaption(model_->session(), ref, CaptionStyle::Assembly, api::StateRef::final(), kind);
}

std::optional<PickTarget> MainWindow::pickTargetOfRef(const std::string& ref) const {
    if (const CommandPanel* p = commandPanel())
        if (auto t = p->rememberedTarget(ref)) return t;
    if (ref.rfind("plane:", 0) == 0) return PickTarget{PickTarget::Kind::Plane, {}, ref};
    if (ref.rfind("axis:", 0) == 0) return PickTarget{PickTarget::Kind::Axis, {}, ref};
    if (ref == "origin") return PickTarget{PickTarget::Kind::Origin, {}, ref};
    if (ref.find('/') == std::string::npos) {
        if (const size_t colon = ref.find(':'); colon != std::string::npos)
            return PickTarget{PickTarget::Kind::SketchEntity, ref.substr(0, colon), ref.substr(colon + 1)};
        const auto f = api::core(model_->session()).document().document->active().find(ref);
        if (f && f->type() == doc::FeatureType::Point) return PickTarget{PickTarget::Kind::Origin, {}, refPointPickName(ref)};
        if (f) return PickTarget{f->type() == doc::FeatureType::Axis ? PickTarget::Kind::Axis : PickTarget::Kind::Plane, {}, ref};
        return std::nullopt;
    }
    for (const char* fn : {"/axis(", "/center(", "/apex("})
        if (const size_t at = ref.find(fn); at != std::string::npos)
            return PickTarget{std::string(fn) == "/axis(" ? PickTarget::Kind::Axis : PickTarget::Kind::Origin, ref.substr(0, at), ref.substr(at + 1)};
    {
        const size_t sl = ref.rfind('/');
        const auto& n = view_->nestedReference();
        for (const auto& pd : n.planes)
            if (pd.id == ref) return PickTarget{PickTarget::Kind::Plane, ref.substr(0, sl), ref.substr(sl + 1)};
        for (const auto& a : n.axes)
            if (a.id == ref) return PickTarget{PickTarget::Kind::Axis, ref.substr(0, sl), ref.substr(sl + 1)};
        for (const auto& rp : view_->refPoints())
            if (rp.id == ref) return PickTarget{PickTarget::Kind::Origin, {}, refPointPickName(ref)};
        if (const size_t colon = ref.rfind(':'); colon != std::string::npos && colon > sl)
            for (const auto& sp : view_->sketchPicks())
                if (sp.sketch == ref.substr(0, colon) && sp.entity == ref.substr(colon + 1))
                    return PickTarget{PickTarget::Kind::SketchEntity, sp.sketch, sp.entity};
    }
    for (const auto& b : view_->bodies()) {
        const auto slash = b.mesh.bodyId.rfind('/');
        if (slash == std::string::npos) continue;
        const std::string path = b.mesh.bodyId.substr(0, slash);
        if (ref.rfind(path + "/", 0) != 0) continue;
        const std::string name = ref.substr(path.size() + 1);
        for (const auto& f : b.mesh.faceRanges)
            if (f.name == name) return PickTarget{PickTarget::Kind::Face, b.mesh.bodyId, name};
        for (const auto& e : b.mesh.edges)
            if (e.name == name) return PickTarget{PickTarget::Kind::Edge, b.mesh.bodyId, name};
        for (const auto& v : b.mesh.vertices)
            if (v.name == name) return PickTarget{PickTarget::Kind::Vertex, b.mesh.bodyId, name};
    }
    return std::nullopt;
}

std::vector<MainWindow::MateHandle> MainWindow::mateFaceHandles(const PickTarget& face, const QPoint& pos) const {
    std::vector<MateHandle> out;
    if (mode_ != Mode::Mate || face.kind != PickTarget::Kind::Face) return out;
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const std::string ref = mateRefOf(face, d->active());
    if (ref.empty()) return out;
    regen::Motion3 delta;
    if (const auto a = api_assembly::of(s).assembly()) {
        const std::string top = mateRefUnitOf(*a, ref);
        if (const auto it = matePreview_.find(top); it != matePreview_.end())
            if (const auto* te = a->find(top)) delta = it->second * inverseMotion(te->world);
    }
    const auto under = view_->pointUnder(pos);
    auto qv = [](const Vec3& v) { return QVector3D(float(v.x()), float(v.y()), float(v.z())); };
    for (const auto& dr : api_assembly::of(s).faceDerivedRefs(ref)) {
        MateHandle h;
        h.kind = int(dr.kind);
        const size_t at = dr.ref.rfind('/', dr.ref.find('('));
        h.target = {dr.kind == api::DerivedRef::Kind::Axis ? PickTarget::Kind::Axis : PickTarget::Kind::Origin, dr.ref.substr(0, at),
                    dr.ref.substr(at + 1)};
        const Vec3 p = delta.apply(dr.point), w = (delta.R * dr.dir).normalized();
        h.point = qv(p);
        h.dir = qv(w);
        h.at = h.point;
        if (dr.kind == api::DerivedRef::Kind::Axis && under) {
            const Vec3 u(under->x(), under->y(), under->z());
            h.at = qv(p + w * (u - p).dot(w));
        }
        out.push_back(h);
    }
    return out;
}

CommandPanel::PickOutcome MainWindow::pickedInMate(const PickTarget& t) {
    const auto d = api::core(model_->session()).document().document;
    const std::string r = mateRefOf(t, d->active());
    if (r.empty()) return CommandPanel::PickOutcome::Refused;
    if (const auto a = api_assembly::of(model_->session()).assembly(); a && mateRefIsCopy(*a, r)) {
        setPrompt(text("ui.mate.copyNoMate"));
        syncPanelSelection();
        return CommandPanel::PickOutcome::NotTaken;
    }
    mate_->commandPanel()->rememberTarget(r, t);
    mate_->toggleRef(r);
    if (mate_->refs().size() == 2 && !mate_->editing() && !mate_->typeChosenByUser()) {
        bool rims = true;
        for (const auto& ref : mate_->refs()) rims = rims && api_assembly::of(model_->session()).mateRefTeeth(ref).has_value();
        auto& s = model_->session();
        std::string t = rims ? "gear" : suggestMateType(api_assembly::of(s).matePrimitive(mate_->refs()[0]), api_assembly::of(s).matePrimitive(mate_->refs()[1]));
        if (t == "tangent" && api_assembly::of(s).mateCoincidenceImpossible({mate_->refs()[0], mate_->refs()[1]})) t = "coincident";
        mate_->suggestType(t);
    }
    if (mate_->refs().size() == 3 && !mate_->editing() && !mate_->typeChosenByUser()) {
        auto& s = model_->session();
        const std::string t = suggestMateType3(api_assembly::of(s).matePrimitive(mate_->refs()[0]), api_assembly::of(s).matePrimitive(mate_->refs()[1]),
                                               api_assembly::of(s).matePrimitive(mate_->refs()[2]));
        if (!t.empty()) mate_->suggestType(t);
    }
    mateChanged();
    return CommandPanel::PickOutcome::Taken;
}

void MainWindow::mateChanged() {
    if (mode_ != Mode::Mate) return;
    matePreview_.clear();
    QString status, refusal;
    bool error = false, next = false;
    updateMateSettings();
    if (mate_->ready()) {
        auto& s = model_->session();
        api::Json def = mate_->definition();
        if (!mate_->editing() && !mate_->typeChosenByUser() && mate_->type() == "coincident" && mate_->refs().size() == 2 &&
            api_assembly::of(s).mateCoincidenceImpossible({mate_->refs()[0], mate_->refs()[1]})) {
            const api::Json alt = retypedMateDefinition(def, "tangent");
            if (auto apv = api_assembly::of(s).previewMate(alt, std::nullopt); apv && !apv->error) {
                mate_->adjustType("tangent", text("ui.mate.typeChanged", {{"to", MatePanel::typeLabel("tangent")},
                                                                         {"from", MatePanel::typeLabel("coincident")},
                                                                         {"reason", text("ui.mate.surfacesCannotCoincide")}}));
                updateMateSettings();
                def = mate_->definition();
            }
        }
        auto pv = api_assembly::of(s).previewMate(def, mate_->editing());
        if (pv && pv->error && !mate_->editing() && !mate_->typeChosenByUser()) {
            const std::string from = mate_->type();
            const bool surfaces = mateIsSurface(api_assembly::of(s).matePrimitive(mate_->refs()[0])) || mateIsSurface(api_assembly::of(s).matePrimitive(mate_->refs()[1]));
            for (const std::string& to : mateTypeFallbacks(from, surfaces)) {
                api::Json alt = retypedMateDefinition(def, to);
                alt.erase("value");
                std::optional<QString> value;
                if (to == "distance" || to == "angle") {
                    const auto v = api_assembly::of(s).mateCurrentValue(to, {mate_->refs()[0], mate_->refs()[1]});
                    if (!v) continue;
                    value = plainNumber(*v);
                    alt["value"] = value->toStdString();
                }
                auto apv = api_assembly::of(s).previewMate(alt, std::nullopt);
                if (!apv || apv->error) continue;
                const auto d = api::core(s).document().document;
                mate_->adjustType(to,
                                  text("ui.mate.typeChanged", {{"to", MatePanel::typeLabel(to)}, {"from", MatePanel::typeLabel(from)},
                                                               {"reason", errorText(*pv->error, d.get())}}),
                                  value);
                updateMateSettings();
                pv = std::move(apv);
                break;
            }
        }
        updateMateMeaning(pv && !pv->error ? pv->removedDof : std::nullopt);
        if (!pv) {
            const auto d = api::core(s).document().document;
            status = errorText(pv.error(), d.get()), error = true;
        }
        refusal = pv ? QString() : status;
        if (pv) {
            const auto a = api_assembly::of(s).assembly();
            for (const auto& [id, p] : pv->placements) matePreview_[id] = api_assembly::AssemblyState::motionOf(p);
            int freeDof = 0;
            for (const auto& ref : mate_->refs()) {
                const std::string top = a ? mateRefUnitOf(*a, ref) : api_assembly::AssemblyState::refTopInstance(ref);
                if (top.empty()) continue;
                const auto it = pv->freeDof.find(top);
                const auto* e = a ? a->find(top) : nullptr;
                if (it == pv->freeDof.end() || !e || e->fixed || it->second == 0) continue;
                next = true;
                freeDof = std::max(freeDof, it->second);
            }
            const auto d = api::core(s).document().document;
            if (pv->error && pv->error->code == "ASM_MATE_BAD_REF") status = unsupportedPairText(def), error = true;
            else if (pv->error) status = errorText(*pv->error, d.get()), error = true;
            else if (pv->warning) status = errorText(*pv->warning, d.get());
            else if (freeDof > 0) status = text("ui.mate.freeDof", {{"n", QString::number(freeDof)}});
        }
        const auto z1 = api_assembly::of(s).mateRefTeeth(mate_->refs()[0]), z2 = api_assembly::of(s).mateRefTeeth(mate_->refs()[1]);
        if (mate_->type() == "gear" && z1 && z2 && !error) {
            const QString ratio = text("ui.mate.gearRatio", {{"i", formatNumber(double(*z2) / *z1)}, {"first", QString::number(*z1)}, {"second", QString::number(*z2)}});
            status = status.isEmpty() ? ratio : ratio + " " + status;
        }
    }
    mate_->setStatus(status, error);
    mate_->setRefusal(refusal);
    mate_->setNextVisible(next);
    rebuildScene();
}

void MainWindow::updateMateSettings() {
    if (mate_->ready()) {
        auto& s = model_->session();
        const std::string type = mate_->type();
        const std::array<std::string, 2> refs = api_assembly::AssemblyState::mateSidePair(type, mate_->refs());
        const MatePrim prims[2] = {api_assembly::of(s).matePrimitive(refs[0]), api_assembly::of(s).matePrimitive(refs[1])};
        for (int i = 0; i < 2; ++i) mate_->setRefModeChoices(i, refModeLabelsOf(type, prims[i]));
        if (!mate_->refModesTouched()) mate_->setRefModes(api_assembly::of(s).mateDefaultRefModes(type, refs));
        std::optional<regen::MateRefModes> modes;
        if (type == "coincident" || type == "distance") modes = mate_->refModes();
        const auto offered = api_assembly::of(s).mateOptionsOffered(type, refs, modes);
        mate_->setOptionsOffered(offered.nonParallel, offered.contact);
        const api::Json d0 = mate_->definition();
        const regen::MateOptions o{d0.value("nonParallel", false), d0.value("contact", std::string()) == "point"};
        mate_->setTurnKind(api_assembly::of(s).mateTurnKind(type, refs, modes, o));
    } else {
        for (int i = 0; i < 2; ++i) mate_->setRefModeChoices(i, RefModeLabels::None);
        mate_->setOptionsOffered(false, false);
        mate_->setTurnAvailable(false);
        mate_->setMeaning({});
    }
}

void MainWindow::updateMateMeaning(std::optional<int> removedDof) {
    if (!mate_->ready()) return mate_->setMeaning({});
    QStringList lines;
    const auto readings = mateReadings();
    for (size_t i = 0; i < readings.size(); ++i)
        lines << text("ui.mate.meaningLine", {{"object", mateRefLabel(mate_->refs()[i])}, {"reading", readings[i]}});
    if (removedDof) lines << text("ui.mate.removes", {{"n", QString::number(*removedDof)}});
    mate_->setMeaning(lines.join("\n"));
}

std::vector<QString> MainWindow::mateReadings() const {
    std::vector<QString> out;
    auto& s = model_->session();
    const auto modes = mate_->refModes();
    for (size_t i = 0; i < mate_->refs().size(); ++i) {
        const auto p = api_assembly::of(s).matePrimitive(mate_->refs()[i]);
        const QString dia = p ? formatNumber(2 * p->R / expr::lengthFactor(api_variables::of(s).units().length)) : QString();
        out.push_back(mateReadingTextOf(mate_->type(), p, i < 2 ? modes[i] : std::string("axis"), dia));
    }
    return out;
}

QString MainWindow::unsupportedPairText(const api::Json& def) {
    auto& s = model_->session();
    const auto readings = mateReadings();
    std::vector<QString> types;
    if (mate_->refs().size() != 2) return errorText(Error("ASM_MATE_BAD_REF"), api::core(s).document().document.get());
    for (const char* to : {"coincident", "concentric", "tangent", "distance", "angle", "parallel", "perpendicular"}) {
        if (types.size() >= 3) break;
        if (to == mate_->type()) continue;
        api::Json alt = retypedMateDefinition(def, to);
        alt.erase("flip");
        if (std::string(to) == "distance" || std::string(to) == "angle") {
            const auto v = api_assembly::of(s).mateCurrentValue(to, {mate_->refs()[0], mate_->refs()[1]});
            if (!v) continue;
            alt["value"] = plainNumber(*v).toStdString();
        }
        if (auto pv = api_assembly::of(s).previewMate(alt, mate_->editing()); pv && !pv->error) types.push_back("«" + MatePanel::typeLabel(to) + "»");
    }
    const auto d = api::core(s).document().document;
    if (types.empty() || readings.size() < 2) return errorText(Error("ASM_MATE_BAD_REF"), d.get());
    return text("ui.mate.unsupportedPair", {{"a", readings[0]}, {"b", readings[1]}, {"types", joinChoices(types)}});
}

void MainWindow::acceptMate(bool next) {
    if (!mate_->ready()) {
        showToast(mate_->commandPanel()->whyNotAccept(), true);
        return;
    }
    if (!mate_->toleranceValid()) {
        showToast(mate_->toleranceError(), true);
        return;
    }
    auto& s = model_->session();
    Status r = okStatus();
    const auto rocked = app_assembly::mateRockPlacements(*mate_);
    if (mate_->editing() && !rocked.empty()) {
        api::core(s).beginGroup("undo.editMate");
        api::Json def = mate_->definition();
        if (!def.contains("flip")) def["flip"] = false;
        r = api_assembly::of(s).updateMate(*mate_->editing(), def);
        std::map<std::string, api::Placement> pos;
        const auto a = api_assembly::of(s).assembly();
        for (const auto& [path, m] : rocked) {
            const auto* e = a ? a->find(path) : nullptr;
            if (!e || e->fixed || path.find('/') != std::string::npos) continue;
            const Eigen::Quaterniond q(m.R);
            pos[path] = {{m.t.x(), m.t.y(), m.t.z()}, {q.w(), q.x(), q.y(), q.z()}};
        }
        if (r && !pos.empty()) r = api_assembly::of(s).moveInstances(pos);
        api::core(s).endGroup();
        app_assembly::stopMateRock(*mate_);
    } else if (mate_->editing()) {
        api::Json def = mate_->definition();
        if (!def.contains("flip")) def["flip"] = false;
        r = api_assembly::of(s).updateMate(*mate_->editing(), def);
    } else if (auto a = api_assembly::of(s).addMate(mate_->definition()); !a) {
        r = a.error();
    }
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    if (next) {
        const auto a = api_assembly::of(s).assembly();
        QStringList names;
        for (const auto& ref : mate_->refs()) {
            const std::string top = api_assembly::AssemblyState::refTopInstance(ref);
            const auto* e = a && !top.empty() ? a->find(top) : nullptr;
            names << (e ? QString::fromStdString(e->name) : mateRefLabel(ref));
        }
        mate_->start(std::nullopt, {});
        mate_->commandPanel()->left();
        view_->setSelection({});
        mate_->setSeriesHint(text("ui.mate.next", {{"a", names.value(0)}, {"b", names.value(1)}}));
        mateChanged();
        return;
    }
    if (!mateSeries_.empty() && !mate_->editing()) {
        mate_->start(std::nullopt, {});
        mate_->commandPanel()->left();
        view_->setSelection({});
        mateChanged();
        return;
    }
    setMode(Mode::Part);
}

void MainWindow::startMateSeries(const std::string& instance) {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    QString name = QString::fromStdString(instance);
    const auto d = api::core(model_->session()).document().document;
    for (const auto& in : d->active().instances())
        if (in.id() == instance) name = QString::fromStdString(in.name());
    mate_->start(std::nullopt, {});
    setMode(Mode::Mate);
    mateSeries_ = instance;
    mate_->setSeriesHint(text("ui.mate.series", {{"name", name}}));
}

void MainWindow::checkMateSeries() {
    if (mateSeries_.empty() || mode_ != Mode::Mate) return;
    const auto doc = api::core(model_->session()).document().document;
    const auto& ins = doc->active().instances();
    if (!doc->active().isAssembly() || std::none_of(ins.begin(), ins.end(), [&](const doc::Instance& i) { return i.id() == mateSeries_; })) {
        setMode(Mode::Part);
        return;
    }
    const auto a = api_assembly::of(model_->session()).assembly();
    const auto* e = a ? a->find(mateSeries_) : nullptr;
    if (!e || !(e->fixed || e->freeDof == 0)) return;
    const QString name = QString::fromStdString(e->name);
    setMode(Mode::Part);
    showToast(text("ui.mate.seriesDone", {{"name", name}}));
}

void MainWindow::leftMate() {
    app_assembly::stopMateRock(*mate_);
    mateSeries_.clear();
    mate_->setSeriesHint({});
    mate_->setStatus({}, false);
    mate_->setNextVisible(false);
    matePreview_.clear();
    view_->setSelection({});
}

void MainWindow::cmdMeasure() {
    if (mode_ != Mode::Part) return;
    if (!measure_) measure_ = app_features::createMeasurePanel(*model_, view_);
    if (measure_->widget()->isVisible()) measure_->widget()->hide();
    else {
        measureElement_ = api::core(model_->session()).document().document->active().id();
        measure_->widget()->show();
        measure_->widget()->raise();
        measure_->refresh();
    }
}

void MainWindow::cmdSection() {
    if (mode_ != Mode::Part) return;
    api::Json def = {{"plane", {{"datum", "plane:front"}}}, {"offset", "0"}};
    std::optional<PickTarget> pick;
    for (const auto& t : view_->selection())
        if (t.kind == PickTarget::Kind::Plane || t.kind == PickTarget::Kind::Face) pick = t;
    if (const auto f = tree_->selectedFeature())
        if (const auto ff = api::core(model_->session()).document().document->active().find(*f)) {
            if (ff->sketchData()) def = {{"sketch", *f}};
            else if (ff->type() == doc::FeatureType::Plane) pick = PickTarget{PickTarget::Kind::Plane, {}, *f};
        }
    section_->start(std::nullopt, def);
    setMode(Mode::Section);
    if (section_->setActive()) setActiveSelection(&section_->planeSelection());
    if (pick) pickedInPanel(*pick, std::nullopt);
    sectionChanged();
}

void MainWindow::editSection(const std::string& id) {
    if (mode_ != Mode::Part) return;
    for (const auto& s : api_sections::of(model_->session()).sections())
        if (s.id == id) {
            section_->start(id, s.def);
            setMode(Mode::Section);
            if (section_->setActive()) setActiveSelection(&section_->planeSelection());
            sectionChanged();
        }
}

void MainWindow::sectionChanged() {
    if (mode_ != Mode::Section) return;
    auto st = api_sections::of(model_->session()).sectionStatus(section_->previewDefinition(), api::StateRef::final());
    section_->setStatus(section_->aux().empty() && st && st->has_value() ? errorText(**st, api::core(model_->session()).document().document.get()) : QString());
    rebuildScene();
}

void MainWindow::acceptSection() {
    auto& s = model_->session();
    const api::Json def = section_->definition();
    Status r = okStatus();
    if (section_->editing()) {
        r = api_sections::of(s).updateSection(*section_->editing(), def, section_->aux());
    } else if (auto a = api_sections::of(s).addSection(def, std::nullopt, section_->aux()); !a) {
        r = a.error();
    }
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    setMode(Mode::Part);
    rebuildScene();
}

CommandPanel::PickOutcome MainWindow::pickedInSection(const PickTarget& t) {
    using O = CommandPanel::PickOutcome;
    if (!section_->planeKind()) return O::NotTaken;
    if (section_->setActive()) {
        const bool taken = section_->pickPlane(t);
        setActiveSelection(&section_->planeSelection());
        return taken ? O::Taken : O::Refused;
    }
    const auto d = api::core(model_->session()).document().document;
    if (t.kind == PickTarget::Kind::Plane) {
        if (t.name.rfind("plane:", 0) == 0) {
            section_->setPlane(api::Json{{"datum", t.name}});
        } else if (d->active().find(t.name)) {
            section_->setPlane(api::Json{{"feature", t.name}});
        } else {
            return O::Refused;
        }
    } else if (t.kind == PickTarget::Kind::Face && assemblyActive()) {
        const auto slash = t.body.rfind('/');
        if (slash == std::string::npos) return O::Refused;
        const std::string ref = t.body.substr(0, slash) + "/" + t.name;
        if (api_assembly::of(model_->session()).assemblyFaceKind(ref) != kernel::SurfaceInfo::Kind::Plane) {
            showToast(text("ui.section.facePlanar"), true);
            return O::Refused;
        }
        section_->setPlane(api::Json{{"face", ref}});
    } else if (t.kind == PickTarget::Kind::Face) {
        auto ti = api_geometry::of(model_->session()).topologyInfo(t.name, api::StateRef::final());
        if (!ti || !ti->surface || ti->surface->kind != kernel::SurfaceInfo::Kind::Plane) {
            showToast(text("ui.section.facePlanar"), true);
            return O::Refused;
        }
        section_->setPlane(api::Json{{"face", t.name}});
    } else {
        return O::Refused;
    }
    section_->commandPanel()->rememberTarget(section_->commandPanel()->selectedRefs().empty() ? std::string() : section_->commandPanel()->selectedRefs().front(), t);
    return O::Taken;
}

}
