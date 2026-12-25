// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app/kernel_fault_offer.h"
#include "app_widgets/messages.h"
#include "app_widgets/session_log_api.h"
#include "app_service/settings.h"
#include "api/core.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QPushButton>

#include <algorithm>
#include <vector>

namespace construe::app {

namespace {

bool g_offered = false;
QStringList g_restartPaths;

MainWindow* questionWindow() {
    if (auto* w = qobject_cast<MainWindow*>(QApplication::activeWindow())) return w;
    for (QWidget* t : QApplication::topLevelWidgets())
        if (auto* w = qobject_cast<MainWindow*>(t); w && w->isVisible()) return w;
    return nullptr;
}

void onKernelFault(const QString& entry, const QString& detail) {
    logSession(LogLevel::Warning, "kernel hardware fault: " + entry + ": " + detail);
    if (g_offered) return;
    MainWindow* w = questionWindow();
    if (!w) return;
    g_offered = true;
    w->offerRestartAfterKernelFault();
}

}

void installKernelFaultOffer() {
    api::setHardwareFaultListener([](const std::string& entry, const std::string& detail) {
        if (!qApp) return;
        const QString e = QString::fromStdString(entry), d = QString::fromStdString(detail);
        QMetaObject::invokeMethod(qApp, [e, d] { onKernelFault(e, d); }, Qt::QueuedConnection);
    });
}

void resetKernelFaultOfferForTest() {
    g_offered = false;
    g_restartPaths.clear();
}

QStringList MainWindow::restartPaths() const { return g_restartPaths; }

void MainWindow::offerRestartAfterKernelFault() {
    QMessageBox box(QMessageBox::Warning, txt("ui.kernelFault.title"), txt("ui.kernelFault.question"), QMessageBox::NoButton, this);
    box.setObjectName("kernelFaultBox");
    QPushButton* restart = box.addButton(txt("ui.kernelFault.restart"), QMessageBox::AcceptRole);
    restart->setObjectName("kernelFaultRestart");
    QPushButton* goOn = box.addButton(txt("ui.kernelFault.continue"), QMessageBox::RejectRole);
    goOn->setObjectName("kernelFaultContinue");
    box.setDefaultButton(restart);
    box.setEscapeButton(goOn);
    box.exec();
    if (box.clickedButton() != restart) return;
    std::vector<QPointer<MainWindow>> all;
    for (QWidget* t : QApplication::topLevelWidgets())
        if (auto* w = qobject_cast<MainWindow*>(t); w && w->isVisible()) all.emplace_back(w);
    std::sort(all.begin(), all.end(), [](const QPointer<MainWindow>& a, const QPointer<MainWindow>& b) { return a->recoveryWindow() < b->recoveryWindow(); });
    QStringList paths;
    for (const auto& w : all) {
        if (!w) continue;
        QString saved;
        if (!w->saveForRestart(saved)) return;
        if (!saved.isEmpty()) paths << saved;
    }
    logSession(LogLevel::Info, "restart after a kernel fault: " + QString::number(paths.size()) + " document(s)");
    if (testMode_) {
        g_restartPaths = paths;
        return;
    }
    const QString appImage = QString::fromStdString(app_service::runningAppImage());
    const QString program = appImage.isEmpty() ? QCoreApplication::applicationFilePath() : appImage;
    if (paths.isEmpty()) QProcess::startDetached(program, {});
    for (const QString& p : paths) QProcess::startDetached(program, {p});
    for (const auto& w : all) {
        if (!w) continue;
        w->closeConfirmed_ = true;
        w->close();
    }
}

bool MainWindow::saveForRestart(QString& saved) {
    saved.clear();
    const auto path = api::core(model_->session()).path();
    if (!path && !api::core(model_->session()).document().modified) return true;
    if (!path) {
        if (!cmdSaveAs() || !waitSaved()) return false;
        saved = QString::fromStdString(*api::core(model_->session()).path());
        return true;
    }
    if (cmdSave() && waitSaved()) {
        saved = QString::fromStdString(*api::core(model_->session()).path());
        return true;
    }
    const QFileInfo original(QString::fromStdString(*path));
    const QString other = original.absoluteDir().filePath(original.completeBaseName() + ".recovered.construe");
    if (!startSave(other) || !waitSaved()) return false;
    saved = other;
    return true;
}

}
