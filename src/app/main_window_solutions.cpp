// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_widgets/panel_message_api.h"
#include "app_view/place_pick.h"

#include "app_library/library_api.h"
#include "app_widgets/messages.h"
#include "api/core.h"
#include "api_assembly/assembly_state.h"
#include "api_library/catalogs.h"
#include "api_solutions/commands.h"
#include "api_solutions/solution_catalog.h"

#include <QDir>
#include <QFileInfo>

namespace construe::app {

void MainWindow::cmdSolution() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    setMode(Mode::Solution);
    solutionWizard_->setDefaultCut(appSettings_->connectionCut());
    solutionWizard_->setStandards(app_library::standardFilterOf(appSettings_->libraryStandards()));
    solutionWizard_->start(std::nullopt);
    updateAvailability();
}

void MainWindow::openSolutionWizard(const std::string& feature) {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    setMode(Mode::Solution);
    if (api_solutions::of(model_->session()).setConnectionEditing(feature)) model_->noteRecomputeRequested();
    solutionWizard_->setStandards(app_library::standardFilterOf(appSettings_->libraryStandards()));
    solutionWizard_->start(feature);
    tree_->rebuild(feature);
    updateAvailability();
}

CommandPanel::PickOutcome MainWindow::pickedInSolution(const PickTarget& t, const std::optional<QVector3D>& at) {
    using O = CommandPanel::PickOutcome;
    if (mode_ != Mode::Solution && mode_ != Mode::SolutionRecord) return O::NotTaken;
    std::optional<std::array<double, 3>> p;
    if (at) p = std::array<double, 3>{at->x(), at->y(), at->z()};
    if (t.kind == PickTarget::Kind::Face && !t.body.empty()) {
        const auto slash = t.body.rfind('/');
        if (slash == std::string::npos) return O::Refused;
        const std::string ref = t.body.substr(0, slash) + "/" + t.name;
        CommandPanel* panel = mode_ == Mode::SolutionRecord ? solutionRecorder_->commandPanel() : solutionWizard_->commandPanel();
        panel->rememberTarget(ref, t);
        const bool taken = mode_ == Mode::SolutionRecord ? solutionRecorder_->picked(ref, api_assembly::of(model_->session()).assemblyFaceKind(ref), p)
                                                         : solutionWizard_->picked(ref, api_assembly::of(model_->session()).assemblyFaceKind(ref), p);
        return taken ? O::Taken : O::Refused;
    }
    if (t.kind == PickTarget::Kind::None) return O::Refused;
    const std::string mref = mateRefOf(t, api::core(model_->session()).document().document->active());
    if (mref.empty()) return O::Refused;
    if (mode_ == Mode::SolutionRecord) {
        auto f = placeFaceOf(model_->session(), t.kind, mref);
        if (!f) {
            solutionRecorder_->setMessage(errorText(f.error()));
            return O::Refused;
        }
        return solutionRecorder_->picked(f->ref, f->kind, std::nullopt) ? O::Taken : O::Refused;
    }
    if (t.kind == PickTarget::Kind::Edge && solutionWizard_->pickedEdge(mref)) return O::Taken;
    if (t.kind == PickTarget::Kind::Plane) {
        auto f = placeFaceOf(model_->session(), t.kind, mref);
        if (!f) {
            solutionWizard_->setMessage(errorText(f.error()));
            return O::Refused;
        }
        return solutionWizard_->picked(f->ref, f->kind, std::nullopt) ? O::Taken : O::Refused;
    }
    if (!solutionWizard_->toPlacesStep()) {
        if (t.kind == PickTarget::Kind::SketchEntity && solutionWizard_->pickedPointsSketch(t.body)) return O::Taken;
        solutionWizard_->setMessage(solutionWizard_->commandPanel()->needed());
        return O::Refused;
    }
    auto faces = api_assembly::of(model_->session()).holeAxisFaces(mref, solutionWizard_->frameFaceRef());
    if (!faces) {
        if (t.kind == PickTarget::Kind::SketchEntity && solutionWizard_->pickedPointsSketch(t.body)) return O::Taken;
        solutionWizard_->setMessage(errorText(faces.error()));
        return O::Taken;
    }
    solutionWizard_->pickedAxes(*faces);
    return O::Taken;
}

void MainWindow::solutionSameHoles() {
    if (mode_ != Mode::Solution || solutionWizard_->axes().empty()) return;
    auto faces = api_assembly::of(model_->session()).holeAxisFaces(solutionWizard_->axes().back(), solutionWizard_->frameFaceRef(), true);
    if (!faces) {
        solutionWizard_->setMessage(errorText(faces.error()));
        return;
    }
    solutionWizard_->pickedAxes(*faces, false);
}

void MainWindow::acceptSolution() {
    if (mode_ != Mode::Solution || !solutionWizard_->commandPanel()->canAccept()) return;
    auto& s = model_->session();
    if (const auto& f = solutionWizard_->editing()) {
        Json inputs = solutionWizard_->inputs(), choices = solutionWizard_->choices();
        const auto held = api::core(s).document().document;
        if (const auto cf = held->active().find(*f); cf && cf->pattern()) {
            const Json& def = cf->pattern()->def();
            for (const auto& [key, all] : {std::pair<const char*, Json*>{"inputs", &inputs}, {"choices", &choices}})
                if (def.contains(key) && def[key].is_object() && all->is_object())
                    for (auto it = def[key].begin(); it != def[key].end(); ++it)
                        if (!all->contains(it.key())) (*all)[it.key()] = nullptr;
        }
        if (auto r = api_solutions::of(s).updateSolutionAxes(*f, inputs, solutionWizard_->axes(), choices, solutionWizard_->cut(),
                                                         solutionWizard_->commandPoints());
            !r) {
            solutionWizard_->setMessage(errorText(r.error()));
            return;
        }
    } else if (auto r = api_solutions::of(s).applySolutionAxes(solutionWizard_->packageId(), solutionWizard_->inputs(),
                                            solutionWizard_->axes().size() > 1 ? solutionWizard_->axes() : std::vector<std::string>{},
                                            solutionWizard_->choices(), solutionWizard_->cut(), solutionWizard_->mixedPoints(),
                                            solutionWizard_->commandPoints());
               !r) {
        solutionWizard_->setMessage(errorText(r.error()));
        return;
    }
    setMode(Mode::Part);
}

void MainWindow::openSolutionRecorder() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    setMode(Mode::SolutionRecord);
    solutionRecorder_->reset();
    std::vector<std::pair<QString, std::string>> editable;
    const QString user = QDir::cleanPath(userLibraryDirectory());
    for (const auto& it : api_solutions::catalogOf(model_->session()).solutionCatalog()->items)
        if (it.shadowedBy.empty() && !user.isEmpty() && QDir::cleanPath(QString::fromStdString(it.solution.dir)).startsWith(user + "/"))
            editable.emplace_back(QString::fromStdString(it.solution.definition.value("title", std::string())), it.solution.definition.value("id", std::string()));
    solutionRecorder_->setEditable(std::move(editable));
    updateAvailability();
}

void MainWindow::openSavedSolution(const QString& id) {
    if (mode_ != Mode::SolutionRecord) return;
    auto r = api_solutions::of(model_->session()).solutionRecording(id.toStdString());
    if (!r) {
        solutionRecorder_->setMessage(errorText(r.error()));
        return;
    }
    solutionRecorder_->load(r->recording, r->dir);
}

void MainWindow::acceptSolutionRecord() {
    if (mode_ != Mode::SolutionRecord || !solutionRecorder_->canSave()) return;
    const QString dir = userLibraryDirectory();
    if (dir.isEmpty()) {
        solutionRecorder_->setMessage(settingMessage("ui.library.noUserFolder"));
        return;
    }
    QDir().mkpath(dir);
    const QString edit = QString::fromStdString(solutionRecorder_->editDir());
    const QFileInfo editInfo(edit);
    auto r = edit.isEmpty() ? api_solutions::of(model_->session()).saveSolution(QDir::cleanPath(dir).toStdString(), solutionRecorder_->folder().toStdString(),
                                                             *solutionRecorder_->definition(), solutionRecorder_->files())
                            : api_solutions::of(model_->session()).saveSolution(QDir::cleanPath(editInfo.absolutePath()).toStdString(), editInfo.fileName().toStdString(),
                                                             *solutionRecorder_->definition(), solutionRecorder_->files(), true);
    if (!r) {
        solutionRecorder_->setMessage(errorText(r.error()));
        return;
    }
    applyLibraryDirectories();
    setMode(Mode::Part);
    showToast(text("ui.record.saved", {{"title", solutionRecorder_->title()}}));
}

}
