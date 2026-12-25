// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_settings_api.h"
#include "app_service/app_service_export.h"
#include "app_widgets/session_log_api.h"

#include <QByteArray>
#include <QDateTime>
#include <QImage>
#include <QString>
#include <QUrl>
#include <QStringList>

#include <optional>
#include <vector>

namespace construe::app {

inline constexpr const char* REPORT_URL = "https://construe.vlesu.com/api/v1/reports";
inline constexpr const char* REPORT_URL_ENV = "CONSTRUE_REPORT_URL";
inline constexpr qint64 REPORT_MAX_BYTES = 50LL * 1024 * 1024;
inline constexpr int REPORT_MAX_FILES = 20;
inline constexpr int REPORT_TIMEOUT_MS = 60000;
inline constexpr int REPORT_MAX_IMAGES = 5;
inline constexpr int REPORT_IMAGE_MAX_SIDE = 2560;
inline constexpr qint64 REPORT_IMAGE_MAX_BYTES = 1024LL * 1024;
inline constexpr qint64 REPORT_FILE_READ_MAX = 50LL * 1024 * 1024;
inline constexpr int REPORT_IMAGE_JPEG_QUALITY = 85;
inline constexpr const char* CAPTCHA_HEADER = "X-Construe-Captcha";
inline constexpr const char* CAPTCHA_ANSWER_HEADER = "X-Construe-Captcha-Answer";
inline constexpr int CAPTCHA_DEFAULT_TTL_SEC = 600;
inline constexpr const char* TRUST_HEADER = "X-Construe-Trust";
inline constexpr const char* INSTALLATION_HEADER = "X-Construe-Installation";
inline constexpr int TRUST_PERPETUAL_SEC = 999999999;

struct ReportFile {
    QString name;
    QByteArray data;
};

struct ProblemReport {
    QString description, email, version, os;
    QString kind = "manual";
    std::vector<ReportFile> screenshots, attachments;
};

CONSTRUE_APP_SERVICE_API QString reportUrl();
CONSTRUE_APP_SERVICE_API QString captchaUrl();
CONSTRUE_APP_SERVICE_API QString reportVersion();
CONSTRUE_APP_SERVICE_API QString reportOs();

enum class EmailIssue {
    None, Empty, Space, NoAt, ManyAt, NoName, BadChar, NameTooLong, NoDomain, DomainChar, NoDot, DotEdge, HyphenEdge,
    LabelTooLong, TooLong
};
struct EmailCheck {
    EmailIssue issue = EmailIssue::None;
    QChar ch;
};
CONSTRUE_APP_SERVICE_API EmailCheck checkEmail(const QString& email);
CONSTRUE_APP_SERVICE_API QString emailIssueText(const EmailCheck& c);
CONSTRUE_APP_SERVICE_API bool validEmail(const QString& email);
CONSTRUE_APP_SERVICE_API bool canSendReport(const QString& description, const QString& email);

struct ReportForm {
    QString description, email, captchaAnswer;
    bool captchaShown = false;
    bool sending = false;
};
struct CONSTRUE_APP_SERVICE_API ReportBlockers {
    QString description, email, captcha, sending;
    QStringList all() const;
    bool none() const { return all().isEmpty(); }
};
CONSTRUE_APP_SERVICE_API ReportBlockers reportBlockers(const ReportForm& f);
CONSTRUE_APP_SERVICE_API QString sendTooltip(const ReportBlockers& b);
enum class CaptchaInputIssue { None, Layout, BadChar };
CONSTRUE_APP_SERVICE_API CaptchaInputIssue captchaInputIssue(const QString& refused);
CONSTRUE_APP_SERVICE_API QString uniqueName(const QString& name, const QStringList& names);

struct ReportImage {
    QByteArray data;
    QString ext;
};
CONSTRUE_APP_SERVICE_API std::optional<ReportImage> reportImage(const QImage& image);
CONSTRUE_APP_SERVICE_API std::optional<ReportFile> reportImageFile(const QString& name, const QByteArray& data);

CONSTRUE_APP_SERVICE_API QStringList reportLocalFiles(const QList<QUrl>& urls);
CONSTRUE_APP_SERVICE_API bool reportImageExtension(const QString& name);
struct ReportFilesResult {
    std::vector<ReportFile> files;
    QStringList notImages, tooBig;
    bool overLimit = false;
};
CONSTRUE_APP_SERVICE_API ReportFilesResult reportFilesFromPaths(const QStringList& paths, int room);

CONSTRUE_APP_SERVICE_API std::vector<ReportFile> reportDocumentFiles(const QString& name, const QByteArray& text, const QString& path, int room);

CONSTRUE_APP_SERVICE_API QByteArray reportBody(const ProblemReport& r, const QByteArray& boundary);
CONSTRUE_APP_SERVICE_API QByteArray reportContentType(const QByteArray& boundary);
CONSTRUE_APP_SERVICE_API QByteArray newBoundary();

CONSTRUE_APP_SERVICE_API QByteArray reportJson(const ProblemReport& r, const QDateTime& created);
CONSTRUE_APP_SERVICE_API QByteArray reportZip(const ProblemReport& r, const QDateTime& created);
CONSTRUE_APP_SERVICE_API std::optional<std::vector<ReportFile>> readStoredZip(const QByteArray& zip);

struct ReportTrust {
    QString token;
    QDateTime expires;
};
CONSTRUE_APP_SERVICE_API bool trustValid(const ReportTrust& t, const QDateTime& now);
CONSTRUE_APP_SERVICE_API ReportTrust loadReportTrust(const app_widgets::AppSettings& s);
CONSTRUE_APP_SERVICE_API void saveReportTrust(app_widgets::AppSettings& s, const ReportTrust& t);
CONSTRUE_APP_SERVICE_API QString reportInstallation(app_widgets::AppSettings& s);
CONSTRUE_APP_SERVICE_API bool validInstallation(const QString& id);

CONSTRUE_APP_SERVICE_API QString trustTokenInstallation(const QString& token);
CONSTRUE_APP_SERVICE_API bool setReportTrustToken(app_widgets::AppSettings& s, const QString& token);

struct ReportReply {
    enum class Kind { Success, Refused, Offline } kind = Kind::Offline;
    QString id, error, message, detail;
    QString trust;
    int trustExpiresInSec = 0;
    QString field, file;
    QStringList allowed;
    qint64 limit = -1;
};
CONSTRUE_APP_SERVICE_API ReportReply parseReportReply(int httpStatus, const QByteArray& body, const QString& networkError = {});
CONSTRUE_APP_SERVICE_API ReportTrust trustOfReply(const ReportReply& r, const QDateTime& now);
CONSTRUE_APP_SERVICE_API bool trustRefused(const ReportReply& r);
CONSTRUE_APP_SERVICE_API QString reportErrorText(const ReportReply& r);

struct CaptchaReply {
    enum class Kind { Success, Refused, Offline } kind = Kind::Offline;
    QString token;
    QByteArray png;
    int expiresInSec = CAPTCHA_DEFAULT_TTL_SEC;
    ReportReply refusal;
};
CONSTRUE_APP_SERVICE_API CaptchaReply parseCaptchaReply(int httpStatus, const QByteArray& body, const QString& networkError = {});
CONSTRUE_APP_SERVICE_API QString captchaFailureText(const CaptchaReply& c);

struct CrashMarker {
    qint64 pid = 0;
    QString started;
    bool dump = false;
    QString kind = "crash";
    QString text, version;
    QStringList args;
    QString file, dumpFile;
};
CONSTRUE_APP_SERVICE_API QString crashDir(const QString& dataDir);
CONSTRUE_APP_SERVICE_API QString crashMarkerPath(const QString& dataDir);
CONSTRUE_APP_SERVICE_API QString crashDumpPath(const QString& dataDir);
CONSTRUE_APP_SERVICE_API QString failureMarkerPath(const QString& dataDir, const QString& kind, qint64 pid, int n = 0);
CONSTRUE_APP_SERVICE_API QString failureDumpPath(const QString& markerPath);
CONSTRUE_APP_SERVICE_API QByteArray crashMarkerText(qint64 pid, const QDateTime& started, bool dump);
CONSTRUE_APP_SERVICE_API QByteArray failureMarkerText(const CrashMarker& m);
CONSTRUE_APP_SERVICE_API bool writeCrashMarker(const QString& dataDir, const CrashMarker& m);
CONSTRUE_APP_SERVICE_API bool writeFailureMarker(const QString& dataDir, const CrashMarker& m);
CONSTRUE_APP_SERVICE_API std::vector<CrashMarker> readCrashMarkers(const QString& dataDir);
CONSTRUE_APP_SERVICE_API std::optional<CrashMarker> readCrashMarker(const QString& dataDir);
CONSTRUE_APP_SERVICE_API void clearCrashReport(const QString& dataDir);
CONSTRUE_APP_SERVICE_API void clearCrashMarker(const CrashMarker& m);

struct FailureAgent {
    QString client, clientId, bridgeSession, command;
    QStringList package;
    QString time;
};
inline constexpr int AGENT_REPORT_WAIT_S = 600;
CONSTRUE_APP_SERVICE_API void beginAgentCommand(const FailureAgent& a);
CONSTRUE_APP_SERVICE_API void endAgentCommand();
CONSTRUE_APP_SERVICE_API std::optional<FailureAgent> runningAgentCommand();
CONSTRUE_APP_SERVICE_API void noteAgentRevision(quintptr document, quint64 revision, const FailureAgent& a);
CONSTRUE_APP_SERVICE_API std::optional<FailureAgent> agentOfRevision(quintptr document, quint64 revision);
CONSTRUE_APP_SERVICE_API QByteArray agentFailureMarkerText(const CrashMarker& m, const FailureAgent& a);
CONSTRUE_APP_SERVICE_API std::optional<FailureAgent> failureAgent(const CrashMarker& m);
CONSTRUE_APP_SERVICE_API bool failureForPerson(const CrashMarker& m, const QDateTime& now, qint64* waitMs = nullptr);
CONSTRUE_APP_SERVICE_API std::optional<CrashMarker> personFailureMarker(const QString& dataDir, const QDateTime& now);
struct AgentReportSent {
    QString marker, id;
};
CONSTRUE_APP_SERVICE_API bool writeAgentReportSent(const CrashMarker& m, const QString& id);
CONSTRUE_APP_SERVICE_API std::vector<AgentReportSent> takeAgentReportsSent(const QString& dataDir);

}
