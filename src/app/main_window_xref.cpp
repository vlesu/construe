// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_widgets/command_menu.h"
#include "app_library/candidates_api.h"

#include "app/element_clipboard.h"
#include "app_features/feature_tree_api.h"
#include "app_widgets/icons.h"
#include "app_widgets/messages.h"
#include "api/core.h"
#include "api/document_read.h"
#include "doc/element_copy.h"
#include "api_assembly/assembly_state.h"
#include "api_links/links.h"

#include <QCursor>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>

#include <algorithm>

namespace construe::app {

namespace {

QString iconKind(const std::string& kind) { return kind == "assembly" ? "assembly" : "part"; }

}

void MainWindow::extendTreeMenu(QMenu& menu, const QString& kind, const std::string& id) {
    if (fillTreeSheetObjectMenu(menu, kind, id)) return;
    if (fillTreeStudyMenu(menu, kind, id)) return;
    if (fillTreeMotionMenu(menu, kind, id)) return;
    const auto d = api::core(model_->session()).document().document;
    if (kind == "group") {
        menu.addSeparator();
        addCommandItem(menu, "tree_packElements", [this, id] { packElements(id); });
        return;
    }
    if (kind == "element" || kind == "basis") {
        if (kind == "element" && !contextPart_.empty() && id == contextPart_ && d->activeElement() == contextPart_) {
            menu.addSeparator();
            addCommandItem(menu, "tree_exitContext", [this] { exitPartContext(); });
        }
        menu.addSeparator();
        const int i = kind == "element" ? d->elementIndex(id) : -1;
        if (i >= 0 && hasRecReport(id)) {
            addCommandItem(menu, "tree_recReport", [this, id] { openRecReport(id); });
            menu.addSeparator();
        }
        if (i >= 0 && !d->elements()[size_t(i)].isSpecification()) {
            addCommandItem(menu, "tree_copyElement", [this, id] { copyElementToClipboard(id); });
        }
        QAction* paste = addCommandItem(menu, "tree_pasteElement", [this] { pasteElementFromClipboard(); });
        paste->setEnabled(ElementClipboard::get().has_value());
        if (i >= 0 && !d->elements()[size_t(i)].isSpecification())
            addCommandItem(menu, "tree_packElements", [this, id] { packElements(id); });
        if (kind == "element") menu.addSeparator();
        return;
    }
    if (kind != "instance") return;
    const doc::Instance* in = nullptr;
    for (const auto& x : d->active().instances())
        if (x.id() == id) in = &x;
    if (!in) return;
    menu.addSeparator();
    addCommandItem(menu, "tree_isolate", [this, id] {
        std::set<std::string> set{id};
        for (const auto& x : tree_->selectedIds("instance")) set.insert(x);
        isolate(std::move(set));
    });
    if (movableInstance(id)) addCommandItem(menu, "tree_addMate", [this, id] { startMateSeries(id); });
    if (!in->refFile().empty() && !doc::isLibraryRef(in->refFile())) {
        addCommandItem(menu, "tree_localize", [this, id] { localizeInstance(id); });
        addCommandItem(menu, "tree_localizeFiles", [this, id] { localizeInstance(id, true); });
    }
    addCommandItem(menu, "tree_replace", [this, id] { chooseReplacement(id, false); });
}

void MainWindow::packElements(const std::string& clickedId) {
    const auto d = api::core(model_->session()).document().document;
    std::vector<std::string> ids;
    if (const doc::ElementGroup* g = d->elementGroup(clickedId)) {
        for (const auto& el : d->elements())
            if (el.group() == g->id && !el.isSpecification()) ids.push_back(el.id());
        if (ids.empty()) return;
        packIds(ids, QString::fromStdString(g->name));
        return;
    }
    ids.push_back(clickedId);
    for (const auto& id : tree_->selectedIds("element")) {
        const int i = d->elementIndex(id);
        if (i >= 0 && !d->elements()[size_t(i)].isSpecification() && std::find(ids.begin(), ids.end(), id) == ids.end())
            ids.push_back(id);
    }
    const int ci = d->elementIndex(clickedId);
    if (ci < 0) return;
    packIds(ids, QString::fromStdString(d->elements()[size_t(ci)].name()));
}

void MainWindow::packIds(const std::vector<std::string>& ids, const QString& defaultName) {
    const auto self = api::core(model_->session()).path();
    const QString dir = self ? QFileInfo(QString::fromStdString(*self)).absolutePath() : QString();
    const QString name = defaultName + ".construe";
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    QString path = QFileDialog::getSaveFileName(this, txt("ui.tree.packElements"), dir.isEmpty() ? name : QDir(dir).filePath(name),
                                                txt("ui.common.construeDocumentConstrue"), nullptr, opt);
    if (path.isEmpty()) return;
    if (!path.endsWith(".construe", Qt::CaseInsensitive)) path += ".construe";
    auto r = api_assembly::of(model_->session()).packElements(ids, path.toStdString());
    if (!r) {
        feedback_->fail(r.error(), FailDetails().onFile(path).titled(QFileInfo(path).fileName()));
        return;
    }
    const QString file = QFileInfo(path).fileName();
    const QString count = QString::number((*r)["elements"].get<int>());
    const size_t files = (*r)["files"].size();
    if (files == 0) showToast(text("ui.pack.done", {{"file", file}, {"count", count}}));
    else showToast(text("ui.pack.doneFiles", {{"file", file}, {"count", count}, {"files", QString::number(files)}}));
}

std::vector<std::string> MainWindow::copyTargets(const std::string& clickedId) const {
    const auto d = api::core(model_->session()).document().document;
    std::vector<std::string> ids;
    auto add = [&](const std::string& id) {
        const int i = d->elementIndex(id);
        if (i >= 0 && !d->elements()[size_t(i)].isSpecification() && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    };
    if (!clickedId.empty()) add(clickedId);
    if (tree_)
        for (const auto& id : tree_->selectedIds("element")) add(id);
    return ids;
}

void MainWindow::copyElementToClipboard(const std::string& elementId) {
    const std::vector<std::string> ids = copyTargets(elementId);
    if (ids.empty()) return;
    auto r = api_assembly::of(model_->session()).copyElement(ids.front(), std::vector<std::string>(ids.begin() + 1, ids.end()));
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    ElementClipboard::put(*r);
    showToast(text("ui.copy.done", {{"count", QString::number((*r)["elements"].size())}}));
}

namespace {

bool refersToFiles(const Json& data) {
    if (!data.contains("document")) return false;
    auto d = api::readDocumentData(data["document"]);
    if (!d) return false;
    std::vector<std::string> ids;
    if (data.contains("elements") && data["elements"].is_array()) {
        for (const auto& x : data["elements"])
            if (x.is_object() && x.contains("element") && x["element"].is_string()) ids.push_back(x["element"].get<std::string>());
    } else if (data.contains("element") && data["element"].is_string()) {
        ids.push_back(data["element"].get<std::string>());
    }
    std::vector<std::string> closure;
    for (const auto& id : ids) {
        closure.push_back(id);
        for (const auto& dep : doc::allDependencies(*d, id)) closure.push_back(dep);
    }
    for (const auto& id : closure) {
        const int i = d->elementIndex(id);
        if (i < 0) continue;
        for (const auto& in : d->elements()[size_t(i)].instances())
            if (!in.refFile().empty() && !doc::isLibraryRef(in.refFile())) return true;
    }
    return false;
}

}

void MainWindow::pasteElementFromClipboard() {
    const auto data = ElementClipboard::get();
    if (!data) {
        showToast(text("ui.paste.empty"), true);
        return;
    }
    auto& s = model_->session();
    const std::string source = data->value("source", std::string());
    const bool same = !source.empty() && api::core(s).path() && QFileInfo(QString::fromStdString(*api::core(s).path())).absoluteFilePath() ==
                                                         QFileInfo(QString::fromStdString(source)).absoluteFilePath();
    std::string mode = "copy";
    bool withFiles = false;
    const bool files = !same && refersToFiles(*data);
    if ((data->value("dependencies", 0) > 0 && !same) || files) {
        QMenu menu(this);
        menu.setObjectName("pasteModeMenu");
        addCommandItem(menu, "pasteCopyDependencies");
        QAction* deep = files ? addCommandItem(menu, "pasteWithFiles") : nullptr;
        QAction* link = addCommandItem(menu, "pasteAsLinks");
        if (source.empty() || !api::core(s).path()) {
            link->setEnabled(false);
            link->setToolTip(text("ui.paste.linkNeedsPath"));
            menu.setToolTipsVisible(true);
        }
        QAction* chosen = menu.exec(QCursor::pos());
        if (!chosen) return;
        mode = chosen == link ? "link" : "copy";
        withFiles = chosen == deep;
    }
    auto r = api_assembly::of(s).pasteElement(*data, mode, withFiles);
    if (!r) {
        feedback_->fail(r.error(), FailDetails().onFile(QString::fromStdString(source)));
        return;
    }
    const size_t count = data->contains("elements") && (*data)["elements"].is_array() ? (*data)["elements"].size() : 1;
    showToast(text("ui.paste.done", {{"count", QString::number(count)}}));
}

void MainWindow::localizeInstance(const std::string& instanceId, bool withFiles) {
    auto r = api_assembly::of(model_->session()).localizeInstance(instanceId, withFiles);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    const auto d = api::core(model_->session()).document().document;
    const int i = d->elementIndex(*r);
    showToast(text("ui.localize.done", {{"name", i >= 0 ? QString::fromStdString(d->elements()[size_t(i)].name()) : QString()}}));
}

void MainWindow::localizeView(const std::string& viewId) {
    auto r = api_assembly::of(model_->session()).localizeView(viewId);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    const auto d = api::core(model_->session()).document().document;
    const int i = d->elementIndex(*r);
    showToast(text("ui.localize.done", {{"name", i >= 0 ? QString::fromStdString(d->elements()[size_t(i)].name()) : QString()}}));
}

void MainWindow::chooseReplacement(const std::string& subjectId, bool view) {
    auto& s = model_->session();
    std::string subjectName;
    api::Json ref;
    {
        const auto d = api::core(s).document().document;
        const std::string active = d->active().id();
        if (view) {
            for (const auto& sh : d->active().sheets())
                for (const auto& v : sh.views())
                    if (v.id() == subjectId) subjectName = v.name();
        } else {
            for (const auto& x : d->active().instances())
                if (x.id() == subjectId) subjectName = x.name();
        }
        QMenu menu(this);
        menu.setObjectName("replaceMenu");
        std::vector<app_library::ComponentCandidate> all;
        for (const auto& e : d->elements()) all.push_back({e.id(), e.name(), e.kind()});
        const auto shown = app_library::componentCandidates(all, [&](const std::string& id) { return id == active || (!view && api_assembly::of(s).insertWouldCycle(id)); });
        for (const auto& e : shown) {
            QAction* a = menu.addAction(commandIcon(iconKind(e.kind)), QString::fromStdString(e.name));
            a->setObjectName(QString("replace_%1").arg(d->elementIndex(e.id) + 1));
            a->setData(QString::fromStdString(e.id));
        }
        menu.addSeparator();
        QAction* fromFile = addReplaceFromFileItem(menu, api::core(s).path().has_value());
        QAction* chosen = menu.exec(QCursor::pos());
        if (!chosen) return;
        if (chosen != fromFile) ref = api::Json{{"element", chosen->data().toString().toStdString()}};
    }
    if (ref.is_null()) {
        if (!api::core(s).path()) {
            feedback_->fail(Error("API_NO_PATH"));
            return;
        }
        QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
        const QString path = QFileDialog::getOpenFileName(this, txt("ui.xref.replaceWithObjectFromFile"), {}, txt("ui.common.construeDocumentConstrue"), nullptr, opt);
        if (path.isEmpty()) return;
        auto objects = api_links::Links::fileElements(path.toStdString());
        if (!objects) {
            feedback_->fail(objects.error(), FailDetails().onFile(path));
            return;
        }
        std::vector<app_library::ComponentCandidate> all;
        for (const auto& e : *objects) all.push_back({e.id, e.name, e.kind});
        const auto candidates = app_library::componentCandidates(all);
        if (candidates.empty()) {
            feedback_->fail(Error("API_NOT_COMPONENT"), FailDetails().onFile(path));
            return;
        }
        std::string element = candidates.front().id;
        if (candidates.size() > 1) {
            QMenu menu(this);
            menu.setObjectName("replaceFileMenu");
            for (const auto& e : candidates) {
                QAction* a = menu.addAction(commandIcon(iconKind(e.kind)), QString::fromStdString(e.name));
                a->setData(QString::fromStdString(e.id));
            }
            QAction* chosen = menu.exec(QCursor::pos());
            if (!chosen) return;
            element = chosen->data().toString().toStdString();
        }
        ref = api::Json{{"file", path.toStdString()}, {"element", element}};
    }
    auto r = view ? api_assembly::of(s).replaceView(subjectId, ref) : api_assembly::of(s).replaceInstance(subjectId, ref);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    QString target;
    if (ref.contains("file")) target = QFileInfo(QString::fromStdString(ref["file"].get<std::string>())).fileName();
    else {
        const auto d = api::core(s).document().document;
        if (const int i = d->elementIndex(ref["element"].get<std::string>()); i >= 0) target = QString::fromStdString(d->elements()[size_t(i)].name());
    }
    showToast(text("ui.replace.done", {{"name", QString::fromStdString(subjectName)}, {"target", target}}));
}

}
