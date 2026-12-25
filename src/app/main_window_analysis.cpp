// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_features/feature_tree_api.h"
#include "app_features/measure_panel_api.h"
#include "app_features/study_panel_api.h"
#include "app_view/view.h"
#include "app_widgets/command_menu.h"
#include "app_widgets/messages.h"

#include "api/core.h"
#include "api_analysis/analysis.h"
#include "api_elements/elements.h"
#include "doc/model.h"

#include <QFileDialog>
#include <QInputDialog>
#include <QMenu>
#include <QSignalBlocker>
#include <QToolButton>
#include <QTreeWidget>

namespace construe::app {

void MainWindow::cmdStudy() {
    if (mode_ != Mode::Part) return;
    const auto d = api::core(model_->session()).document().document;
    const Json def = {{"kind", "static"}, {"mesh", {{"size", "medium"}}}, {"fixtures", Json::array()}, {"loads", Json::array()}};
    auto id = api_analysis::of(model_->session()).addStudy(d->active().id(), def);
    if (!id) return showToast(errorText(id.error(), d.get()), true);
    openStudy(*id, false);
}

void MainWindow::openStudy(const std::string& id, bool results) {
    if (mode_ != Mode::Part) return;
    if (!study_) {
        study_ = app_features::createStudyPanel(*model_, view_);
        study_->setFileChooser([this](const QString& title, const QString& name, const QString& filter) {
            const QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
            return QFileDialog::getSaveFileName(this, title, name, filter, nullptr, opt);
        });
        study_->onSceneChanged(this, [this] {
            if (!study_->resultBodies().empty()) view_->setBodies(study_->resultBodies());
            else rebuildScene();
            syncStudyResultButton();
        });
        study_->onMaterialRequested(this, [this](const QString& element) { studyMaterial(element); });
        study_->onStateChanged(this, [this] { tree_->rebuild(); });
        study_->widget()->installEventFilter(this);
    }
    if (measure_ && measure_->widget()->isVisible()) measure_->widget()->hide();
    study_->open(id, results);
    tree_->rebuild();
    followRibbonMode();
}

void MainWindow::cmdStudyResult() {
    if (mode_ != Mode::Part) return syncStudyResultButton();
    if (study_ && !study_->resultBodies().empty()) {
        study_->open(study_->study(), false);
        return syncStudyResultButton();
    }
    std::string id = study_ ? study_->study() : std::string();
    if (id.empty()) {
        const auto d = api::core(model_->session()).document().document;
        for (const auto& st : d->active().studies()) id = st.value("id", std::string());
    }
    if (id.empty()) {
        showToast(txt("ui.study.noStudy"), ToastKind::Warning);
        return syncStudyResultButton();
    }
    openStudy(id, true);
    syncStudyResultButton();
}

void MainWindow::syncStudyResultButton() {
    if (auto* b = buttons_["studyResult"]) {
        const QSignalBlocker block(b);
        b->setChecked(study_ && !study_->resultBodies().empty());
    }
}

void MainWindow::studyMaterial(const QString& element) {
    const std::string id = element.toStdString();
    if (study_) study_->close();
    auto& s = model_->session();
    if (api::core(s).activeElement() != id)
        if (auto r = api_elements::of(s).setActiveElement(id); !r) return showToast(errorText(r.error()), true);
    cmdProperties();
}

bool MainWindow::fillTreeStudyMenu(QMenu& menu, const QString& kind, const std::string& id) {
    if (kind == "studies") {
        addCommandItem(menu, "tree_studyNew", [this] { cmdStudy(); });
        return true;
    }
    if (kind != "study") return false;
    auto& s = model_->session();
    addCommandItem(menu, "tree_edit", [this, id] { openStudy(id, false); });
    addCommandItem(menu, "tree_studyRun", [this, id] {
        openStudy(id, false);
        if (auto r = api_analysis::of(model_->session()).runStudy(id); !r) showToast(errorText(r.error()), true);
        tree_->rebuild();
    });
    QAction* res = addCommandItem(menu, "tree_studyResults", [this, id] { openStudy(id, true); });
    res->setEnabled(bool(api_analysis::of(s).studyResult(id)));
    menu.addSeparator();
    addCommandItem(menu, "tree_rename", [this, id] {
        Json rec;
        for (const auto& el : api::core(model_->session()).document().document->elements())
            for (const auto& st : el.studies())
                if (st.value("id", std::string()) == id) rec = st;
        bool ok = false;
        const QString name = QInputDialog::getText(this, txt("ui.study.renameTitle"), txt("ui.study.name"), QLineEdit::Normal,
                                                   QString::fromStdString(rec.value("name", std::string())), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        if (auto r = api_analysis::of(model_->session()).updateStudy(id, {{"name", name.toStdString()}}); !r) showToast(errorText(r.error()), true);
    });
    bool suppressed = false;
    for (const auto& el : api::core(s).document().document->elements())
        for (const auto& st : el.studies())
            if (st.value("id", std::string()) == id) suppressed = st.value("suppressed", false);
    addCommandItem(menu, "tree_suppress", suppressed ? 1 : 0, [this, id, suppressed] {
        if (auto r = api_analysis::of(model_->session()).updateStudy(id, {{"suppressed", suppressed ? Json(nullptr) : Json(true)}}); !r)
            showToast(errorText(r.error()), true);
    });
    addCommandItem(menu, "tree_delete", [this, id] {
        if (study_ && study_->study() == id) study_->close();
        if (auto r = api_analysis::of(model_->session()).removeStudy(id); !r) showToast(errorText(r.error()), true);
    });
    return true;
}

}
