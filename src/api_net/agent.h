// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_mcp/answers.h"
#include "api_net/queries.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::api::net::agent {

using Json = construe::Json;

using api_net::absolutePath;
using api_net::errorHint;
using api_net::find;
using api_net::metrics;
using api_net::nowMs;
using api_net::requests;
using api_net::setInterfaceWords;

inline constexpr size_t JOURNAL_DEPTH = 1000;
inline constexpr size_t LIST_LIMIT = api_mcp::LIST_LIMIT;
inline constexpr size_t JOURNAL_LIMIT = LIST_LIMIT;
inline constexpr size_t RESPONSE_LIMIT = api_mcp::RESPONSE_LIMIT;
inline constexpr size_t FIND_LIMIT = LIST_LIMIT;
inline constexpr size_t FIND_LIBRARY = 5;
inline constexpr const char* FIND_LIBRARY_FALLBACK_LANGUAGE = "en";
inline constexpr const char* FIND_NOTHING_HINT =
    "Nothing found by these words. The command areas: construe_describe without a name; the sections of the library of standard parts: "
    "library.librarySections; the parts by a designation or a standard: library.libraryFind; the guide: construe_help.";
inline constexpr double EXPECT_TOL = 1e-3;
inline constexpr double GEOMETRY_TOL = 1e-6;
inline constexpr double PICK_TOL = 0.5;
inline constexpr double TESS_CHORD = 0.05;
inline constexpr double TESS_ANGLE = 0.25;
inline constexpr int SCRIPT_VERSION = 1;
inline constexpr double HOLE_CLOSED_TOL = 0.05;
inline constexpr double PLACEMENT_TOL = 1e-6;

Result<Json> describe(const Json& params);
Result<Json> tree(Session& s, const Json& params);
Result<Json> topology(Session& s, const Json& params);
Result<Json> pick(Session& s, const Json& params);
std::optional<Error> checkExpect(const Json& expect, const Json& metrics, const Json& report = Json());
Json placementsBefore(Session& s);
Json regenReport(Session& s, const Json& before, const Json& placements);
Json changes(const Json& before, const Json& after);
std::vector<std::string> changedFeatures(const Json& before, const Json& after);

struct JournalEntry {
    uint64_t seq = 0;
    int64_t time = 0;
    std::string session, client, method;
    Json params;
    bool ok = true;
    Json error;
    uint64_t revision = 0;
    std::string task;
    Json toJson() const;
};
Json scriptOf(const std::vector<JournalEntry>& journal, uint64_t since = 0);
Result<Json> scriptCalls(const Json& script);
bool isCommand(const std::string& method);
const std::vector<std::pair<std::string, std::string>>& documentEntries();
const std::vector<std::pair<std::string, std::string>>& wholeEntries();
Json libraryPointer(const Json& libraryFindAnswer);
Json unknownCommandAdvice(const std::string& name);
Json paged(Json out, const char* key, const Json& list, size_t offset, size_t limit = LIST_LIMIT);
const std::vector<std::string>& windowSettingEntries();
const std::vector<std::string>& exportEntries();

}
