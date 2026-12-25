// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/agent_report.h"
#include "app_agent/program_hooks.h"

#include "app_service/startup.h"
#include "app_widgets/session_log_api.h"
#include "base_util/base64.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrl>

#include <optional>

namespace construe::app {

namespace {

using Json = construe::Json;

QByteArray readAll(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

std::string str(const QString& s) { return s.toStdString(); }

Json failure(const std::string& code, Json params, const std::string& message = {}) {
    Json e = {{"code", code}, {"params", std::move(params)}};
    if (!message.empty()) e["message"] = message;
    return Json{{"error", e}};
}

const char* NO_TRUST_MESSAGE =
    "This computer has no trust token of the problem reports yet. Ask the person to send one problem report from "
    "construe: Help > Report a problem (with the characters of the picture), or to enter a token issued by the report "
    "server in Settings > Agents or with the key --report-trust; then call construe_report again.";

std::optional<CrashMarker> failureOf(const AgentReportRequest& r, const QString& dataDir) {
    if (dataDir.isEmpty()) return std::nullopt;
    const auto all = readCrashMarkers(dataDir);
    if (!r.marker.isEmpty()) {
        const QString want = QFileInfo(QDir::fromNativeSeparators(r.marker)).absoluteFilePath();
        for (const auto& m : all)
            if (QFileInfo(m.file).absoluteFilePath() == want) return m;
    }
    if (r.kind == "crash" && r.marker.isEmpty())
        for (const auto& m : all)
            if (m.kind == "crash") return m;
    return std::nullopt;
}

QString started(const CrashMarker& m) { return m.started.isEmpty() ? QString("unknown") : m.started; }

QString commandText(const FailureAgent& a) {
    QString t = a.command.isEmpty() ? QString("a request") : a.command;
    if (!a.package.isEmpty()) t += " (" + a.package.join(", ") + ")";
    return t;
}

QString failureDraft(const CrashMarker& m) {
    if (const auto a = failureAgent(m)) {
        const QString what = m.kind == "hang" ? QString("construe stopped answering: the interface thread was busy longer than %1 s").arg(app_service::hangLimitMs() / 1000)
                                              : QString("construe crashed");
        return QString("%1 during the command %2 of the agent %3 (process %4, started %5). The failure marker%6, the log and the action "
                       "trace are attached.")
            .arg(what, commandText(*a), a->client.isEmpty() ? QString("without a name") : a->client)
            .arg(m.pid)
            .arg(started(m))
            .arg(m.dump ? QString(", the dump") : QString());
    }
    if (m.kind == "startup")
        return QString("construe did not start (process %1, keys: %2): %3. The failure marker%4 is attached.")
            .arg(m.pid)
            .arg(m.args.isEmpty() ? QString("none") : m.args.join(' '))
            .arg(m.text.isEmpty() ? QString("no error text") : m.text)
            .arg(m.dump ? QString(" and its dump") : QString());
    if (m.kind == "hang")
        return QString("construe stopped answering: the interface thread was busy longer than %1 s (process %2, started %3). The "
                       "failure marker%4, the log and the action trace are attached.")
            .arg(app_service::hangLimitMs() / 1000)
            .arg(m.pid)
            .arg(started(m))
            .arg(m.dump ? QString(", the dump of the threads") : QString());
    return QString("construe crashed (process %1, started %2). The log and the action trace of the crashed session%3 are attached.")
        .arg(m.pid)
        .arg(started(m))
        .arg(m.dump ? QString(", the dump") : QString());
}

}

Json reportFileJson(const ReportFile& f, const char* part) {
    return Json{{"name", str(f.name)}, {"part", part}, {"data", base64Encode(std::string_view(f.data.constData(), size_t(f.data.size())))}};
}

AgentReportRequest agentReportRequest(const Json& j) {
    AgentReportRequest r;
    auto text = [&](const char* key) { return j.value(key, Json()).is_string() ? QString::fromStdString(j[key].get<std::string>()) : QString(); };
    r.id = j.value("id", Json());
    r.description = text("description");
    if (const QString k = text("kind"); !k.isEmpty()) r.kind = k;
    r.email = text("email");
    r.client = text("client");
    r.marker = text("marker");
    r.attachDocument = j.value("attachDocument", true) == true;
    r.decline = j.value("decline", false) == true;
    if (j.contains("recording") && j["recording"].is_string()) r.recording = QByteArray::fromStdString(j["recording"].get<std::string>());
    if (j.contains("files") && j["files"].is_array()) {
        r.program = true;
        for (const auto& f : j["files"]) {
            if (!f.is_object() || !f.value("name", Json()).is_string() || !f.value("data", Json()).is_string()) continue;
            const auto data = base64Decode(f["data"].get<std::string>());
            if (!data) continue;
            ReportFile rf{QString::fromStdString(f["name"].get<std::string>()), QByteArray::fromStdString(*data)};
            (f.value("part", std::string()) == "screenshots" ? r.screenshots : r.attachments).push_back(std::move(rf));
        }
    }
    return r;
}

Json agentReportOffers(const QString& dataDir) {
    Json out = Json::array();
    for (const auto& m : readCrashMarkers(dataDir)) {
        Json offer = {{"kind", str(m.kind)},
                      {"marker", str(QDir::toNativeSeparators(m.file))},
                      {"pid", m.pid},
                      {"draft", {{"kind", str(m.kind)}, {"description", str(failureDraft(m))}}}};
        if (const auto a = failureAgent(m)) {
            Json agent = {{"client", str(a->client)}, {"command", str(a->command)}};
            if (!a->package.isEmpty()) {
                Json package = Json::array();
                for (const auto& p : a->package) package.push_back(str(p));
                agent["package"] = package;
            }
            if (!a->clientId.isEmpty()) agent["clientId"] = str(a->clientId);
            if (!a->bridgeSession.isEmpty()) agent["bridgeSession"] = str(a->bridgeSession);
            offer["agent"] = agent;
        }
        out.push_back(offer);
    }
    return out;
}

ProblemReport agentProblemReport(const AgentReportRequest& r, const QString& dataDir, const QString& email) {
    ProblemReport p;
    const auto marker = failureOf(r, dataDir);
    const bool crash = r.kind == "crash" ? !marker || marker->kind == "crash" : marker && marker->kind == "crash";
    p.description = r.description.trimmed();
    if (p.description.isEmpty() && marker) p.description = failureDraft(*marker);
    p.email = email.trimmed();
    p.version = reportVersion();
    p.os = reportOs();
    p.kind = "agent";
    QStringList names;
    auto attach = [&](const QString& name, const QByteArray& data) {
        if (int(p.attachments.size()) >= REPORT_MAX_FILES) return;
        const QString n = uniqueName(name, names);
        names << n;
        p.attachments.push_back({n, data});
    };
    Json about = {{"client", str(r.client)}, {"kind", str(crash ? QString("crash") : marker ? marker->kind : r.kind)}};
    if (!r.marker.isEmpty()) about["marker"] = str(r.marker);
    attach("agent.json", QByteArray::fromStdString(about.dump(2)) + "\n");
    if (!r.recording.isEmpty()) attach(AGENT_RECORDING_NAME, r.recording);
    if (crash) {
        const QString markerFile = marker ? marker->file : crashMarkerPath(dataDir);
        if (QFileInfo::exists(markerFile)) attach("crash.json", readAll(markerFile));
        if (QFileInfo::exists(previousLogPath(dataDir))) attach("construe.log", readAll(previousLogPath(dataDir)));
        if (QFileInfo::exists(previousActionsLogPath(dataDir))) attach("actions.log", readAll(previousActionsLogPath(dataDir)));
        if (marker && marker->dump) attach("crash.dmp", readAll(marker->dumpFile));
        if (r.attachDocument && marker) {
            if (const auto rc = findRecoveryCopy(dataDir.toStdString(), marker->pid)) {
                const QString copy = QString::fromStdString(rc->file);
                const QString original = rc->original.empty() ? QString() : QFileInfo(QString::fromStdString(rc->original)).absoluteFilePath();
                const int room = REPORT_MAX_FILES - int(p.attachments.size());
                for (const auto& f : reportDocumentFiles("document.construe", readAll(copy), original, room)) attach(f.name, f.data);
            }
        }
    } else if (marker) {
        if (QFileInfo::exists(marker->file)) attach("failure.json", readAll(marker->file));
        if (marker->dump) attach(QFileInfo(marker->dumpFile).fileName(), readAll(marker->dumpFile));
        if (r.program) {
            for (const auto& f : r.attachments) attach(f.name, f.data);
            p.screenshots = r.screenshots;
        } else {
            if (QFileInfo::exists(previousLogPath(dataDir))) attach("construe.log", readAll(previousLogPath(dataDir)));
            if (QFileInfo::exists(previousActionsLogPath(dataDir))) attach("actions.log", readAll(previousActionsLogPath(dataDir)));
        }
    } else if (r.program) {
        for (const auto& f : r.attachments) attach(f.name, f.data);
        p.screenshots = r.screenshots;
    } else if (!dataDir.isEmpty() && QFileInfo::exists(logPath(dataDir))) {
        attach("construe.log", readAll(logPath(dataDir)));
    }
    return p;
}

void sendAgentReport(QNetworkAccessManager& net, app_widgets::AppSettings& settings, const QString& dataDir, bool testMode, const AgentReportRequest& r,
                     std::function<void(const Json& answer, bool sent)> done) {
    const std::optional<CrashMarker> marker = failureOf(r, dataDir);
    if (r.decline) {
        if (marker) clearCrashMarker(*marker);
        Json declined = {{"declined", true}, {"marker", str(r.marker)}};
        if (!r.description.trimmed().isEmpty()) declined["reason"] = str(r.description.trimmed());
        logSession(LogLevel::Info, "the agent declined the report of " + r.marker + (r.description.trimmed().isEmpty() ? QString() : ": " + r.description.trimmed()));
        done(Json{{"result", declined}}, false);
        return;
    }
    const ReportTrust trust = loadReportTrust(settings);
    if (!trustValid(trust, QDateTime::currentDateTimeUtc())) {
        done(failure("MCP_REPORT_NO_TRUST", Json::object(), NO_TRUST_MESSAGE), false);
        return;
    }
    QString email = settings.value("report/email").toString().trimmed();
    if (email.isEmpty()) email = r.email.trimmed();
    if (!validEmail(email)) {
        done(failure("API_INVALID_PARAMS",
                     {{"detail", email.isEmpty() ? "no e-mail for the answer of the developers: give email" : "email is not a valid e-mail address"},
                      {"path", "/email"}}),
             false);
        return;
    }
    if (testMode && qEnvironmentVariableIsEmpty(REPORT_URL_ENV)) {
        done(failure("MCP_REPORT_OFFLINE", {{"detail", "test mode without CONSTRUE_REPORT_URL: nothing is sent"}}), false);
        return;
    }
    const ProblemReport report = agentProblemReport(r, dataDir, email);
    const QByteArray boundary = newBoundary();
    const QByteArray body = reportBody(report, boundary);
    if (body.size() > REPORT_MAX_BYTES) {
        done(failure("MCP_REPORT_TOO_LARGE", {{"size", body.size()}, {"limit", REPORT_MAX_BYTES}},
                     "the report is larger than the server takes: send it with attachDocument false"),
             false);
        return;
    }
    QNetworkRequest req{QUrl(reportUrl())};
    req.setHeader(QNetworkRequest::ContentTypeHeader, reportContentType(boundary));
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray("construe/") + reportVersion().toUtf8());
    req.setTransferTimeout(REPORT_TIMEOUT_MS);
    req.setRawHeader(INSTALLATION_HEADER, reportInstallation(settings).toLatin1());
    req.setRawHeader(TRUST_HEADER, trust.token.toLatin1());
    QNetworkReply* reply = net.post(req, body);
    Json names = Json::array(), shots = Json::array();
    for (const auto& f : report.attachments) names.push_back(str(f.name));
    for (const auto& f : report.screenshots) shots.push_back(str(f.name));
    QPointer<QObject> alive(settings.object());
    app_widgets::AppSettings* store = &settings;
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, alive, store, marker, names, shots, done] {
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString netError = code == 0 && reply->error() != QNetworkReply::NoError ? reply->errorString() : QString();
        const ReportReply rr = parseReportReply(code, reply->readAll(), netError);
        switch (rr.kind) {
            case ReportReply::Kind::Success:
                if (marker) {
                    writeAgentReportSent(*marker, rr.id);
                    clearCrashMarker(*marker);
                }
                done(Json{{"result", {{"id", str(rr.id)}, {"attachments", names}, {"screenshots", shots}}}}, true);
                return;
            case ReportReply::Kind::Refused: {
                if (trustRefused(rr)) {
                    if (alive) saveReportTrust(*store, {});
                    done(failure("MCP_REPORT_NO_TRUST", {{"error", str(rr.error)}}, NO_TRUST_MESSAGE), false);
                    return;
                }
                Json params = {{"error", str(rr.error)}, {"message", str(rr.message)}};
                if (!rr.field.isEmpty()) params["field"] = str(rr.field);
                if (!rr.file.isEmpty()) params["file"] = str(rr.file);
                if (rr.limit >= 0) params["limit"] = rr.limit;
                if (!rr.allowed.isEmpty()) {
                    Json a = Json::array();
                    for (const auto& x : rr.allowed) a.push_back(str(x));
                    params["allowed"] = a;
                }
                done(failure("MCP_REPORT_REFUSED", params, "the report server refused the report: " + str(rr.message)), false);
                return;
            }
            case ReportReply::Kind::Offline:
                done(failure("MCP_REPORT_OFFLINE", {{"detail", str(rr.detail)}}, "the report server is not reachable"), false);
                return;
        }
    });
}

}
