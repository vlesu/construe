// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/mcp_bridge.h"
#include "app_agent/program_hooks.h"

#include "api_catalog/client.h"
#include "api_mcp/mcp_bridge.h"
#include "api_net/queries.h"
#include "app_agent/agent_report.h"
#include "app_widgets/app_settings_api.h"
#include "app_widgets/portable.h"
#include "app_service/problem_report.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTcpSocket>
#include <QTimer>

#include <cstdio>
#include <iostream>
#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#endif

namespace construe::app {

namespace {

constexpr int TICK_MS = 500;

bool processAlive(long long pid) {
    if (pid <= 0) return false;
#ifdef _WIN32
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!h) return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
#else
    return ::kill(pid_t(pid), 0) == 0 || errno == EPERM;
#endif
}

std::optional<bool> probe(const api_mcp::Program& p) {
    QTcpSocket s;
    s.connectToHost(QHostAddress::LocalHost, quint16(p.port));
    if (!s.waitForConnected(int(api_mcp::PROBE_MS))) return std::nullopt;
    const std::string hello =
        Json{{"id", 0}, {"method", "hello"}, {"params", {{"key", p.key}, {"catalogVersion", api_catalog::version()}, {"probe", true}}}}.dump() + "\n";
    s.write(hello.data(), qint64(hello.size()));
    const int64_t until = api_net::nowMs() + api_mcp::PROBE_MS;
    QByteArray got;
    while (!got.contains('\n') && api_net::nowMs() < until)
        if (s.waitForReadyRead(int(std::max<int64_t>(1, until - api_net::nowMs())))) got += s.readAll();
    s.abort();
    return got.contains('\n');
}

std::vector<api_mcp::Program> programs(const QString& dataDir) {
    std::vector<api_mcp::Program> out;
    const QDir dir(dataDir);
    for (const QString& name : dir.entryList({"api-server-*.json"}, QDir::Files, QDir::Name)) {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::ReadOnly)) continue;
        try {
            const auto j = Json::parse(f.readAll().toStdString());
            api_mcp::Program p{j.value("pid", 0LL), j.value("port", 0), j.value("key", std::string())};
            if (p.port > 0 && processAlive(p.pid)) out.push_back(p);
        } catch (...) {
        }
    }
    if (out.size() < 2) return out;
    std::vector<api_mcp::Program> checked;
    for (auto& p : out) {
        const auto answered = probe(p);
        if (!answered) continue;
        p.answered = *answered;
        checked.push_back(p);
    }
    return checked;
}

struct StartFailure {
    std::string error;
    Json offer;
};
StartFailure startFailure(const QString& dataDir, long long pid, bool ended, const Json& offers) {
    StartFailure f;
    const QString path = failureMarkerPath(dataDir, "startup", pid);
    for (const auto& m : readCrashMarkers(dataDir))
        if (m.file == path || (m.kind == "startup" && m.pid == pid)) {
            f.error = m.text.toStdString();
            const std::string marker = QDir::toNativeSeparators(m.file).toStdString();
            for (const auto& o : offers)
                if (o.value("marker", std::string()) == marker) f.offer = o;
            return f;
        }
    f.error = ended ? "the program ended without its connection file" : "no connection file within the waiting time";
    return f;
}

bool connectionFileLeft(const QString& dataDir, long long pid) { return QFile::exists(QDir(dataDir).filePath(QString("api-server-%1.json").arg(pid))); }

class Host : public QObject {
public:
    Host(const QString& dataDir, QStringList startKeys, std::string clientId, bool testMode)
        : dataDir_(dataDir), startKeys_(std::move(startKeys)), testMode_(testMode),
          bridge_(std::move(clientId), std::to_string(buildInfo().number)) {
        if (testMode_) memory_ = app_widgets::createAppSettings(nullptr, this);
        auto* t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this] { handle(bridge_.tick(api_net::nowMs())); });
        t->start(TICK_MS);
    }
    app_widgets::AppSettings* reportSettings() { return testMode_ ? memory_ : app_widgets::createAppSettings(openSettings(storageLayout()), this); }
    void doneWith(app_widgets::AppSettings* s) {
        if (s != memory_) s->object()->deleteLater();
    }
    void record(const std::string& file, const std::string& title, const std::string& work) { bridge_.startRecording(file, title, work); }
    void endRecording() { bridge_.stopRecording(); }
    void line(const std::string& l) {
        bridge_.setPrograms(programs(dataDir_));
        bridge_.setReportOffers(agentReportOffers(dataDir_));
        handle(bridge_.fromClient(l, api_net::nowMs()));
    }

private:
    void handle(const std::vector<api_mcp::Out>& out) {
        for (const auto& o : out) {
            switch (o.kind) {
            case api_mcp::Out::Kind::Client:
                std::fwrite(o.line.data(), 1, o.line.size(), stdout);
                std::fputc('\n', stdout);
                std::fflush(stdout);
                break;
            case api_mcp::Out::Kind::Server:
                if (auto it = sockets_.find(o.pid); it != sockets_.end()) {
                    it->second->write(o.line.data(), qint64(o.line.size()));
                    it->second->write("\n", 1);
                }
                break;
            case api_mcp::Out::Kind::Connect:
                open(o.pid, o.port);
                break;
            case api_mcp::Out::Kind::Start:
                start(QString::fromStdString(o.line));
                break;
            case api_mcp::Out::Kind::WaitExit:
                waitExit(o.pid);
                break;
            case api_mcp::Out::Kind::Report:
                report(o.line);
                break;
            }
        }
    }
    void report(const std::string& line) {
        Json j;
        try {
            j = Json::parse(line);
        } catch (...) {
            return;
        }
        const AgentReportRequest r = agentReportRequest(j);
        app_widgets::AppSettings* settings = reportSettings();
        const Json id = r.id;
        sendAgentReport(net_, *settings, dataDir_, testMode_, r, [this, id, settings](const Json& answer, bool sent) {
            doneWith(settings);
            bridge_.setReportOffers(agentReportOffers(dataDir_));
            handle(bridge_.reportFinished(id, answer, sent, api_net::nowMs()));
        });
    }
    void start(const QString& file) {
        QProcess p;
        p.setProgram(QCoreApplication::applicationFilePath());
        QStringList args = QStringList{"--api-server"} + startKeys_;
        if (!file.isEmpty()) args << file;
        p.setArguments(args);
        p.setStandardInputFile(QProcess::nullDevice());
        p.setStandardOutputFile(QProcess::nullDevice());
        p.setStandardErrorFile(QProcess::nullDevice());
        qint64 pid = 0;
        if (!p.startDetached(&pid)) {
            handle(bridge_.startFinished(false, p.errorString().toStdString(), api_net::nowMs()));
            return;
        }
        const int64_t until = api_net::nowMs() + api_mcp::START_WAIT_MS;
        auto* t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this, t, until, pid] {
            auto found = programs(dataDir_);
            const bool ready = !found.empty();
            const bool ended = !ready && pid > 0 && !processAlive(pid);
            if (!ready && !ended && api_net::nowMs() < until) return;
            t->deleteLater();
            bridge_.setPrograms(std::move(found));
            const Json offers = agentReportOffers(dataDir_);
            bridge_.setReportOffers(offers);
            if (ready) {
                handle(bridge_.startFinished(true, {}, api_net::nowMs()));
                return;
            }
            const StartFailure f = startFailure(dataDir_, pid, ended, offers);
            handle(bridge_.startFinished(false, f.error, api_net::nowMs(), f.offer));
        });
        t->start(TICK_MS);
    }
    void waitExit(long long pid) {
        const int64_t until = api_net::nowMs() + api_mcp::FINISH_WAIT_MS;
        auto* t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this, t, pid, until] {
            const bool gone = !processAlive(pid) && !connectionFileLeft(dataDir_, pid);
            if (!gone && api_net::nowMs() < until) return;
            t->deleteLater();
            bridge_.setPrograms(programs(dataDir_));
            handle(bridge_.exited(pid, gone, api_net::nowMs()));
        });
        t->start(TICK_MS);
    }
    void open(long long pid, int port) {
        if (auto it = sockets_.find(pid); it != sockets_.end()) {
            it->second->disconnect(this);
            it->second->abort();
            it->second->deleteLater();
            sockets_.erase(it);
        }
        auto* s = new QTcpSocket(this);
        sockets_[pid] = s;
        auto* buf = new QByteArray();
        connect(s, &QObject::destroyed, [buf] { delete buf; });
        connect(s, &QTcpSocket::connected, this, [this, pid] { handle(bridge_.connected(pid, true, {}, api_net::nowMs())); });
        connect(s, &QTcpSocket::readyRead, this, [this, s, pid, buf] {
            *buf += s->readAll();
            for (qsizetype nl; (nl = buf->indexOf('\n')) >= 0;) {
                const std::string l = buf->left(nl).toStdString();
                buf->remove(0, nl + 1);
                handle(bridge_.fromServer(pid, l, api_net::nowMs()));
            }
        });
        connect(s, &QTcpSocket::errorOccurred, this, [this, s, pid] {
            const bool wasConnected = s->property("ready").toBool();
            const std::string error = s->errorString().toStdString();
            if (sockets_.count(pid) && sockets_[pid] == s) sockets_.erase(pid);
            s->disconnect(this);
            s->deleteLater();
            bridge_.setReportOffers(agentReportOffers(dataDir_));
            handle(wasConnected ? bridge_.disconnected(pid, api_net::nowMs())
                                : bridge_.connected(pid, false, error, api_net::nowMs()));
        });
        connect(s, &QTcpSocket::connected, s, [s] { s->setProperty("ready", true); });
        s->connectToHost(QHostAddress::LocalHost, quint16(port));
    }

    QString dataDir_;
    QStringList startKeys_;
    bool testMode_ = false;
    app_widgets::AppSettings* memory_ = nullptr;
    QNetworkAccessManager net_;
    api_mcp::Bridge bridge_;
    std::map<long long, QTcpSocket*> sockets_;
};

}

std::string mcpClientId(const QString& dataDir) {
    QDir().mkpath(dataDir);
    const QString path = QDir(dataDir).filePath("mcp-client-id");
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        const QString id = QString::fromUtf8(f.readAll()).trimmed();
        if (!id.isEmpty()) return id.toStdString();
    }
    QString id;
    for (int i = 0; i < 4; ++i) id += QString("%1").arg(QRandomGenerator::global()->generate(), 8, 16, QChar('0'));
    QSaveFile out(path);
    const QByteArray bytes = id.toUtf8() + "\n";
    if (out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size()) out.commit();
    return id.toStdString();
}

int runMcpBridge(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("construe");
    QString dataDir;
    QStringList startKeys;
    QString recordFile, recordTitle, recordWork;
    QString reportTrust;
    bool testMode = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--test-mode") {
            startKeys << "--test-mode";
            testMode = true;
        }
        if (a == "--report-trust" && i + 1 < argc) reportTrust = QString::fromLocal8Bit(argv[++i]);
        if ((a == "--record" || a == "--record-title" || a == "--record-work") && i + 1 < argc) {
            const QString v = QString::fromLocal8Bit(argv[++i]);
            (a == "--record" ? recordFile : a == "--record-title" ? recordTitle : recordWork) = v;
        }
        if ((a == "--data-dir" || a == "--agent-allow") && i + 1 < argc) {
            const QString v = QString::fromLocal8Bit(argv[++i]);
            startKeys << QString::fromStdString(a) << v;
            if (a == "--data-dir") dataDir = v;
        }
    }
    if (dataDir.isEmpty()) dataDir = storageLayout().dataDir;
    Host host(dataDir, startKeys, mcpClientId(dataDir), testMode);
    if (!reportTrust.isEmpty()) {
        app_widgets::AppSettings* s = host.reportSettings();
        if (!setReportTrustToken(*s, reportTrust)) std::fprintf(stderr, "--report-trust: not a trust token of the report server\n");
        host.doneWith(s);
    }
    if (!recordFile.isEmpty())
        host.record(QFileInfo(recordFile).absoluteFilePath().toStdString(), recordTitle.toStdString(),
                    recordWork.isEmpty() ? std::string()
                    : (QFileInfo(recordWork).exists() ? QFileInfo(recordWork).canonicalFilePath() : QFileInfo(recordWork).absoluteFilePath()).toStdString());
    std::thread reader([&app, &host] {
        std::string l;
        while (std::getline(std::cin, l)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (l.empty()) continue;
            QMetaObject::invokeMethod(&host, [&host, l] { host.line(l); }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(&app, [] { QCoreApplication::quit(); }, Qt::QueuedConnection);
    });
    const int code = app.exec();
    host.endRecording();
    if (reader.joinable()) reader.detach();
    return code;
}

}
