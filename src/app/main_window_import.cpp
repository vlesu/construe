// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/core.h"
#include "api_elements/elements.h"
#include "api_exchange_brep/brep.h"
#include "api_exchange_freecad/freecad.h"
#include "api_exchange_mesh/mesh.h"
#include "io_mesh/exchange_report.h"
#include "api_reconstruct/reconstruction.h"
#include "app/main_window.h"
#include "app_widgets/panel_message_api.h"
#include "app_widgets/session_log_api.h"
#include "app_library/library_api.h"
#include "app/long_operation.h"
#include "app_widgets/messages.h"
#include "library/standards.h"

#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>

#include <algorithm>

namespace construe::app {

void MainWindow::beginImport(const QString& path, bool mesh) {
    importPath_ = path;
    importMesh_ = mesh;
    setMode(Mode::Import);
    importPanel_->reset(QFileInfo(path).fileName().toStdString(), mesh, appSettings_->healTolerance(), appSettings_->roundTolerance());
}

void MainWindow::acceptImport() {
    if (mode_ != Mode::Import) return;
    const QString path = importPath_;
    const bool mesh = importMesh_, recognize = importPanel_->recognize();
    const double heal = importPanel_->healTolerance(), round = importPanel_->roundTolerance();
    setMode(Mode::Part);
    auto& session = model_->session();
    const auto d = api::core(session).document().document;
    const QString file = QFileInfo(path).fileName();
    std::vector<std::string> created;
    const QString opTitle = text("ui.longOp.import", {{"file", file}});
    const library::StandardFilter standards = app_library::standardFilterOf(appSettings_->libraryStandards());
    if (mesh) {
        std::optional<Result<api_exchange_mesh::MeshImportPrepared>> prep;
        if (!LongOperation::run(this, opTitle, [&](const Cancel* c) { prep = api_exchange_mesh::of(session).prepareImportMesh(path.toStdString(), c, 0, standards); }) || !prep)
            return feedback_->fail(Error("API_CANCELLED"));
        const BusyScope busy;
        auto r = *prep ? api_exchange_mesh::of(session).applyImportMesh(std::move(**prep)) : Result<api_exchange_mesh::MeshImportReport>(prep->error());
        if (!r) {
            feedback_->fail(r.error(), FailDetails().in(d.get()).titled(file));
            return;
        }
        int faces = 0, triangles = 0;
        bool all = true;
        for (const auto& b : r->bodies) {
            faces += b.faces;
            triangles += b.triangles;
            all = all && b.fitted;
            created.push_back(b.element);
        }
        if (all) showToast(text("ui.importMesh.done", {{"file", file}, {"faces", QString::number(faces)}}));
        else showToast(text("ui.importMesh.polyhedral", {{"file", file}, {"triangles", QString::number(triangles)}}), ToastKind::Warning);
    } else {
        api_exchange_brep::StepImportReport report;
        std::optional<Result<api_exchange_brep::StepImportPrepared>> prep;
        if (!LongOperation::run(this, opTitle, [&](const Cancel* c) { prep = api_exchange_brep::of(session).prepareImportStep(path.toStdString(), {.healTolerance = heal, .dedupe = true, .nameByFile = true, .singlePart = true, .library = true, .libraryStandards = standards}, c); }) ||
            !prep)
            return feedback_->fail(Error("API_CANCELLED"));
        const BusyScope busy;
        auto r = *prep ? api_exchange_brep::of(session).applyImportStep(std::move(**prep), &report) : Result<std::vector<std::string>>(prep->error());
        if (!r) {
            feedback_->fail(r.error(), FailDetails().in(d.get()).titled(file));
            return;
        }
        created = *r;
        auto mm = [](double v) { return QString::number(v, 'g', 3); };
        double before = 0, after = 0, unhealed = 0;
        int healed = 0;
        for (const auto& b : report.bodies) {
            if (b.healed) ++healed, before = std::max(before, b.tolerance), after = std::max(after, b.healedTolerance);
            else unhealed = std::max(unhealed, b.tolerance);
        }
        if (unhealed > 0)
            showToast(settingMessage(unhealed > heal ? "ui.import.tolerance" : "ui.import.healFailed",
                                     {{"file", file}, {"tol", mm(unhealed)}, {"heal", mm(heal)}}), ToastKind::Warning);
        else if (healed > 0)
            showToast(text("ui.import.healed", {{"file", file}, {"count", QString::number(healed)}, {"before", mm(before)}, {"after", mm(after)}}));
        else if (report.surfaceBodies > 0)
            showToast(text("ui.import.surfaceBodies", {{"file", file}, {"count", QString::number(report.surfaceBodies)}}));
        else if (report.sewnBodies > 0)
            showToast(text("ui.import.sewn", {{"file", file}, {"count", QString::number(report.sewnBodies)}}));
        else if (report.libraryInstances > 0)
            showToast(text("ui.import.library", {{"file", file}, {"count", QString::number(report.libraryInstances)}}));
        else
            showToast(text("ui.import.done", {{"file", file}}));
    }
    if (!recognize) return;

    const std::string root = api::core(session).document().document->active().id();
    for (const auto& id : created) {
        const auto cur = api::core(session).document().document;
        const int i = cur->elementIndex(id);
        if (i < 0 || !cur->elements()[size_t(i)].isBody()) continue;
        auto r = runReconstruct(id, {.roundTolerance = round, .replace = true, .productSeconds = appSettings_->recognizeProductSeconds(),
                                     .bodySeconds = appSettings_->recognizeBodySeconds()});
        if (!r) {
            feedback_->fail(r.error());
            return;
        }
        const auto nd = api::core(session).document().document;
        const int pi = nd->elementIndex(r->element);
        const QString name = pi >= 0 ? QString::fromStdString(nd->elements()[size_t(pi)].name()) : QString();
        if (!r->replaced) {
            showToast(text("ui.reconstruct.kept", {{"name", name}}), false, keepRecReport(*r));
        } else if (!r->assembly.empty()) {
            const int ai = nd->elementIndex(r->assembly);
            const QString asmName = ai >= 0 ? QString::fromStdString(nd->elements()[size_t(ai)].name()) : name;
            int full = 0, partial = 0, importOnly = 0;
            for (const auto& p : r->parts) (p.level == "full" ? full : p.level == "partial" ? partial : importOnly)++;
            showToast(text("ui.reconstruct.multi", {{"count", QString::number(r->parts.size())}, {"full", QString::number(full)},
                                                    {"partial", QString::number(partial)}, {"importOnly", QString::number(importOnly)},
                                                    {"instances", QString::number(r->instances)}, {"name", asmName}}),
                      false, keepRecReport(*r));
        } else {
            showToast(text(("ui.reconstruct." + r->level).c_str(), {{"name", name}}), false, keepRecReport(*r));
        }
    }
    const auto nd = api::core(session).document().document;
    const int ri = nd->elementIndex(root);
    if (ri >= 0 && !nd->elements()[size_t(ri)].isBody() && nd->active().id() != root) api_elements::of(session).setActiveElement(root);
}

Result<api::ReconstructReport> MainWindow::runReconstruct(const std::string& body, const api::ReconstructOptions& options) {
    auto& session = model_->session();
    const auto d = api::core(session).document().document;
    const int i = d->elementIndex(body);
    const QString name = i >= 0 ? QString::fromStdString(d->elements()[size_t(i)].name()) : QString::fromStdString(body);
    std::optional<Result<api::ReconstructPrepared>> prep;
    if (!LongOperation::run(this, text("ui.longOp.reconstruct", {{"name", name}}),
                            [&](const Cancel* c) { prep = api_reconstruct::of(session).prepareReconstruct(body, options, c); }) ||
        !prep)
        return Error("API_CANCELLED");
    if (!*prep) return prep->error();
    const BusyScope busy;
    return api_reconstruct::of(session).applyReconstruct(std::move(**prep));
}

void MainWindow::cmdImportFcstd() {
    if (mode_ != Mode::Part) return;
    if (!confirmDiscard()) return;
    QFileDialog::Options opt = testMode_ ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
    const QString path = QFileDialog::getOpenFileName(this, txt("ui.main.importFreecad"), QString(), "FreeCAD (*.FCStd)", nullptr, opt);
    if (path.isEmpty()) return;
    openFcstdPath(path);
}

void MainWindow::openFcstdPath(const QString& path) {
    auto& session = model_->session();
    api_exchange_freecad::FcstdOpenOptions options;
    if (auto linked = api_exchange_freecad::of(session).fcstdLinkedFiles(path.toStdString()); linked && !linked->empty()) {
        QStringList files;
        for (size_t i = 0; i < linked->size() && i < 5; ++i) files << QFileInfo(QString::fromStdString((*linked)[i].file)).fileName();
        if (linked->size() > 5) files << "…";
        QMessageBox box(QMessageBox::Question, "construe",
                        text("ui.fcstdLinked.question", {{"file", QFileInfo(path).fileName()},
                                                         {"count", QString::number(qulonglong(linked->size()))},
                                                         {"files", files.join(", ")}}),
                        QMessageBox::NoButton, this);
        box.setObjectName("fcstdLinkedQuestion");
        QAbstractButton* set = box.addButton(txt("ui.fcstdLinked.set"), QMessageBox::AcceptRole);
        QAbstractButton* single = box.addButton(txt("ui.fcstdLinked.single"), QMessageBox::NoRole);
        box.addButton(txt("ui.common.cancel"), QMessageBox::RejectRole);
        box.setDefaultButton(qobject_cast<QPushButton*>(set));
        box.exec();
        if (box.clickedButton() == set) options.linked = true;
        else if (box.clickedButton() != single) return;
    }
    std::optional<Result<api_exchange_freecad::FcstdPrepared>> prep;
    if (!LongOperation::run(this, text("ui.longOp.import", {{"file", QFileInfo(path).fileName()}}),
                            [&](const Cancel* c) { prep = api_exchange_freecad::of(session).prepareOpenFcstd(path.toStdString(), c, options); }) ||
        !prep)
        return feedback_->fail(Error("API_CANCELLED"));
    const BusyScope busy;
    auto r = *prep ? api_exchange_freecad::of(session).applyOpenFcstd(std::move(**prep)) : Result<api_exchange_freecad::FcstdReport>(prep->error());
    if (!r) {
        feedback_->fail(r.error(), FailDetails().onFile(path).titled(QFileInfo(path).fileName()));
        return;
    }
    tree_->resetViewState();
    resetSelectionForNewDocument();
    noteFileUsed(path);
    logSession(LogLevel::Info, "file imported: " + QDir::toNativeSeparators(path));
    sketch_->close();
    setMode(Mode::Part);
    view_->fitAll();
    if (!fcstdReport_) {
        fcstdReport_ = app_service::createExchangeReportWindow(this);
        registerSeparateWindow(fcstdReport_->widget());
    }
    fcstdReport_->open(text("ui.fcstdReport.import", {{"file", QFileInfo(path).fileName()}}).toStdString(), r->entries);
}

void MainWindow::cmdExportFcstd(bool activeOnly) {
    if (mode_ != Mode::Part || exportPending_) return;
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    auto& session = model_->session();
    const std::string active = api::core(session).document().document->active().id();
    QString suggested = QString::fromStdString(api_exchange_mesh::of(session).exportFileName(active));
    if (!activeOnly && api::core(session).path()) suggested = QFileInfo(QString::fromStdString(*api::core(session).path())).completeBaseName();
    QString path = QFileDialog::getSaveFileName(this, txt("ui.main.exportFreecad"), suggested + ".FCStd", "FreeCAD (*.FCStd)", nullptr, opt);
    if (path.isEmpty()) return;
    if (!path.endsWith(".fcstd", Qt::CaseInsensitive)) path += ".FCStd";
    const QString file = QFileInfo(path).fileName();
    const std::optional<std::string> element = activeOnly ? std::optional<std::string>(active) : std::nullopt;
    api_exchange_mesh::of(session).syncBeforeExport();
    std::optional<Result<api_exchange_freecad::FcstdExportPrepared>> prep;
    const bool finished = LongOperation::run(this, text("ui.longOp.exportFcstd", {{"file", file}}),
                                             [&](const Cancel* c) { prep = api_exchange_freecad::of(session).prepareExportFcstd(path.toStdString(), element, c); });
    if (!finished || !prep || (!*prep && prep->error().code == "API_CANCELLED")) {
        logSession(LogLevel::Info, "export cancelled: " + QDir::toNativeSeparators(path));
        showToast(text("ui.export.cancelled", {{"file", file}}));
        return;
    }
    auto r = [&] {
        const BusyScope busy;
        return *prep ? api_exchange_freecad::of(session).applyExportFcstd(std::move(**prep)) : Result<api_exchange_freecad::FcstdReport>(prep->error());
    }();
    const auto d = api::core(session).document().document;
    if (!r) {
        feedback_->fail(r.error(), FailDetails().in(d.get()).onFile(path).titled(QFileInfo(path).fileName()));
        return;
    }
    int linkedFiles = 0;
    for (const auto& e : r->entries)
        if (e.type == "file" && e.kind == exchange::ReportKind::Transferred) ++linkedFiles;
    showToast(linkedFiles ? text("ui.fcstdExport.doneSet", {{"file", file}, {"count", QString::number(linkedFiles)}})
                          : text("ui.fcstdExport.done", {{"file", file}}));
    if (!fcstdReport_) {
        fcstdReport_ = app_service::createExchangeReportWindow(this);
        registerSeparateWindow(fcstdReport_->widget());
    }
    fcstdReport_->open(text("ui.fcstdReport.export", {{"file", file}}).toStdString(), r->entries);
}

}
