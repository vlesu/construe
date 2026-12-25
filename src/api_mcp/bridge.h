// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_mcp/mcp_bridge.h"
#include "api_mcp/record.h"
#include "base_json/json.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::api_mcp {

class BridgeCore {
public:
    BridgeCore(std::string clientId, std::string version, std::string session = {});

    void setPrograms(std::vector<Program> programs);
    std::vector<Out> fromClient(const std::string& line, int64_t nowMs);
    std::vector<Out> fromServer(long long pid, const std::string& line, int64_t nowMs);
    std::vector<Out> connected(long long pid, bool ok, const std::string& error, int64_t nowMs);
    std::vector<Out> disconnected(long long pid, int64_t nowMs);
    std::vector<Out> tick(int64_t nowMs);
    std::vector<Out> startFinished(bool ok, const std::string& error, int64_t nowMs, const Json& reportOffer = Json());
    std::vector<Out> exited(long long pid, bool ok, int64_t nowMs);
    void setReportOffers(Json offers);
    std::vector<Out> reportFinished(const Json& id, const Json& answer, bool sent, int64_t nowMs);
    const std::string& clientName() const { return clientName_; }
    const std::string& session() const { return session_; }
    void startRecording(const std::string& file, const std::string& title, const std::string& work);
    void stopRecording();
    const Recorder& recorder() const { return recorder_; }
    const Recorder& reportRecorder() const { return reportRecorder_; }

private:
    struct Pending {
        Json mcpId;
        std::string tool;
        int64_t started = 0;
        std::string job;
        std::string name;
        std::string jobQuery;
        long long pid = 0;
        std::string group;
    };
    struct Conn {
        enum class State { Connecting, Greeting, Ready } state = State::Connecting;
        int port = 0;
        std::deque<std::pair<int, Json>> queue;
    };
    struct Gather {
        Json mcpId;
        size_t left = 0;
        Json instances = Json::array();
        Json started;
        int64_t since = 0;
        std::vector<long long> pids;
    };
    struct Waiter {
        Json mcpId;
        int64_t since = 0;
    };

    std::vector<Out> onClient(const std::string& line, int64_t nowMs);
    std::vector<Out> onServer(long long pid, const std::string& line, int64_t nowMs);
    std::vector<Out> onConnected(long long pid, bool ok, const std::string& error, int64_t nowMs);
    std::vector<Out> onDisconnected(long long pid, int64_t nowMs);
    std::vector<Out> onTick(int64_t nowMs);
    std::vector<Out> onStartFinished(bool ok, const std::string& error, int64_t nowMs, const Json& reportOffer);
    std::vector<Out> onExited(long long pid, bool ok, int64_t nowMs);
    std::vector<Out> seen(std::vector<Out> out);
    std::vector<Out> record(const Json& id, const Json& args);
    std::vector<Out> report(const Json& id, const Json& args, int64_t nowMs);
    Out reportOut(const Json& id, const Json& files);
    std::vector<Out> reportAnswer(const Json& id, const Json& answer, bool sent);
    std::string withOffer(const std::string& line);
    void restartReportRecording();
    std::vector<Out> call(const Json& id, const std::string& tool, const Json& args, int64_t nowMs);
    std::vector<Out> send(long long pid, const Json& mcpId, const std::string& tool, const std::string& method, const Json& params,
                          const std::optional<std::string>& document, const Json& extra, int64_t nowMs, const std::string& group = {});
    std::vector<Out> answerServer(long long pid, const Json& line, int64_t nowMs);
    std::vector<Out> documents(const Json& mcpId, const Json& started, int64_t nowMs);
    std::vector<Out> finish(const Json& mcpId, const Json& args, int64_t nowMs);
    std::vector<Out> job(const Json& id, const Json& args, int64_t nowMs);
    Out jobAnswer(const Json& mcpId, const std::string& name) const;
    Out gathered(const std::string& group);
    std::optional<long long> programOf(const Json& args, std::string& failure) const;
    Out reply(const Json& id, const Json& result) const;
    Out error(const Json& id, int code, const std::string& message) const;
    Out toolResult(const Json& id, const Json& content, bool isError) const;
    Out toolText(const Json& id, const Json& value, bool isError) const;
    Out imageResult(const Json& id, const Json& line) const;
    Out tooLarge(const Json& id, size_t chars) const;
    std::optional<long long> programFor(const std::string& document, std::string& local, std::string& failure) const;

    std::string clientId_, version_, clientName_ = "mcp", session_, tag_;
    std::vector<Program> programs_;
    std::vector<Program> silent_;
    std::map<long long, Conn> conns_;
    std::map<int, Pending> pending_;
    std::map<std::string, Gather> gathers_;
    std::map<std::string, Json> jobs_;
    std::map<std::string, std::string> jobTools_;
    std::map<std::string, std::vector<Waiter>> jobWaiters_;
    std::map<std::string, std::string> jobStates_;
    std::map<std::string, long long> jobPid_;
    std::map<std::string, long long> docPid_;
    std::map<std::string, long long> answers_;
    std::vector<Json> starting_;
    std::map<long long, Json> finishing_;
    int next_ = 0, jobCounter_ = 0, groupCounter_ = 0;
    Recorder recorder_;
    std::string recordFile_;
    Recorder reportRecorder_;
    Json offers_ = Json::array();
    std::vector<std::string> hangsOffered_;
    struct ReportCall {
        Json request;
        int64_t since = 0;
        std::string job;
    };
    std::map<std::string, ReportCall> reports_;
};

}

namespace construe::api {
namespace mcp = ::construe::api_mcp;
}
