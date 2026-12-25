// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/access.h"
#include "app_agent/harness.h"
#include "app_agent/modes.h"
#include "app_agent/settings.h"

#include "app_agent/agent_host.h"
#include "app_agent/agent_settings_widget.h"
#include "app_agent/agent_window.h"
#include "app_agent/harness_config.h"
#include "app_agent/headless.h"
#include "app_agent/mcp_bridge.h"
#include "app_agent/mcp_replay.h"
#include "app_view/view.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <utility>

namespace construe::app_agent {

AgentDocument::~AgentDocument() = default;
Json AgentDocument::agentHumanLog(std::optional<double>, size_t) const { return Json::array(); }
void AgentDocument::agentSaved() {}
WindowDocument::~WindowDocument() = default;
AgentSettings::~AgentSettings() = default;

namespace {

QString qstr(const std::string& s) { return QString::fromStdString(s); }
std::string utf8(const QString& s) { return s.toStdString(); }
app::AgentAccess& access() { return app::AgentAccess::shared(); }

class WindowDocumentImpl final : public WindowDocument {
public:
    WindowDocumentImpl(QWidget* window, app::View* view, std::function<api::Session&()> session)
        : doc_(std::make_unique<app::WindowAgentDocument>(window, view, std::move(session))) {}
    std::string id() const override { return doc_->agentDocumentId(); }
    void newDocument() override { doc_->newDocument(); }
    void setOnClose(std::function<void()> f) override { doc_->onClose = std::move(f); }
    void setOnSaved(std::function<void()> f) override { doc_->onSaved = std::move(f); }
    app::WindowAgentDocument* doc() const { return doc_.get(); }

private:
    std::unique_ptr<app::WindowAgentDocument> doc_;
};

AgentDocument* inner(WindowDocument* d) { return d ? static_cast<WindowDocumentImpl*>(d)->doc() : nullptr; }

class AgentSettingsImpl final : public QObject, public AgentSettings {
public:
    explicit AgentSettingsImpl(app::AgentSettingsWidget* w) : QObject(w), w_(w) {}
    QWidget* widget() const override { return w_; }
    void refresh() override { w_->refresh(); }

private:
    app::AgentSettingsWidget* w_;
};

app::Harness toHarness(Harness h) {
    switch (h) {
    case Harness::ClaudeDesktop: return app::Harness::ClaudeDesktop;
    case Harness::ClaudeCode: return app::Harness::ClaudeCode;
    case Harness::Codex: return app::Harness::Codex;
    }
    return app::Harness::ClaudeDesktop;
}

std::vector<std::string> utf8List(const QStringList& l) {
    std::vector<std::string> r;
    r.reserve(size_t(l.size()));
    for (const QString& s : l) r.push_back(utf8(s));
    return r;
}

}

std::unique_ptr<WindowDocument> createWindowDocument(QWidget* window, app::View* view, std::function<api::Session&()> session) {
    return std::make_unique<WindowDocumentImpl>(window, view, std::move(session));
}

void setTestMode(bool testMode) { access().setTestMode(testMode); }

bool startServer(const std::string& dataDir, std::string* error) {
    QString e;
    const bool ok = access().start(qstr(dataDir), &e);
    if (!ok && error) *error = utf8(e);
    return ok;
}

bool serverRunning() { return access().running(); }
std::string connectionFile() { return utf8(access().connectionFile()); }
void syncDocuments() { access().sync(); }
void automaticEdit(api::Session& session, const Json& edit) { access().automaticEdit(session, edit); }
void allowFolderForAll(const std::string& folder) { access().allowFolderForAll(folder); }
bool grantFolder(const std::string& value) { return app::grantAgentFolder(qstr(value)); }
std::vector<api_net::ClientInfo> clients() { return access().clients(); }
std::vector<api_net::Server::Running> longCommands() { return access().longCommands(); }
bool runningOn(const std::string& document) { return access().runningOn(document); }
void cancelRunning(int call) { access().cancelRunning(call); }
bool canUndoAgent(const std::string& document) { return access().canUndoAgent(document); }
bool undoAgent(const std::string& document) { return access().undoAgent(document); }

void setOpener(Opener opener) {
    if (!opener) {
        access().setOpener({});
        return;
    }
    access().setOpener([opener = std::move(opener)](const std::optional<std::string>& path) -> Result<AgentDocument*> {
        auto r = opener(path);
        if (!r) return r.error();
        return inner(*r);
    });
}

void removeDocument(WindowDocument* d) {
    if (auto* doc = inner(d)) access().remove(doc);
}

void addAgentDocument(AgentDocument* d) {
    if (d) access().add(d);
}

void removeAgentDocument(AgentDocument* d) {
    if (d) access().remove(d);
}

void setDocumentOpener(DocumentOpener opener) { access().setOpener(std::move(opener)); }

void setQuitter(std::function<void()> quitter) { access().setQuitter(std::move(quitter)); }
void setReportOpener(std::function<void()> opener) { access().setReportOpener(std::move(opener)); }

void onAgentsChanged(QObject* context, std::function<void()> f) {
    QObject::connect(&access(), &app::AgentAccess::agentsChanged, context, std::move(f));
}

void onAccessAsked(QObject* context, std::function<void(const std::string&)> f) {
    QObject::connect(&access(), &app::AgentAccess::accessAsked, context, [f = std::move(f)](const QString& path) { f(utf8(path)); });
}

void onSetupShown(QObject* context, std::function<void(const std::string&)> f) {
    QObject::connect(&access(), &app::AgentAccess::setupShown, context, [f = std::move(f)](const QString& client) { f(utf8(client)); });
}

AgentPermissions permissions() { return access().permissions(); }
void setPermissions(const AgentPermissions& p) { access().setPermissions(p); }
api_net::Host& agentHost() { return access(); }
void registerAgentInterfaceWords() { app::registerAgentInterfaceWords(); }

AgentSettings* createAgentSettings(bool testMode, QWidget* parent) {
    auto* w = new app::AgentSettingsWidget(testMode, std::nullopt, parent);
    return new AgentSettingsImpl(w);
}

std::string harnessName(Harness h) { return utf8(app::harnessName(toHarness(h))); }
std::string harnessConfigPath(Harness h) { return utf8(app::harnessConfigPath(toHarness(h))); }
std::string harnessPermissionPath(Harness h) { return utf8(app::harnessPermissionPath(toHarness(h))); }

HarnessWrite writeHarnessConfig(Harness h, const std::string& program) {
    const app::ConfigWrite w = app::writeHarnessConfig(toHarness(h), qstr(program));
    return {w.ok, utf8(w.path), utf8(w.detail), utf8(w.permissionPath), utf8(w.deniedRule)};
}

HarnessRefresh refreshHarnessConfigs(const std::string& program, const std::vector<std::string>& ownCommands) {
    QStringList own;
    for (const auto& c : ownCommands) own << qstr(c);
    const app::ConfigRefresh r = app::refreshHarnessConfigs(qstr(program), own);
    return {utf8List(r.rewritten), utf8List(r.failed)};
}

std::string connectionSettingsText(const std::string& program, const std::string& commandLabel, const std::string& serverLabel) {
    return utf8(app::connectionSettingsText(qstr(program), qstr(commandLabel), qstr(serverLabel)));
}

int runMcpBridge(int argc, char** argv) { return app::runMcpBridge(argc, argv); }
int runMcpReplay(int argc, char** argv) { return app::runMcpReplay(argc, argv); }
int runHeadlessWith(int argc, char** argv, const HeadlessHooks& hooks) { return app::runHeadless(argc, argv, hooks); }
int runHeadless(int argc, char** argv) { return app::runHeadless(argc, argv); }
std::string mcpClientId(const std::string& dataDir) { return app::mcpClientId(qstr(dataDir)); }

}
