// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_analysis/api_analysis_export.h"

#include "api/session_types.h"
#include "base_geom/math.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_analysis {

using namespace construe::api;

class CONSTRUE_API_ANALYSIS_API Analysis {
public:
    explicit Analysis(Session& s);

    Result<std::string> addStudy(const std::string& element, const Json& def);
    Status updateStudy(const std::string& id, const Json& patch);
    Status removeStudy(const std::string& id);
    Result<Json> studyContacts(const std::string& id);
    Result<Json> meshStudy(const std::string& id);
    Status runStudy(const std::string& id);
    Status cancelStudy(const std::string& id);
    Result<Json> studyState(const std::string& id);
    Result<Json> studyResult(const std::string& id);
    Result<Json> studyField(const std::string& id, const std::string& quantity);
    Result<Json> studyProbe(const std::string& id, const Point3& point);
    Result<Json> studySection(const std::string& id, const Json& plane, const std::string& quantity);
    Status studyConvergence(const std::string& id, const std::vector<Point3>& probes = {});
    Result<std::string> studyReportCsv(const std::string& id);
    Result<std::string> studyNodesCsv(const std::string& id);
    Result<Json> computeStiffness(const std::string& element = "");
    bool waitStudies(int ms);
    void setSolverLimitsForTest(int directMaxDof, int maxIterations);

private:
    Session* s_;
};

CONSTRUE_API_ANALYSIS_API Analysis of(Session& s);

}
