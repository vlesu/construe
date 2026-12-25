// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/headless.h"

#include "api_local/local_session.h"
#include "api/core.h"
#include "app_agent/agent_host.h"
#include "app_widgets/app_settings_api.h"
#include "app_service/startup.h"
#include "app_widgets/messages.h"
#include "app_widgets/portable.h"
#include "app_service/problem_report.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QPointer>

#include <cstdio>
#include <iostream>
#include <thread>

namespace construe::app {

namespace {

class HeadlessDocument : public QObject, public AgentDocument {
public:
    HeadlessDocument() : id_(nextAgentDocumentId()) {
        QPointer<HeadlessDocument> self(this);
        api::Callbacks cb;
        cb.onDocumentChanged = [self](uint64_t) {
            QMetaObject::invokeMethod(self, [self] {
                if (self) AgentAccess::shared().sync();
            }, Qt::QueuedConnection);
        };
        session_ = api_local::createSession(std::move(cb));
    }
    std::string agentDocumentId() const override { return id_; }
    uint64_t agentGeneration() const override { return 1; }
    api::Session& agentSession() override { return *session_; }
    std::string agentTitle() const override {
        const auto p = api::core(*session_).path();
        return p ? QFileInfo(QString::fromStdString(*p)).fileName().toStdString() : std::string("untitled");
    }
    Json agentSelection() const override { return Json::array(); }
    QWidget* agentWindow() override { return nullptr; }
    void agentClose() override {
        AgentAccess::shared().remove(this);
        if (ownedByAgent) deleteLater();
    }
    bool ownedByAgent = false;

private:
    std::string id_;
    api::SessionPtr session_;
};

}

int runHeadless(int argc, char** argv, const app_agent::HeadlessHooks& hooks) {
    const QByteArray platform = qEnvironmentVariableIsSet("CONSTRUE_HEADLESS_PLATFORM") ? qgetenv("CONSTRUE_HEADLESS_PLATFORM") : QByteArray("offscreen");
    qputenv("QT_QPA_PLATFORM", platform);
    QApplication app(argc, argv);
    app.setApplicationName("construe");
    QString file, dataDir;
    std::vector<std::string> allow;
    QStringList grant;
    QString reportTrust;
    bool server = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool hasValue = i + 1 < argc;
        if (a == "--headless" && hasValue) file = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--agent-allow" && hasValue) allow.push_back(QFileInfo(QString::fromLocal8Bit(argv[++i])).absoluteFilePath().toStdString());
        else if (a == "--agent-grant" && hasValue) grant << QString::fromLocal8Bit(argv[++i]);
        else if (a == "--data-dir" && hasValue) dataDir = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--api-server") server = true;
        else if (a == "--report-trust" && hasValue) reportTrust = QString::fromLocal8Bit(argv[++i]);
    }
    if (!reportTrust.isEmpty() && !app_service::setReportTrustToken(app_widgets::AppSettings::shared(false), reportTrust.toStdString()))
        std::fprintf(stderr, "--report-trust: not a trust token of the report server\n");
    if (dataDir.isEmpty()) dataDir = storageLayout().dataDir;
    app_service::installCrashHandler(dataDir.toStdString());
    const auto watchdog = app_service::startHangWatchdog(dataDir.toStdString(), app_service::hangLimitMs(), {});
    for (const auto& m : readCrashMarkers(dataDir))
        std::fprintf(stderr, "construe: unsent failure report (%s): %s\n", m.kind.toUtf8().constData(),
                     QDir::toNativeSeparators(m.file).toUtf8().constData());
    auto failed = [&hooks](const QString& text) {
        if (hooks.startupFailed) hooks.startupFailed(text.toStdString());
        else std::fprintf(stderr, "construe: %s\n", text.toLocal8Bit().constData());
    };
    HeadlessDocument d;
    if (!file.isEmpty()) {
        const Status st = api::core(d.agentSession()).openDocument(QFileInfo(file).absoluteFilePath().toStdString());
        if (!st) {
            failed(errorText(st.error()));
            return 2;
        }
    }
    AgentAccess& access = AgentAccess::shared();
    for (const auto& f : allow) access.allowFolderForAll(f);
    for (const QString& f : grant)
        if (!grantAgentFolder(f)) std::fprintf(stderr, "--agent-grant: not a folder: %s\n", f.toUtf8().constData());
    access.add(&d);
    access.setOpener([&app](const std::optional<std::string>& path) -> Result<AgentDocument*> {
        auto* nd = new HeadlessDocument();
        nd->setParent(&app);
        nd->ownedByAgent = true;
        if (path)
            if (const Status st = api::core(nd->agentSession()).openDocument(*path); !st) {
                delete nd;
                return st.error();
            }
        return static_cast<AgentDocument*>(nd);
    });
    access.setQuitter([] { QCoreApplication::quit(); });
    if (server) {
        QString error;
        if (!access.start(dataDir, &error)) {
            failed("api server: " + error);
            return 2;
        }
        std::printf("%s\n", access.connectionFile().toUtf8().constData());
        std::fflush(stdout);
    }
    if (hooks.started) hooks.started();
    std::thread reader([&app] {
        std::string l;
        while (std::getline(std::cin, l)) {
        }
        QMetaObject::invokeMethod(&app, [] { QCoreApplication::quit(); }, Qt::QueuedConnection);
    });
    const int code = app.exec();
    access.remove(&d);
    if (reader.joinable()) reader.detach();
    return code;
}

int runHeadless(int argc, char** argv) { return runHeadless(argc, argv, {}); }

}
