// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_solutions/api_solutions_export.h"
#include "api_solutions/solution_types.h"

#include "base_error/error.h"
#include "base_json/json.h"
#include "solutions/solutions.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_solutions {

using namespace construe::api;

class CONSTRUE_API_SOLUTIONS_API Solutions {
public:
    explicit Solutions(Session& s);

    Result<SolutionPlan> solutionPlan(const std::string& source, const Json& inputs, const Json& choices,
                                      bool withOptions = true, bool lazy = false) const;
    Result<Json> solutionChoicesAfter(const std::string& source, const Json& choices, const std::string& changed) const;
    Result<SolutionPlan> solutionDraftPlan(const Json& definition, const Json& inputs, const Json& choices,
                                           const std::map<std::string, solutions::DataTable>& tables = {}) const;
    Result<std::string> saveSolution(const std::string& parent, const std::string& folder, const Json& definition,
                                     const std::map<std::string, std::string>& files = {}, bool replace = false);
    Result<SolutionRecordingOf> solutionRecording(const std::string& packageId) const;
    Result<std::string> applySolution(const std::string& packageId, const Json& inputs, const Json& choices,
                                      const std::string& cut = {});
    Result<std::vector<std::string>> applySolutionAxes(const std::string& packageId, const Json& inputs,
                                                       const std::vector<std::string>& axes, const Json& choices,
                                                       const std::string& cut = {}, bool withPoints = false,
                                                       const Json& points = Json());
    Result<std::vector<Json>> solutionPositions(const std::string& source, const Json& inputs,
                                                const Json& points = Json()) const;
    Status setConnectionEditing(const std::optional<std::string>& featureId);
    std::optional<std::string> connectionEditing() const;
    Status updateSolution(const std::string& featureId, const Json& inputs = Json(), const Json& choices = Json(),
                          const std::optional<std::string>& cut = std::nullopt);
    Result<std::vector<std::string>> updateSolutionAxes(const std::string& featureId, const Json& inputs = Json(),
                                                        const std::vector<std::string>& axes = {},
                                                        const Json& choices = Json(),
                                                        const std::optional<std::string>& cut = std::nullopt,
                                                        const Json& points = Json());
    std::optional<Json> connectionReport(const std::string& featureId) const;

private:
    Session* s_;
};

CONSTRUE_API_SOLUTIONS_API Solutions of(Session& s);
CONSTRUE_API_SOLUTIONS_API const Solutions of(const Session& s);

}
