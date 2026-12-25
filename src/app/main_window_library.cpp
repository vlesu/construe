// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_widgets/panel_message_api.h"
#include "app_view/place_pick.h"

#include "app_widgets/messages.h"
#include "api/core.h"
#include "api_assembly/assembly_state.h"
#include "api_library/catalogs.h"
#include "api_library/parts.h"

#include <QDir>
#include <QFileInfo>

namespace construe::app {

QString MainWindow::userLibraryDirectory() const {
    const QString set = appSettings_->value("library/userDirectory").toString();
    if (!set.isEmpty()) return set;
    return dataDir_.isEmpty() ? QString() : dataDir_ + "/library";
}

void MainWindow::applyLibraryDirectories() {
    std::vector<std::string> dirs;
    const QString user = userLibraryDirectory();
    if (!user.isEmpty() && QFileInfo(user).isDir()) dirs.push_back(QDir::cleanPath(user).toStdString());
    for (const QString& d : appSettings_->value("library/directories").toStringList()) dirs.push_back(QDir::cleanPath(d).toStdString());
    for (auto& d : api_library::Catalogs::defaultLibraryDirectories()) dirs.push_back(d);
    api_library::of(model_->session()).setLibraryLanguage(language().toStdString());
    api_library::of(model_->session()).setLibraryDirectories(dirs);
    if (mode_ == Mode::Library) libraryPanel_->reload();
}

void MainWindow::openLibrary() {
    if (mode_ != Mode::Part) return;
    setMode(Mode::Library);
    libraryPanel_->reset(assemblyActive());
    updateAvailability();
}

void MainWindow::openLibraryReplace(const std::string& instance) {
    if (mode_ != Mode::Part && mode_ != Mode::Properties) return;
    auto& s = model_->session();
    const doc::LibraryPart* lp = api_assembly::of(s).instanceLibraryPart(instance);
    if (!lp || !assemblyActive()) return;
    std::string size;
    const auto held = api::core(s).document().document;
    for (const auto& in : held->active().instances())
        if (in.id() == instance)
            for (const auto& r : in.variantRows())
                if (r.table == lp->sizesTable) size = r.row;
    if (size.empty())
        if (const auto* t = lp->document->variantTable(lp->sizesTable)) size = t->active;
    const std::string package = lp->package;
    replaceGroup_ = {instance};
    for (const auto& id : tree_->selectedIds("instance")) {
        if (id == instance || id.find('/') != std::string::npos) continue;
        const doc::LibraryPart* other = api_assembly::of(s).instanceLibraryPart(id);
        if (other && other->package == package) replaceGroup_.push_back(id);
    }
    setMode(Mode::Library);
    libraryPanel_->startReplace(instance, package, size, api_assembly::of(s).libraryAttachmentPlaces(instance));
    syncPanelSelection();
    updateAvailability();
}

void MainWindow::acceptLibraryReplace() {
    if (mode_ != Mode::Library || libraryPanel_->replacing().empty() || !libraryPanel_->canInsert()) return;
    const bool several = replaceGroup_.size() > 1 && replaceGroup_.front() == libraryPanel_->replacing();
    auto r = several ? api_assembly::of(model_->session()).replaceLibraryParts(replaceGroup_, libraryPanel_->packageId(), libraryPanel_->size())
                     : api_assembly::of(model_->session()).replaceLibraryPart(libraryPanel_->replacing(), libraryPanel_->packageId(),
                                                                          libraryPanel_->size(), libraryPanel_->targets());
    if (!r) {
        libraryPanel_->setSeatMessage(errorText(r.error()));
        return;
    }
    setMode(Mode::Part);
}

void MainWindow::acceptLibrary() {
    if (mode_ == Mode::Library && !libraryPanel_->replacing().empty()) {
        acceptLibraryReplace();
        return;
    }
    if (mode_ == Mode::Library && libraryPanel_->seatIsMain()) {
        acceptSeat();
        return;
    }
    insertLibraryPlain();
}

void MainWindow::insertLibraryPlain() {
    if (mode_ != Mode::Library || !assemblyActive() || !libraryPanel_->canInsert()) return;
    const bool nonEmpty = !api::core(model_->session()).document().document->active().instances().empty();
    auto r = api_library::partsOf(model_->session()).insertLibraryPart(libraryPanel_->packageId(), libraryPanel_->size(), std::nullopt,
                                                 libraryPanel_->designationStandard(), libraryPanel_->options());
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    setMode(Mode::Part);
    if (nonEmpty) startMateSeries(*r);
}

void MainWindow::acceptSeat() {
    if (mode_ != Mode::Library || !assemblyActive() || !libraryPanel_->canSeat()) return;
    auto r = api_assembly::of(model_->session()).attachLibraryPart(libraryPanel_->packageId(), libraryPanel_->size(), libraryPanel_->targets(),
                                                 libraryPanel_->designationStandard(), libraryPanel_->options());
    if (!r) {
        libraryPanel_->setSeatMessage(errorText(r.error()));
        return;
    }
    setMode(Mode::Part);
}

CommandPanel::PickOutcome MainWindow::pickedInLibrary(const PickTarget& t) {
    using O = CommandPanel::PickOutcome;
    const bool vertex = t.kind == PickTarget::Kind::Vertex;
    if (mode_ != Mode::Library) return O::NotTaken;
    if (!assemblyActive()) return O::Refused;
    if (t.kind != PickTarget::Kind::Face && !vertex) {
        const std::string mref = mateRefOf(t, api::core(model_->session()).document().document->active());
        auto f = mref.empty() ? Result<PlacePick>(Error("SOL_AXIS_NO_HOLE").with("name", t.name)) : placeFaceOf(model_->session(), t.kind, mref);
        if (!f) {
            libraryPanel_->setSeatMessage(errorText(f.error()));
            return O::Refused;
        }
        libraryPanel_->picked(f->ref, f->kind, f->diameter, false);
        return O::Taken;
    }
    if (t.body.empty()) return O::Refused;
    const auto slash = t.body.rfind('/');
    if (slash == std::string::npos) return O::Refused;
    const std::string ref = t.body.substr(0, slash) + "/" + t.name;
    libraryPanel_->commandPanel()->rememberTarget(ref, t);
    const auto si = vertex ? std::nullopt : api_assembly::of(model_->session()).assemblyFaceSurface(ref);
    libraryPanel_->picked(ref, si ? std::optional(si->kind) : std::nullopt, si ? 2 * si->radius : 0, vertex);
    return O::Taken;
}

void MainWindow::openLibrarySave() {
    const std::string kind = api::core(model_->session()).document().document->active().kind();
    if (mode_ != Mode::Part || (kind != "part" && kind != "assembly")) return;
    setMode(Mode::LibrarySave);
    librarySavePanel_->reset();
}

void MainWindow::acceptLibrarySave() {
    if (mode_ != Mode::LibrarySave) return;
    const QString dir = userLibraryDirectory();
    if (dir.isEmpty()) {
        librarySavePanel_->setMessage(settingMessage("ui.library.noUserFolder"));
        return;
    }
    QDir().mkpath(dir);
    api::LibrarySaveDef def = librarySavePanel_->definition();
    def.parent = QDir::cleanPath(dir).toStdString();
    auto r = api_library::partsOf(model_->session()).saveLibraryPart(def);
    if (!r) {
        librarySavePanel_->setMessage(errorText(r.error()));
        return;
    }
    applyLibraryDirectories();
    setMode(Mode::Part);
    showToast(text("ui.library.saved", {{"title", QString::fromStdString(def.description.title)}}));
}

void MainWindow::cmdUpdateFromLibrary() {
    if (mode_ != Mode::Part) return;
    auto r = api_library::partsOf(model_->session()).updateFromLibraryVersions();
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    auto list = [](const std::vector<std::string>& xs) {
        QStringList out;
        for (const auto& x : xs) out << QString::fromStdString(x);
        return out.join(", ");
    };
    QStringList parts;
    if (!r->updated.empty()) parts << text("ui.library.updated", {{"count", QString::number(r->updated.size())}});
    for (const auto& v : r->versions)
        parts << (v.from > 0 ? text("ui.library.versionUpdated", {{"package", QString::fromStdString(v.package)},
                                                                    {"from", QString::number(v.from)},
                                                                    {"to", QString::number(v.to)}})
                             : text("ui.library.versionSet", {{"package", QString::fromStdString(v.package)}, {"to", QString::number(v.to)}}));
    if (!r->sameVersion.empty()) parts << text("ui.library.sameVersion", {{"packages", list(r->sameVersion)}});
    if (!r->newerCopy.empty()) parts << text("ui.library.newerCopy", {{"packages", list(r->newerCopy)}});
    if (!r->unavailable.empty()) parts << text("ui.library.unavailable", {{"folders", list(r->unavailable)}});
    if (!r->missing.empty()) parts << text("ui.library.missing", {{"packages", list(r->missing)}});
    const bool lost = !r->missing.empty() || !r->unavailable.empty();
    const bool warn = lost || !r->sameVersion.empty() || !r->newerCopy.empty();
    showToast(parts.isEmpty() ? text("ui.library.upToDate") : parts.join(" "),
              !warn ? ToastKind::Info : lost && r->updated.empty() ? ToastKind::Error : ToastKind::Warning);
}

}
