// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_features/feature_panel_frame_api.h"

#include "app_widgets/command_registry.h"
#include "app/part_tool.h"
#include "app_service/settings.h"
#include "app_service/windows.h"
#include "app_widgets/messages.h"
#include "app_widgets/retranslate.h"
#include "app_widgets/session_log_api.h"
#include "app_sketch/editor.h"
#include "app_features/feature_panel_sheet_api.h"

#include <QApplication>

#include <QAction>
#include <QCursor>
#include <QEvent>
#include <QMenu>
#include <QMenuBar>
#include <QToolButton>

namespace construe::app {

namespace {

bool reachable(const QObject* o, const MainWindow* w) {
    if (auto* b = qobject_cast<const QToolButton*>(o)) return b->isVisible();
    auto* a = qobject_cast<const QAction*>(o);
    if (!a || !a->isVisible()) return false;
    for (QObject* p = a->parent(); p && p != w; p = p->parent())
        if (auto* b = qobject_cast<QToolButton*>(p)) return b->isVisible();
    return true;
}

class HoverWatch : public QObject {
public:
    HoverWatch(QToolButton* b, QPointer<QToolButton>& slot) : QObject(b), slot_(slot) {}
    bool eventFilter(QObject* o, QEvent* e) override {
        if (e->type() == QEvent::Enter) slot_ = qobject_cast<QToolButton*>(o);
        else if (e->type() == QEvent::Leave && slot_ == o) slot_ = nullptr;
        return false;
    }
private:
    QPointer<QToolButton>& slot_;
};

}

std::vector<SearchEntry> MainWindow::commandSearchEntries() const {
    std::vector<SearchEntry> out;
    auto why = [](const QString& object) {
        const CommandRule* r = commandRule(object.toStdString());
        return r && !r->whyKey.empty() ? text(std::string(r->whyKey)) : text("ui.commandSearch.unavailable");
    };
    auto add = [&](QObject* o, const CommandSpec& c, const QString& title) {
        if (!reachable(o, this)) return;
        SearchEntry e;
        e.object = o->objectName();
        e.title = title;
        e.words = commandSearchWords(c);
        e.key = commandEffectiveKeyOf(c.object, commandKey(c));
        if (auto* b = qobject_cast<QToolButton*>(o)) {
            e.icon = b->icon();
            e.available = b->isEnabled();
        } else if (auto* a = qobject_cast<QAction*>(o)) {
            e.icon = a->icon();
            e.available = a->isEnabled();
        }
        if (!e.available) e.why = why(e.object);
        if (QString(c.object).endsWith('*'))
            for (const QString& lang : interfaceLanguages())
                if (lang != language())
                    if (const QString t = retranslatedText(title, language(), lang); t != title) e.words << t.toLower();
        e.words << title.toLower();
        out.push_back(e);
    };
    for (const CommandSpec& c : commandTable()) {
        const QString object = QString::fromUtf8(c.object);
        if (object == "actionCommandSearch") continue;
        if (object.endsWith('*')) {
            const QString prefix = object.chopped(1);
            for (QAction* a : findChildren<QAction*>())
                if (a->objectName().startsWith(prefix) && !a->text().isEmpty()) add(a, c, QString::fromStdString(app_service::cleanCommandLabel(a->text().toStdString())));
            continue;
        }
        QObject* o = findChild<QToolButton*>(object);
        if (!o) o = findChild<QAction*>(object);
        if (o) add(o, c, commandFullTitle(c));
    }
    return out;
}

void MainWindow::openCommandSearch(bool atCursor) {
    QPoint at;
    if (atCursor) at = mapFromGlobal(QCursor::pos());
    else {
        const QPoint viewTop = view_->isVisible() ? view_->mapTo(this, QPoint(view_->width() / 2, 0))
                                                  : centralWidget()->mapTo(this, QPoint(centralWidget()->width() / 2, 0));
        at = viewTop - QPoint(SEARCH_W_PX / 2, -8);
    }
    search_->open(commandSearchEntries(), recentCommands_, at);
}

void MainWindow::runCommandObject(const QString& object) {
    if (auto* b = findChild<QToolButton*>(object)) {
        if (b->isEnabled()) b->click();
        return;
    }
    if (auto* a = findChild<QAction*>(object); a && a->isEnabled()) a->trigger();
}

void MainWindow::noteRecentCommand(const QString& object) {
    lastCommand_.note(object);
    recentCommands_.removeAll(object);
    recentCommands_.prepend(object);
    while (recentCommands_.size() > SEARCH_MAX_ROWS) recentCommands_.removeLast();
}

bool MainWindow::lastCommandRunnable(QString* why) const {
    if (!lastCommand_.has()) {
        if (why) *why = text("ui.main.repeatNoneWhy");
        return false;
    }
    const QString object = lastCommand_.object();
    QObject* o = findChild<QToolButton*>(object);
    if (!o) o = findChild<QAction*>(object);
    bool ok = mode_ == Mode::Part && o && reachable(o, this);
    if (ok) {
        if (auto* b = qobject_cast<QToolButton*>(o)) ok = b->isEnabled();
        else ok = static_cast<QAction*>(o)->isEnabled();
    }
    if (!ok && why) {
        const CommandRule* r = commandRule(object.toStdString());
        *why = r && !r->whyKey.empty() ? text(std::string(r->whyKey)) : text("ui.commandSearch.unavailable");
    }
    return ok;
}

void MainWindow::repeatLastCommand() {
    if (!lastCommand_.has() || mode_ != Mode::Part || (partTool_ && partTool_->dragging())) return;
    QString why;
    if (!lastCommandRunnable(&why)) {
        setPrompt(text("ui.main.repeatUnavailable", {{"name", lastCommand_.title()}, {"why", why}}));
        return;
    }
    runCommandObject(lastCommand_.object());
}

void MainWindow::hookRecentCommands() {
    for (QToolButton* b : findChildren<QToolButton*>())
        if (commandSpec(b->objectName().toStdString())) {
            connect(b, &QToolButton::clicked, this, [this, b] { noteRecentCommand(b->objectName()); });
            b->installEventFilter(new HoverWatch(b, hoveredCommand_));
        }
    for (QAction* a : findChildren<QAction*>())
        if (const CommandSpec* c = commandSpec(a->objectName().toStdString()); c && QString(c->object) != "actionCommandSearch")
            connect(a, &QAction::triggered, this, [this, a] { noteRecentCommand(a->objectName()); });
}

QString MainWindow::contextHelpCommand() const {
    if (hoveredCommand_ && hoveredCommand_->isVisible()) return hoveredCommand_->objectName();
    if (mode_ == Mode::FeatureEdit && panel_) {
        const std::pair<const FeaturePanel*, const char*> panels[] = {
            {extrude_, "ribbon_extrude"}, {revolve_, "ribbon_revolve"}, {coil_, "ribbon_sweep"}, {fillet_, "ribbon_fillet"},
            {chamfer_, "ribbon_chamfer"}, {refPlane_, "ribbon_refPlaneGroup"}, {refAxis_, "ribbon_refAxisGroup"},
            {csys_, "tool_csys"}, {point_, "tool_refPoint"}, {paramCurve_, "tool_paramCurve"}, {paramSurface_, "tool_paramSurface"}, {pattern_, "ribbon_patternGroup"}, {mirror_, "ribbon_mirrorFeature"}, {shell_, "ribbon_shell"}, {thicken_, "ribbon_thicken"}, {surfaceTrim_, "ribbon_surfaceTrim"},
            {draft_, "tool_draft"}, {sweep_, "ribbon_sweep"}, {loft_, "tool_loft"}, {hole_, "tool_hole"}, {frame_, "ribbon_asmFrame"},
            {thread_, "tool_thread"}, {gear_, "ribbon_gear"}, {pulley_, "ribbon_pulleyGroove"}, {rib_, "ribbon_rib"}, {sketch3d_, "ribbon_sketch3d"}, {freeform_, "ribbon_freeform"}, {sheetMetal_, "ribbon_sheetMetal"},
            {sheetWall_, "ribbon_sheetWall"}, {sheetFlange_, "ribbon_sheetFlange"}, {sheetBend_, "ribbon_sheetBend"},
            {sheetCut_, "ribbon_sheetCut"}, {sheetCorner_, "tool_sheetCorner"}, {sheetForm_, "tool_sheetForm"}};
        static const std::map<doc::FeatureType, const char*> moldCommands = {
            {doc::FeatureType::PartingLine, "ribbon_moldPartingLine"}, {doc::FeatureType::Mold, "ribbon_moldMold"},
            {doc::FeatureType::MoldSide, "ribbon_moldSide"}, {doc::FeatureType::MoldInsert, "ribbon_moldInsert"},
            {doc::FeatureType::MoldFeed, "ribbon_moldFeed"}};
        for (const auto& [kind, p] : moldPanels_)
            if (p == panel_) return QString::fromLatin1(moldCommands.at(kind));
        if (panel_ == sheetFlange_ && sheetFlange_->hemMode()) return "tool_sheetHem";
        if (panel_ == sheetBend_ && sheetBend_->jogMode()) return "tool_sheetJog";
        for (const auto& [p, object] : panels)
            if (p && p == panel_) return QString::fromLatin1(object);
    }
    switch (mode_) {
        case Mode::Sketch:
            for (const QString& n : sketchToolButtonNames())
                if (const auto it = buttons_.find(n); it != buttons_.end() && it->second->isChecked()) return "ribbon_" + n;
            return "ribbon_exitSketch";
        case Mode::Section: return "ribbon_section";
        case Mode::Mate: return "ribbon_mate";
        case Mode::Weld: return "ribbon_weld";
        case Mode::Interference: return clearanceShown_ ? "ribbon_clearance" : "ribbon_interference";
        case Mode::Mold: return assemblyActive() ? "ribbon_moldOpening" : "ribbon_moldDraftAnalysis";
        case Mode::Annotation: return "tool_pmiRoughness";
        case Mode::InstancePattern: return "ribbon_asmPattern";
        case Mode::Solution: return "ribbon_asmSolution";
        case Mode::SolutionRecord: return "actionRecordSolution";
        case Mode::Library: return "ribbon_insert";
        case Mode::LibrarySave: return "actionSaveAsLibrary";
        case Mode::ExportStl: return "actionExportStl";
        case Mode::Import: return "actionImportStep";
        case Mode::Settings: return "actionDocumentSettings";
        case Mode::Properties: return assemblyActive() ? "ribbon_asmProperties" : "tree_properties";
        case Mode::Repair: return "tree_repair";
        case Mode::Freeform: return "ribbon_freeform";
        default: break;
    }
    return QString();
}

void MainWindow::contextHelp() {
    const QString object = contextHelpCommand();
    const CommandSpec* c = object.isEmpty() ? nullptr : commandSpec(object.toStdString());
    if (!c) {
        helpWindow_->open();
        return;
    }
    const bool hover = hoveredCommand_ && hoveredCommand_->isVisible() && hoveredCommand_->objectName() == object;
    const bool ok = hover ? helpWindow_->openCommand(object.toStdString()) : helpWindow_->openGuideSection(c->help);
    if (!ok) logSession(LogLevel::Warning, QString("help: no page for %1").arg(object));
}

void MainWindow::refreshCommandTexts() {
    for (QToolButton* b : findChildren<QToolButton*>())
        if (const CommandSpec* c = commandSpec(b->objectName().toStdString()); c && !b->objectName().endsWith("Group"))
            b->setToolTip(commandTooltip(*c));
    for (QAction* a : findChildren<QAction*>()) {
        const CommandSpec* c = commandSpec(a->objectName().toStdString());
        if (!c || (!*c->key && commandEffectiveKey(*c).isEmpty()) || !a->shortcuts().isEmpty() || commandParent(*c).isEmpty()) continue;
        a->setText(commandMenuText(*c));
    }
    for (const auto& showFirst : groupDefaults_) showFirst();
}

void MainWindow::refineSelection(QWidget* target) {
    QWidget* f = target ? target : QApplication::focusWidget();
    if (f == view_ && lastViewCursor_) {
        const QPoint pos = lastViewCursor_->toPoint();
        if (mode_ == Mode::Sketch) sketch_->refineSelectionAt(*lastViewCursor_, view_->mapToGlobal(pos));
        else showPickOtherMenu(pos, view_->mapToGlobal(pos), false);
    } else if (drawingView_ && drawingActive() && lastSheetCursor_ && (f == drawingView_->widget() || drawingView_->widget()->isAncestorOf(f))) {
        showSheetPickOther(drawingView_->widgetToSheet(Point2(lastSheetCursor_->x(), lastSheetCursor_->y())),
                           drawingView_->widget()->mapToGlobal(lastSheetCursor_->toPoint()));
    }
}

}
