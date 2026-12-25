// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_mcp/api_mcp_export.h"
#include "base_json/json.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::api_mcp {

CONSTRUE_API_MCP_API int recordFormat();
inline constexpr const char* RECORD_SUFFIX = ".construe-mcp.json";
inline constexpr double REPLAY_TOL = 1e-3;
inline constexpr std::int64_t REPLAY_WAIT_MS = 180000;
inline constexpr int REPLAY_POLLS = 30;

CONSTRUE_API_MCP_API Json resultOf(const Json& toolResult);
CONSTRUE_API_MCP_API std::string pendingJob(const Json& text);
CONSTRUE_API_MCP_API Json unwrapJob(const Json& text);
CONSTRUE_API_MCP_API std::optional<std::string> recordingError(const Json& recording);
CONSTRUE_API_MCP_API std::string recordingText(const Json& recording);

struct Divergence {
    int call = 0;
    std::string tool, path, expected, actual;
};

CONSTRUE_API_MCP_API std::optional<Divergence> compareResults(const Json& recorded, const Json& actual,
                                                              const std::vector<std::string>& ignore = {},
                                                              const std::vector<std::string>& loose = {});
CONSTRUE_API_MCP_API std::optional<Divergence> compareExpectation(const Json& expect, const Json& actual);

class CONSTRUE_API_MCP_API Replayer {
public:
    struct Step {
        enum class Kind { Send, Decide, Wait, Done };
        Kind kind = Kind::Wait;
        std::string line;
        std::string path, decision;
    };
    Replayer(Json recording, std::string work);
    Replayer(Replayer&& other) noexcept;
    Replayer& operator=(Replayer&& other) noexcept;
    Replayer(const Replayer&) = delete;
    Replayer& operator=(const Replayer&) = delete;
    ~Replayer();

    Step next(std::int64_t nowMs);
    void fromBridge(const std::string& line, std::int64_t nowMs);
    void decided(bool ok, const std::string& detail, std::int64_t nowMs);
    bool done() const;
    bool passed() const;
    std::optional<Divergence> divergence() const;
    int calls() const;
    std::string report() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
