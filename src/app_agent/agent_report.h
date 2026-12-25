// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/app_agent_export.h"

#include "app_service/problem_report.h"
#include "base_json/json.h"

#include <QByteArray>
#include <QString>

#include <functional>
#include <vector>

class QNetworkAccessManager;

namespace construe::app {

inline constexpr const char* AGENT_RECORDING_NAME = "session.construe-mcp.json";

CONSTRUE_APP_AGENT_API Json reportFileJson(const ReportFile& f, const char* part);

struct AgentReportRequest {
    Json id;
    QString description, kind = "problem", email, client, marker;
    bool attachDocument = true;
    bool decline = false;
    bool program = false;
    QByteArray recording;
    std::vector<ReportFile> screenshots, attachments;
};
CONSTRUE_APP_AGENT_API AgentReportRequest agentReportRequest(const Json& j);

CONSTRUE_APP_AGENT_API Json agentReportOffers(const QString& dataDir);

CONSTRUE_APP_AGENT_API ProblemReport agentProblemReport(const AgentReportRequest& r, const QString& dataDir, const QString& email);

CONSTRUE_APP_AGENT_API void sendAgentReport(QNetworkAccessManager& net, app_widgets::AppSettings& settings, const QString& dataDir, bool testMode, const AgentReportRequest& r,
                     std::function<void(const Json& answer, bool sent)> done);

}
