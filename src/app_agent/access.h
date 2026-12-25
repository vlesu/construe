// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_net/server.h"
#include "app_agent/app_agent_export.h"
#include "app_agent/permissions.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class QObject;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {
class View;
}

namespace construe::app_agent {

class CONSTRUE_APP_AGENT_API AgentDocument {
public:
    virtual ~AgentDocument();
    virtual std::string agentDocumentId() const = 0;
    virtual uint64_t agentGeneration() const = 0;
    virtual api::Session& agentSession() = 0;
    virtual std::string agentTitle() const = 0;
    virtual Json agentSelection() const = 0;
    virtual Json agentHumanLog(std::optional<double> seconds, size_t limit) const;
    virtual QWidget* agentWindow() = 0;
    virtual void agentClose() = 0;
    virtual void agentSaved();
};
CONSTRUE_APP_AGENT_API void addAgentDocument(AgentDocument* d);
CONSTRUE_APP_AGENT_API void removeAgentDocument(AgentDocument* d);
CONSTRUE_APP_AGENT_API std::string nextAgentDocumentId();

class CONSTRUE_APP_AGENT_API WindowDocument {
public:
    virtual ~WindowDocument();
    virtual std::string id() const = 0;
    virtual void newDocument() = 0;
    virtual void setOnClose(std::function<void()> f) = 0;
    virtual void setOnSaved(std::function<void()> f) = 0;
};
CONSTRUE_APP_AGENT_API std::unique_ptr<WindowDocument> createWindowDocument(QWidget* window, app::View* view,
                                                                            std::function<api::Session&()> session);

CONSTRUE_APP_AGENT_API void setTestMode(bool testMode);
CONSTRUE_APP_AGENT_API bool startServer(const std::string& dataDir, std::string* error = nullptr);
CONSTRUE_APP_AGENT_API bool serverRunning();
CONSTRUE_APP_AGENT_API std::string connectionFile();
CONSTRUE_APP_AGENT_API void syncDocuments();
CONSTRUE_APP_AGENT_API void automaticEdit(api::Session& session, const Json& edit);
CONSTRUE_APP_AGENT_API void allowFolderForAll(const std::string& folder);
CONSTRUE_APP_AGENT_API bool grantFolder(const std::string& value);
CONSTRUE_APP_AGENT_API std::vector<api_net::ClientInfo> clients();
CONSTRUE_APP_AGENT_API std::vector<api_net::Server::Running> longCommands();
CONSTRUE_APP_AGENT_API bool runningOn(const std::string& document);
CONSTRUE_APP_AGENT_API void cancelRunning(int call);
CONSTRUE_APP_AGENT_API bool canUndoAgent(const std::string& document);
CONSTRUE_APP_AGENT_API bool undoAgent(const std::string& document);

using Opener = std::function<Result<WindowDocument*>(const std::optional<std::string>& path)>;
CONSTRUE_APP_AGENT_API void setOpener(Opener opener);
CONSTRUE_APP_AGENT_API void removeDocument(WindowDocument* d);
using DocumentOpener = std::function<Result<AgentDocument*>(const std::optional<std::string>& path)>;
CONSTRUE_APP_AGENT_API void setDocumentOpener(DocumentOpener opener);
CONSTRUE_APP_AGENT_API void setQuitter(std::function<void()> quitter);
CONSTRUE_APP_AGENT_API void setReportOpener(std::function<void()> opener);
CONSTRUE_APP_AGENT_API void onAgentsChanged(QObject* context, std::function<void()> f);
CONSTRUE_APP_AGENT_API void onAccessAsked(QObject* context, std::function<void(const std::string& path)> f);
CONSTRUE_APP_AGENT_API void onSetupShown(QObject* context, std::function<void(const std::string& client)> f);

CONSTRUE_APP_AGENT_API AgentPermissions permissions();
CONSTRUE_APP_AGENT_API void setPermissions(const AgentPermissions& p);
CONSTRUE_APP_AGENT_API api_net::Host& agentHost();
CONSTRUE_APP_AGENT_API void registerAgentInterfaceWords();

}
