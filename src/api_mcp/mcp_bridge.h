// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_mcp/api_mcp_export.h"
#include "base_json/json.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace construe::api_mcp {

inline constexpr const char* PROTOCOL_VERSION = "2025-06-18";
inline constexpr std::int64_t CALL_WAIT_MS = 20000;
inline constexpr std::int64_t START_WAIT_MS = 60000;
inline constexpr std::int64_t FINISH_WAIT_MS = 30000;
inline constexpr std::size_t MESSAGE_LIMIT = 1000000;
inline constexpr std::int64_t PROBE_MS = 2000;

struct Program {
    long long pid = 0;
    int port = 0;
    std::string key;
    bool answered = true;
};

struct Out {
    enum class Kind { Client, Server, Connect, Start, WaitExit, Report };
    Kind kind = Kind::Client;
    std::string line;
    long long pid = 0;
    int port = 0;
};

CONSTRUE_API_MCP_API Json tools();

class CONSTRUE_API_MCP_API Bridge {
public:
    Bridge(std::string clientId, std::string version, std::string session = {});
    Bridge(Bridge&& other) noexcept;
    Bridge& operator=(Bridge&& other) noexcept;
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;
    ~Bridge();

    void setPrograms(std::vector<Program> programs);
    std::vector<Out> fromClient(const std::string& line, std::int64_t nowMs);
    std::vector<Out> fromServer(long long pid, const std::string& line, std::int64_t nowMs);
    std::vector<Out> connected(long long pid, bool ok, const std::string& error, std::int64_t nowMs);
    std::vector<Out> disconnected(long long pid, std::int64_t nowMs);
    std::vector<Out> tick(std::int64_t nowMs);
    std::vector<Out> startFinished(bool ok, const std::string& error, std::int64_t nowMs, const Json& reportOffer = Json());
    std::vector<Out> exited(long long pid, bool ok, std::int64_t nowMs);
    void setReportOffers(const Json& offers);
    std::vector<Out> reportFinished(const Json& id, const Json& answer, bool sent, std::int64_t nowMs);
    std::string clientName() const;
    std::string session() const;
    void startRecording(const std::string& file, const std::string& title, const std::string& work);
    void stopRecording();
    Json recording() const;
    Json reportRecording() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
