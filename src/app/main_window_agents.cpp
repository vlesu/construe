// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"

#include "app_agent/access.h"
#include "app_widgets/command_registry.h"
#include "app_agent/harness.h"
#include "app_widgets/messages.h"
#include "app_widgets/portable.h"
#include "app_widgets/session_log_api.h"
#include "base_json/json.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QMenu>
#include <QStatusBar>

namespace construe::app {

void MainWindow::buildAgentsMenu(QMenu* file) {
    QMenu* m = file->addMenu(txt("ui.agent.menu"));
    m->setObjectName("menuAgents");
    auto item = [this, m](const char* object, auto fn) {
        const CommandSpec* c = commandSpec(object);
        auto* a = new QAction(c ? commandTitle(*c) : QString(object), this);
        a->setObjectName(object);
        a->setMenuRole(QAction::NoRole);
        m->addAction(a);
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    item("actionAgentClaudeDesktop", [this] { connectHarness(int(app_agent::Harness::ClaudeDesktop)); });
    item("actionAgentClaudeCode", [this] { connectHarness(int(app_agent::Harness::ClaudeCode)); });
    item("actionAgentCodex", [this] { connectHarness(int(app_agent::Harness::Codex)); });
    item("actionAgentCopySettings", [this] { copyAgentSettings(); });
    m->addSeparator();
    item("actionAgentUndo", [this] { undoAgentEdits(); });
    app_agent::onAgentsChanged(this, [this] { updateAgentIndicator(); });
    app_agent::onAgentsChanged(this, [this] { updateAvailability(); });
}

bool MainWindow::enableAgents() {
    appSettings_->setRecord("agents/enabled", "1");
    std::string error;
    if (!app_agent::startServer(storageLayout().dataDir.toStdString(), &error)) {
        showToast(text("ui.agent.serverFailed", {{"detail", QString::fromStdString(error)}}), true);
        return false;
    }
    return true;
}

void MainWindow::connectHarness(int harness) {
    if (!enableAgents()) return;
    const app_agent::Harness h = app_agent::Harness(harness);
    const QString program = QApplication::applicationFilePath();
    const app_agent::HarnessWrite w = app_agent::writeHarnessConfig(h, program.toStdString());
    const QString path = QString::fromStdString(w.path);
    if (!w.ok) {
        showToast(text("ui.agent.writeFailed", {{"file", path}, {"detail", QString::fromStdString(w.detail)}}), true);
        return;
    }
    rememberBridgeCommand(program);
    const QString name = QString::fromStdString(app_agent::harnessName(h));
    const QString permissions = QString::fromStdString(w.permissionPath);
    const QString denied = QString::fromStdString(w.deniedRule);
    QString message = permissions.isEmpty()
                          ? text("ui.agent.written", {{"file", path}, {"harness", name}})
                          : text("ui.agent.writtenAllowed", {{"file", path}, {"permissions", permissions}, {"harness", name}});
    if (!denied.isEmpty()) message += "\n" + text("ui.agent.deniedRule", {{"rule", denied}, {"file", permissions}});
    showToast(message, !denied.isEmpty());
}

void MainWindow::rememberBridgeCommand(const QString& program) {
    QStringList own = bridgeCommands();
    own.removeAll(program);
    own.prepend(program);
    while (own.size() > BRIDGE_COMMANDS_KEPT) own.removeLast();
    Json list = Json::array();
    for (const QString& c : own) list.push_back(c.toStdString());
    appSettings_->setRecord("agents/bridgeCommands", QString::fromStdString(list.dump()));
}

QStringList MainWindow::bridgeCommands() const {
    QStringList out;
    try {
        for (const auto& c : Json::parse(appSettings_->record("agents/bridgeCommands").toStdString()))
            if (c.is_string()) out << QString::fromStdString(c.get<std::string>());
    } catch (...) {
    }
    return out;
}

void MainWindow::refreshHarnessSettings() {
    const QString program = QApplication::applicationFilePath();
    std::vector<std::string> own;
    for (const QString& c : bridgeCommands()) own.push_back(c.toStdString());
    const app_agent::HarnessRefresh r = app_agent::refreshHarnessConfigs(program.toStdString(), own);
    for (const std::string& f : r.rewritten) logSession(LogLevel::Info, "agents: bridge path updated in " + QString::fromStdString(f));
    for (const std::string& f : r.failed) logSession(LogLevel::Warning, "agents: bridge path not updated in " + QString::fromStdString(f));
    if (!r.rewritten.empty()) rememberBridgeCommand(program);
}

void MainWindow::copyAgentSettings() {
    if (!enableAgents()) return;
    QApplication::clipboard()->setText(QString::fromStdString(app_agent::connectionSettingsText(
        QApplication::applicationFilePath().toStdString(), txt("ui.agent.copyCommand"), txt("ui.agent.copyServer"))));
    showToast(txt("ui.agent.copied"));
}

void MainWindow::undoAgentEdits() {
    if (agentDoc_ && app_agent::undoAgent(agentDoc_->id())) {
        onDocumentChanged();
        updateAvailability();
    }
}

void MainWindow::updateAgentIndicator() {
    if (!statusAgents_) return;
    const auto clients = app_agent::clients();
    statusAgents_->setVisible(!clients.empty());
    if (clients.empty()) return;
    statusAgents_->setText(clients.size() == 1 ? text("ui.agent.connected", {{"name", QString::fromStdString(clients[0].client)}})
                                               : text("ui.agent.connectedN", {{"count", QString::number(clients.size())}}));
    QStringList rows;
    for (const auto& c : clients) {
        const QString since = QDateTime::fromMSecsSinceEpoch(c.since).toLocalTime().toString("HH:mm");
        rows << QString("%1 (%2, %3)").arg(QString::fromStdString(c.client), QString::fromStdString(c.session), since);
    }
    statusAgents_->setProperty("agentsList", rows);
}

void MainWindow::showAgentsList() {
    auto* menu = new QMenu(this);
    menu->setObjectName("agentsList");
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addSection(txt("ui.agent.listTitle"));
    for (const QString& r : statusAgents_->property("agentsList").toStringList()) menu->addAction(r)->setEnabled(false);
    for (const auto& r : app_agent::longCommands()) {
        QAction* a = menu->addAction(text("ui.agent.cancelRunning", {{"method", QString::fromStdString(r.method)}, {"client", QString::fromStdString(r.client)}}));
        a->setObjectName("agentCancelRunning");
        const int call = r.call;
        connect(a, &QAction::triggered, this, [call] { app_agent::cancelRunning(call); });
    }
    menu->popup(statusAgents_->mapToGlobal(QPoint(0, 0)));
}

}
