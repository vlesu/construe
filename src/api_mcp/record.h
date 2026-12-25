// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_mcp/recording.h"
#include "base_json/json.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::api_mcp {

using Json = construe::Json;

class Recorder {
public:
    void start(std::string file, std::string title, std::string build, std::string work, std::string client = "mcp");
    void stop();
    bool active() const { return active_; }
    const std::string& file() const { return file_; }
    size_t calls() const { return count_; }
    void fromClient(const Json& message, size_t programs);
    void toClient(const std::string& line);
    Json recording() const;
    const std::string& writeError() const { return writeError_; }

private:
    Json normalized(const Json& value) const;
    Json variables(const Json& value, const std::string& key);
    std::string withVariables(const std::string& s);
    void learn(int n, const Json& value, const std::string& path);
    void write();

    bool active_ = false;
    std::string file_, title_, build_, work_, client_ = "mcp";
    std::optional<size_t> programs_;
    Json calls_ = Json::array();
    std::map<std::string, size_t> pending_;
    std::map<std::string, std::string> known_;
    std::set<std::string> clientValues_;
    std::vector<long long> pids_;
    std::map<long long, int> revisions_;
    size_t count_ = 0;
    std::string writeError_;
};

class ReplayCore {
public:
    ReplayCore(Json recording, std::string work);
    using Step = Replayer::Step;
    Step next(int64_t nowMs);
    void fromBridge(const std::string& line, int64_t nowMs);
    void decided(bool ok, const std::string& detail, int64_t nowMs);
    bool done() const { return done_; }
    bool passed() const { return done_ && !divergence_; }
    const std::optional<Divergence>& divergence() const { return divergence_; }
    int calls() const { return replayed_; }
    std::string report() const;

private:
    struct Flight {
        size_t entry = 0;
        size_t before = 0;
        int polls = 0;
        std::string job;
        bool poll = false;
        int64_t since = 0;
    };
    struct Poll {
        Flight flight;
    };
    std::optional<Json> resolve(const Json& value, std::string& missing) const;
    std::optional<Json> lookup(const std::string& ref) const;
    void answered(Flight f, const Json& result, int64_t nowMs);
    void fail(size_t entry, std::string path, std::string expected, std::string actual);
    std::string send(const std::string& tool, const Json& args, Flight f, int64_t nowMs);

    Json recording_;
    Json calls_;
    std::string work_;
    size_t pos_ = 0;
    bool initSent_ = false, initDone_ = false, done_ = false, deciding_ = false;
    int nextId_ = 0, initId_ = 0, replayed_ = 0;
    int64_t initSince_ = 0;
    std::string awaitedDecision_;
    int64_t decisionSince_ = 0;
    size_t decisionEntry_ = 0;
    std::map<int, Flight> flights_;
    std::vector<Poll> polls_;
    std::map<int, Json> actual_;
    std::map<int, Json> firstText_;
    std::set<int> early_;
    std::vector<long long> pids_;
    std::optional<Divergence> divergence_;
};

}

namespace construe::api {
namespace mcp = ::construe::api_mcp;
}
