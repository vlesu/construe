// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_assembly/mate_panel_api.h"
#include "app_assembly/motion_panel_api.h"
#include "app_features/feature_tree_api.h"
#include "app_view/view.h"
#include "app_view/view_frame.h"
#include "app_widgets/command_menu.h"
#include "app_widgets/messages.h"

#include "api/core.h"
#include "api_assembly/assembly_state.h"
#include "api_assembly/motion.h"
#include "doc/model.h"

#include <QInputDialog>
#include <QMenu>

namespace construe::app {

bool MainWindow::motionOpen() const { return motion_ && !motion_->study().empty(); }

void MainWindow::cmdMotionNew() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    auto id = api_assembly::MotionApi(model_->session()).addMotion(Json{{"duration", 2.0}, {"fps", 30}});
    if (!id) return showToast(errorText(id.error()), true);
    openMotion(*id);
}

void MainWindow::openMotion(const std::string& id) {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    if (!motion_) {
        motion_ = app_assembly::createMotionStudyPanel(*model_, view_);
        motion_->onShowFrame(this, [this](const app_assembly::MotionPlacements& p) {
            motionShown_.clear();
            for (const auto& [path, m] : p)
                if (path.find('/') == std::string::npos) motionShown_[path] = m;
            highlight_ = app_assembly::motionCollidingParts(*motion_);
            auto glyphs = app_assembly::motionGlyphs(*motion_);
            view_->setMotionGlyphs(std::move(glyphs.springs), std::move(glyphs.forces));
            rebuildScene();
        });
        motion_->onClosed(this, [this] {
            motionShown_.clear();
            view_->setMotionGlyphs({}, {});
            highlight_.clear();
            rebuildScene();
            tree_->rebuild();
            followRibbonMode();
        });
        motion_->setFrameRenderer([this](const app_assembly::MotionPlacements& p, const std::vector<double>& camera, int w, int h) {
            const auto keep = motionShown_;
            const Camera cam = view_->camera();
            motionShown_.clear();
            for (const auto& [path, m] : p)
                if (path.find('/') == std::string::npos) motionShown_[path] = m;
            rebuildScene();
            if (camera.size() == 9) {
                Camera c = cam;
                c.center = QVector3D(float(camera[0]), float(camera[1]), float(camera[2]));
                c.direction = QVector3D(float(camera[3]), float(camera[4]), float(camera[5])).normalized();
                c.up = QVector3D(float(camera[6]), float(camera[7]), float(camera[8])).normalized();
                view_->setCamera(c);
            }
            const double dpr = view_->devicePixelRatioF();
            QImage img = renderFrame(*view_, w > 0 ? w : int(view_->width() * dpr), h > 0 ? h : int(view_->height() * dpr));
            if (camera.size() == 9) view_->setCamera(cam);
            motionShown_ = keep;
            rebuildScene();
            return img;
        });
    }
    motion_->start(id);
    tree_->rebuild();
    followRibbonMode();
}

void MainWindow::closeMotion() {
    if (motion_ && !motion_->study().empty()) motion_->start({});
    motionShown_.clear();
}

void MainWindow::cmdMotionRock() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    const auto ids = tree_->selectedIds("mate");
    const auto d = api::core(model_->session()).document().document;
    for (const auto& id : ids)
        for (const auto& m : d->active().mates())
            if (m.id() == id && !doc::mateCoordinates(m.type(), m.kind()).empty()) {
                editMate(id);
                if (auto* b = mate_->commandPanel()->findChild<QPushButton*>("mateRock")) b->setChecked(true);
                return;
            }
    showToast(txt("ui.motion.selectMate"), ToastKind::Warning);
}

void MainWindow::cmdMotionExtremes() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    if (!motionOpen()) {
        const auto d = api::core(model_->session()).document().document;
        if (d->active().motions().empty()) return showToast(txt("ui.motion.noStudy"), ToastKind::Warning);
        openMotion(d->active().motions().back().id());
    }
    if (auto* b = motion_->commandPanel()->findChild<QPushButton*>("motionExtremes")) b->click();
}

bool MainWindow::fillTreeMotionMenu(QMenu& menu, const QString& kind, const std::string& id) {
    if (kind == "mate") {
        const auto d = api::core(model_->session()).document().document;
        bool coords = false;
        for (const auto& m : d->active().mates())
            if (m.id() == id) coords = !doc::mateCoordinates(m.type(), m.kind()).empty();
        if (!coords || mode_ != Mode::Part || !assemblyActive()) return true;
        menu.addSeparator();
        for (const char* page : {"friction", "spring"})
            addCommandItem(menu, page == std::string("friction") ? "tree_mateFriction" : "tree_mateSpring", [this, id, page] {
                if (!motionOpen()) {
                    const auto dd = api::core(model_->session()).document().document;
                    if (dd->active().motions().empty()) cmdMotionNew();
                    else openMotion(dd->active().motions().back().id());
                }
                if (motion_ && !app_assembly::motionAddDynamicsRow(*motion_, page, id)) showToast(txt("ui.motion.selectMate"), ToastKind::Warning);
            });
        return true;
    }
    if (kind == "motions") {
        addCommandItem(menu, "tree_motionNew", [this] { cmdMotionNew(); });
        return true;
    }
    if (kind != "motion") return false;
    addCommandItem(menu, "tree_edit", [this, id] { openMotion(id); });
    addCommandItem(menu, "tree_motionSolve", [this, id] {
        openMotion(id);
        if (auto* b = motion_->commandPanel()->findChild<QPushButton*>("motionSolve")) b->click();
    });
    menu.addSeparator();
    addCommandItem(menu, "tree_rename", [this, id] {
        std::string cur;
        for (const auto& m : api::core(model_->session()).document().document->active().motions())
            if (m.id() == id) cur = m.name();
        bool ok = false;
        const QString name = QInputDialog::getText(this, txt("ui.motion.renameTitle"), txt("ui.common.name"), QLineEdit::Normal,
                                                   QString::fromStdString(cur), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        if (auto r = api_assembly::MotionApi(model_->session()).renameMotion(id, name.toStdString()); !r) showToast(errorText(r.error()), true);
    });
    addCommandItem(menu, "tree_delete", [this, id] {
        if (motion_ && motion_->study() == id) closeMotion();
        if (auto r = api_assembly::MotionApi(model_->session()).deleteMotion(id); !r) showToast(errorText(r.error()), true);
    });
    return true;
}

}
