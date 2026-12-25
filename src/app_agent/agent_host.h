// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/app_agent_export.h"

#include "api_net/server.h"
#include "app_agent/access.h"
#include "app_agent/agent_permissions.h"

#include <QObject>
#include <QString>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {

class ApiServer;

using AgentDocument = app_agent::AgentDocument;
using app_agent::nextAgentDocumentId;

class CONSTRUE_APP_AGENT_API AgentAccess : public QObject, public api_net::Host {
    Q_OBJECT
public:
    static AgentAccess& shared();

    void setTestMode(bool testMode) { testMode_ = testMode; }
    void add(AgentDocument* d);
    void remove(AgentDocument* d);
    bool start(const QString& dataDir, QString* error = nullptr);
    bool running() const { return server_ != nullptr; }
    void stop();
    QString connectionFile() const;
    void sync();
    void automaticEdit(api::Session& session, const Json& edit);
    void allowFolderForAll(const std::string& folder);
    bool grantFolder(const std::string& folder, const std::string& clientId = {}, const std::string& client = {});
    AgentPermissions permissions() const;
    void setPermissions(const AgentPermissions& p);
    std::vector<api_net::ClientInfo> clients() const;
    std::vector<api_net::Server::Running> longCommands() const;
    bool runningOn(const std::string& document) const;
    void cancelRunning(int call);
    void setCallDelayForTest(int ms);
    void setHoldForTest(const std::string& method, int ms);
    bool canUndoAgent(const std::string& document) const;
    bool undoAgent(const std::string& document);
    void answer(const std::string& path, const std::string& document, int decision);
    bool setupOpen(const std::string& clientKey) const { return setups_.count(clientKey) > 0; }
    void setupClosed(const std::string& clientKey);
    void setReportOpener(std::function<void()> opener) { reportOpener_ = std::move(opener); }
    void openReport() const {
        if (reportOpener_) reportOpener_();
    }
    bool testMode() const { return testMode_; }
    using Opener = std::function<Result<AgentDocument*>(const std::optional<std::string>& path)>;
    void setOpener(Opener opener) { opener_ = std::move(opener); }
    void setQuitter(std::function<void()> quitter) { quitter_ = std::move(quitter); }

    QWidget* windowOf(const std::string& document) const;
    api::Session* sessionOf(const std::string& document) const;
    std::string documentOfWindow(const QWidget* window) const;
    std::vector<api_net::DocumentEntry> documents() override;
    Json selection(const std::string& document) override;
    Json humanLog(const std::string& document, std::optional<double> seconds, size_t limit) override;
    Result<Json> render(const std::string& document, const Json& params) override;
    bool rendersAnyThread() const override { return true; }
    Result<Json> renderOf(api::Session& session, const Json& params) override;
    Access access(const api_net::ClientInfo& client, const std::string& path, const std::string& document) override;
    void askAccess(int ticket, const api_net::ClientInfo& client, const std::string& path, const std::string& document) override;
    void clientsChanged() override;
    void clientGreeted(const api_net::ClientInfo& client) override;
    Json instance() override;
    Result<std::string> openDocument(const std::optional<std::string>& path) override;
    Status closeDocument(const std::string& document) override;
    void documentSaved(const std::string& document) override;
    Status quit() override;
    Status answerAccess(const std::string& path, const std::string& decision) override;
    Json reportFiles(const std::string& document, bool attachDocument) override;

signals:
    void agentsChanged();
    void accessAsked(const QString& path);
    void setupShown(const QString& client);

public:
    ~AgentAccess() override;

private:
    AgentAccess();
    AgentDocument* find(const std::string& id) const;
    void showQuestion(const std::string& key);

    std::vector<AgentDocument*> docs_;
    bool testMode_ = false;
    int callDelayMs_ = 0;
    std::unique_ptr<ApiServer> server_;
    std::vector<std::string> allowAll_;
    struct Question {
        std::vector<int> tickets;
        api_net::ClientInfo client;
        std::string path, document;
    };
    std::map<std::string, Question> questions_;
    std::set<std::string> setups_;
    std::set<std::string> setupShown_;
    std::map<std::string, std::vector<int>> setupTickets_;
    std::vector<std::pair<int, AgentPermission>> connAllowed_;
    Opener opener_;
    std::function<void()> quitter_;
    std::function<void()> reportOpener_;
};

CONSTRUE_APP_AGENT_API bool grantAgentFolder(const QString& value);

CONSTRUE_APP_AGENT_API std::string agentClientKey(const api_net::ClientInfo& client);

CONSTRUE_APP_AGENT_API std::string agentKindName(int pickKind);

CONSTRUE_APP_AGENT_API void registerAgentInterfaceWords();

}
