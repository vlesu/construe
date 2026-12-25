// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_net/agent.h"
#include "api_net/net_server.h"
#include "api/core.h"
#include "api_catalog/client.h"
#include "base_error/error.h"
#include "base_util/thread.h"
#include "base_json/json.h"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::api_net {
Window* currentWindow();
}

namespace construe::api::net {

void forgetWindowState(const void* server);

class ServerImpl {
public:
    ServerImpl(Session& session, std::string key);
    ServerImpl(Host& host, std::string key);
    ~ServerImpl();
    ServerImpl(const ServerImpl&) = delete;
    ServerImpl& operator=(const ServerImpl&) = delete;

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
    void setBlockLimit(int ms) { blockLimitMs_ = ms; }
    int blockLimit() const { return blockLimitMs_; }
    void setCallDelayForTest(int ms) { callDelayMs_ = ms; }
    using Running = Server::Running;
    std::vector<Running> running() const;
    std::vector<Outgoing> cancelRunning(int call);

    size_t connections() const { return conns_.size(); }
    std::vector<ClientInfo> clients() const;
    std::vector<DocumentEntry> documents() { return host_.documents(); }
    const std::string& key() const { return key_; }
    Json connectionInfo(int port, long long pid) const;
    bool canUndoAgent(const std::string& document) const;
    Result<Json> undoAgent(const std::string& document);

    static std::string newKey();

private:
    struct Task {
        std::string id, title, document;
        std::optional<uint64_t> lastRevision;
        size_t depth = 0;
        bool open = true;
    };
    struct Conn {
        bool hello = false;
        ClientInfo info;
        std::deque<Json> queue;
        bool busy = false;
        std::optional<Task> task;
        std::set<std::string> denied;
        std::map<std::string, Json> baseline;
        bool bounded = false;
        std::deque<std::pair<std::string, Json>> answers;
    };
    struct Doc {
        uint64_t generation = 0;
        uint64_t revision = 0;
        Json features;
        std::vector<agent::JournalEntry> journal;
        uint64_t seq = 0;
        std::optional<Task> lastTask;
        std::vector<Json> automatic;
    };
    struct LongCall {
        int id = 0;
        SessionPtr mirror;
        uint64_t revision = 0;
        std::mutex mu;
        std::condition_variable cv;
        bool done = false, released = false, ended = false;
        Json answer;
        std::exception_ptr error;
        WorkerThread thread;
        ~LongCall();
        bool waitDone(int ms);
        bool stopping();
    };
    struct SaveCall {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
        Status status = okStatus();
        bool waitDone(int ms);
    };
    struct BatchRun {
        SessionPtr copy;
        Json calls;
        size_t next = 0;
        Json results = Json::array();
        bool dryRun = false;
        std::string method;
        Json journalParams;
        uint64_t revision = 0;
        Json before, document, placements;
        int restarts = 0;
        std::shared_ptr<LongCall> step;
    };
    struct Waiting {
        int connection = 0;
        ClientInfo info;
        bool bounded = false;
        std::set<std::string> granted;
        Json request;
        std::string document;
        uint64_t generation = 0;
        Json answer;
        std::string kind;
        std::string job;
        Json before;
        Json placements;
        size_t automatic = 0;
        std::shared_ptr<BatchRun> run;
        std::shared_ptr<LongCall> call;
        std::shared_ptr<SaveCall> save;
        uint64_t revBefore = 0;
        size_t depthBefore = 0;
        int restarts = 0;
    };
    struct Job {
        std::string state = "running";
        Json answer;
        std::string owner;
        std::vector<std::pair<int, Json>> waiters;
        Json request;
        std::string path, client;
        bool direct = false;
        std::string exportId;
        std::string document;
        uint64_t seq = 0;
    };
    struct ExportWatch {
        std::string job, document, exportId;
        uint64_t generation = 0;
    };

    struct Owner {
        std::string client;
        uint64_t generation = 0;
    };

    static Waiting waitingFor(int connection, const Json& request, const std::string& document, uint64_t generation, const std::string& kind,
                              const std::string& job);
    std::vector<Outgoing> process(int connection, Conn& c, const Json& request, const std::string& job = {},
                                  const std::set<std::string>& granted = {});
    std::optional<std::vector<Outgoing>> checkAccess(int connection, Conn& c, const Json& request, const std::vector<std::string>& paths,
                                                     const std::string& document, uint64_t generation, uint64_t revision, const std::string& job,
                                                     const std::set<std::string>& granted);
    void deferred(const Conn& c, const Json& request);
    std::vector<Outgoing> jobDone(const std::string& name, const Json& answer);
    Conn& connOf(const Waiting& w, Conn& standIn);
    std::vector<Outgoing> pollExports();
    Json openRequest(Conn& c, const std::string& method, const Json& params, uint64_t revision);
    Json documentRequest(Conn& c, const DocumentEntry& d, const Json& params);
    Json documentInfo(const Conn& c, const DocumentEntry& d) const;
    Json startSave(Conn& c, const DocumentEntry& d, const std::string& method, const Json& params, Waiting* wait);
    Json saveAnswer(Conn& c, const DocumentEntry& d, Waiting& w);
    static std::string agentStepName(const Conn& c, const DocumentEntry& d);
    bool own(const Conn& c, const DocumentEntry& d) const;
    std::vector<Outgoing> drain(int connection);
    std::vector<Outgoing> finish(int connection, const Json& id, Json answer, const std::string& job, const Json& request = Json());
    Json windowNews(const std::string& document);
    std::vector<Outgoing> windowEvents();

    Json bounded(int connection, const Json& request, Json answer);
    std::vector<Outgoing> changed(const std::string& by);
    std::optional<DocumentEntry> documentOf(const Json& request, Error& error);
    Json withSelection(Json answer, const std::string& document);
    Json agentCall(Conn& c, const DocumentEntry& d, const std::string& method, const Json& params, Waiting* wait);
    Json catalogCall(Conn& c, const DocumentEntry& d, const std::string& method, const Json& params, const Json& request);
    Json startBatch(Conn& c, const DocumentEntry& d, const std::string& method, const Json& calls, bool dryRun, const Json& journalParams,
                    Waiting* wait);
    Json stepBatch(Conn& c, const DocumentEntry& d, Waiting& w);
    void journal(Conn& c, const DocumentEntry& d, const std::string& method, const Json& params, const Json& answer);
    std::optional<Json> callOptions(const Json& request, Session& s, api_catalog::CallOptions& options);
    std::shared_ptr<LongCall> startWork(SessionPtr session, uint64_t revision,
                                        std::function<Json(Session&, LongCall&)> work, int delayMs);
    std::shared_ptr<LongCall> startLong(Session& s, const std::string& method, const Json& params, const Json& request,
                                        const api_catalog::CallOptions& options);
    std::shared_ptr<LongCall> startQuery(Session& s, const Waiting& w);
    void drop(Waiting& w);
    Json endLong(Conn& c, const DocumentEntry& d, Waiting& w);
    void retire(const std::shared_ptr<LongCall>& call);
    void reap(bool all);
    std::vector<Outgoing> stopWaiting(Waiting w, const Json& answer);
    bool longOn(const std::string& document) const;
    std::vector<Outgoing> answerCall(int connection, Conn& c, const DocumentEntry& d, Waiting wait, Json answer, bool changing,
                                     uint64_t revBefore, const Json& request, const std::string& job);
    void afterChange(Conn& c, const DocumentEntry& d, uint64_t revBefore, size_t depthBefore);
    bool idle(const DocumentEntry& d);

    std::unique_ptr<Host> own_;
    Host& host_;
    std::string key_;
    std::map<int, Conn> conns_;
    std::map<std::string, Doc> docs_;
    std::vector<Waiting> waiting_;
    std::map<int, Waiting> asking_;
    std::map<std::string, Job> jobs_;
    std::deque<std::string> finished_;
    std::vector<ExportWatch> exports_;
    std::map<std::string, Owner> owners_;
    int counter_ = 0, tickets_ = 0, jobCounter_ = 0, taskCounter_ = 0, answerCounter_ = 0;
    uint64_t jobSeq_ = 0;
    bool inCall_ = false;
    int blockLimitMs_ = -1, callDelayMs_ = 0, callCounter_ = 0;
    std::vector<std::shared_ptr<LongCall>> retired_;
    const std::vector<Waiting>* pollPending_ = nullptr;
    const std::vector<Waiting>* pollKeep_ = nullptr;
};

}
