// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_net/api_net_export.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api_net {

using Json = construe::Json;

inline constexpr size_t MAX_MESSAGE_BYTES = size_t(64) << 20;
inline constexpr size_t MAX_CLIENTS = 8;
inline constexpr int UI_BLOCK_LIMIT_MS = 200;

struct Outgoing {
    int connection = 0;
    std::string line;
    bool close = false;
};

struct DocumentEntry {
    std::string id;
    api::Session* session = nullptr;
    uint64_t generation = 0;
    std::string title;
};

struct ClientInfo {
    int connection = 0;
    std::string session;
    std::string client;
    std::string clientId;
    int64_t since = 0;
    std::string bridgeSession;
};

class CONSTRUE_API_NET_API Host {
public:
    virtual ~Host();
    virtual std::vector<DocumentEntry> documents() = 0;
    virtual Json selection(const std::string& document);
    virtual Json humanLog(const std::string& document, std::optional<double> seconds, size_t limit);
    virtual Result<Json> render(const std::string& document, const Json& params);
    virtual bool rendersAnyThread() const;
    virtual Result<Json> renderOf(api::Session& session, const Json& params);
    enum class Access { Allowed, Denied, Ask };
    virtual Access access(const ClientInfo& client, const std::string& path, const std::string& document);
    virtual void askAccess(int ticket, const ClientInfo& client, const std::string& path, const std::string& document);
    virtual void clientsChanged();
    virtual void clientGreeted(const ClientInfo& client);
    virtual Json instance();
    virtual Result<std::string> openDocument(const std::optional<std::string>& path);
    virtual Status closeDocument(const std::string& document);
    virtual void documentSaved(const std::string& document);
    virtual Status quit();
    virtual Status answerAccess(const std::string& path, const std::string& decision);
    virtual Json reportFiles(const std::string& document, bool attachDocument);
};

class CONSTRUE_API_NET_API Window {
public:
    virtual ~Window();
    virtual Json messages(const std::string& document) = 0;
    virtual Status dismiss(const std::string& document, int id) = 0;
    virtual Json takeNew(const std::string& document) = 0;
    virtual void agentChanged(const std::string& document, const std::string& method, uint64_t revision) = 0;
};
CONSTRUE_API_NET_API void setWindow(Window* window);

class CONSTRUE_API_NET_API Server {
public:
    Server(api::Session& session, std::string key);
    Server(Host& host, std::string key);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    std::vector<Outgoing> connect(int connection);
    std::vector<Outgoing> receive(int connection, const std::string& line);
    void disconnect(int connection);
    std::vector<Outgoing> sync();
    std::vector<Outgoing> poll();
    bool waiting() const;
    std::vector<Outgoing> accessDecided(int ticket, bool allowed, const std::string& decision = {});
    std::vector<Outgoing> accessRecheck(int ticket);
    std::vector<Outgoing> automaticEdit(const std::string& document, const Json& edit);
    bool waitIdle(int timeoutMs);
    void setBlockLimit(int ms);
    int blockLimit() const;
    void setCallDelayForTest(int ms);
    struct Running {
        int call = 0;
        std::string document, client, session, method, job;
    };
    std::vector<Running> running() const;
    std::vector<Outgoing> cancelRunning(int call);

    std::vector<DocumentEntry> documents();
    size_t connections() const;
    std::vector<ClientInfo> clients() const;
    const std::string& key() const;
    Json connectionInfo(int port, long long pid) const;
    bool canUndoAgent(const std::string& document) const;
    Result<Json> undoAgent(const std::string& document);

    static std::string newKey();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

CONSTRUE_API_NET_API Status adoptMirrorStep(api::Session& s, api::Session& mirror, const std::string& labelKey);

}
