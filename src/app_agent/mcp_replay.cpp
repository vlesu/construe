// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/mcp_replay.h"

#include "api_catalog/client.h"
#include "api_mcp/recording.h"
#include "api_net/queries.h"
#include "base_json/json.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <csignal>
#endif

namespace construe::app {

namespace {

using Json = construe::Json;

constexpr int START_WAIT_MS = 60000;
constexpr int PERSON_WAIT_MS = 10000;

struct Options {
    QStringList inputs;
    QString program;
    QString work, record;
    bool headless = false;
};

void kill(long long pid) {
    if (pid <= 0) return;
#ifdef _WIN32
    if (HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, DWORD(pid))) {
        TerminateProcess(h, 1);
        CloseHandle(h);
    }
#else
    ::kill(pid_t(pid), SIGKILL);
#endif
}

std::vector<Json> connections(const QString& dataDir) {
    std::vector<Json> out;
    const QDir dir(dataDir);
    for (const QString& name : dir.entryList({"api-server-*.json"}, QDir::Files, QDir::Name)) {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::ReadOnly)) continue;
        try {
            out.push_back(Json::parse(f.readAll().toStdString()));
        } catch (...) {
        }
    }
    return out;
}

std::string readLine(QTcpSocket& s, QByteArray& buffer) {
    const int64_t until = api_net::nowMs() + PERSON_WAIT_MS;
    while (!buffer.contains('\n') && api_net::nowMs() < until)
        if (s.waitForReadyRead(int(std::max<int64_t>(1, until - api_net::nowMs())))) buffer += s.readAll();
    const qsizetype nl = buffer.indexOf('\n');
    if (nl < 0) return {};
    const std::string line = buffer.left(nl).toStdString();
    buffer.remove(0, nl + 1);
    return line;
}

bool answerWindow(const QString& dataDir, const std::string& path, const std::string& decision, std::string& detail) {
    detail = "no program";
    for (const Json& c : connections(dataDir)) {
        QTcpSocket s;
        s.connectToHost(QHostAddress::LocalHost, quint16(c.value("port", 0)));
        if (!s.waitForConnected(PERSON_WAIT_MS)) continue;
        QByteArray buffer;
        auto send = [&](const Json& m) {
            const std::string l = m.dump() + "\n";
            s.write(l.data(), qint64(l.size()));
        };
        send({{"id", 1}, {"method", "hello"},
              {"params", {{"key", c.value("key", std::string())}, {"catalogVersion", api_catalog::version()}, {"client", "construe-replay"}}}});
        if (readLine(s, buffer).empty()) continue;
        send({{"id", 2}, {"method", "agent.answerAccess"}, {"params", {{"path", path}, {"decision", decision}}}});
        const std::string answer = readLine(s, buffer);
        try {
            const Json a = Json::parse(answer);
            if (a.contains("result")) return true;
            detail = a.value("error", Json()).dump();
        } catch (...) {
            detail = "no answer";
        }
    }
    return false;
}

bool replay(const QString& file, const Options& o, std::string& report) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        report = "cannot read the file";
        return false;
    }
    Json recording;
    try {
        recording = Json::parse(f.readAll().toStdString());
    } catch (const std::exception& e) {
        report = std::string("MCP_RECORD_FORMAT: not JSON: ") + e.what();
        return false;
    }
    if (const auto e = api_mcp::recordingError(recording)) {
        report = *e;
        return false;
    }
    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        report = "no temporary folder";
        return false;
    }
    const QString data = tmp.filePath("data"), allowed = tmp.filePath("allowed");
    const QString workDir = o.work.isEmpty() ? tmp.filePath("work") : o.work;
    QDir().mkpath(data);
    QDir().mkpath(allowed);
    QDir().mkpath(workDir);
    const QString work = QFileInfo(workDir).canonicalFilePath();
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove("CONSTRUE_LIBRARY_NO_DEFAULT");
    env.remove("CONSTRUE_LIBRARY_DIR");
    QStringList keys = {"--data-dir", data, "--agent-allow", allowed};
    if (!o.headless) keys << "--test-mode";
    std::vector<std::unique_ptr<QProcess>> programs;
    const int count = recording.value("programs", 1);
    for (int i = 0; i < count; ++i) {
        auto p = std::make_unique<QProcess>();
        p->setProcessEnvironment(env);
        p->setStandardOutputFile(QProcess::nullDevice());
        p->setStandardErrorFile(QProcess::nullDevice());
        p->start(o.program, QStringList{"--api-server"} + keys + (o.headless ? QStringList{"--headless"} : QStringList{}));
        programs.push_back(std::move(p));
        const int64_t until = api_net::nowMs() + START_WAIT_MS;
        while (int(connections(data).size()) < i + 1 && api_net::nowMs() < until) QThread::msleep(100);
        if (int(connections(data).size()) < i + 1) {
            report = "the program did not start within " + std::to_string(START_WAIT_MS / 1000) + " s";
            for (auto& q : programs) q->kill();
            return false;
        }
    }
    QStringList bridgeKeys = QStringList{"--mcp-bridge"} + keys;
    if (!o.record.isEmpty())
        bridgeKeys << "--record" << o.record << "--record-title" << QString::fromStdString(recording.value("title", std::string())) << "--record-work" << work;
    QProcess bridge;
    bridge.setProcessEnvironment(env);
    bridge.setStandardErrorFile(QProcess::nullDevice());
    bridge.start(o.program, bridgeKeys);
    bool ok = bridge.waitForStarted(START_WAIT_MS);
    api_mcp::Replayer r(recording, work.toStdString());
    QByteArray buffer;
    while (ok) {
        buffer += bridge.readAllStandardOutput();
        for (qsizetype nl; (nl = buffer.indexOf('\n')) >= 0;) {
            const std::string line = buffer.left(nl).toStdString();
            buffer.remove(0, nl + 1);
            r.fromBridge(line, api_net::nowMs());
        }
        const auto step = r.next(api_net::nowMs());
        if (step.kind == api_mcp::Replayer::Step::Kind::Done) break;
        if (step.kind == api_mcp::Replayer::Step::Kind::Send) {
            const std::string l = step.line + "\n";
            bridge.write(l.data(), qint64(l.size()));
            bridge.waitForBytesWritten(1000);
        } else if (step.kind == api_mcp::Replayer::Step::Kind::Decide) {
            std::string detail;
            const bool answered = answerWindow(data, step.path, step.decision, detail);
            r.decided(answered, detail, api_net::nowMs());
        } else if (bridge.state() != QProcess::Running) {
            ok = false;
        } else {
            bridge.waitForReadyRead(50);
        }
    }
    report = ok ? r.report() : "the bridge ended: " + bridge.errorString().toStdString() + "; " + r.report();
    bridge.closeWriteChannel();
    if (!bridge.waitForFinished(5000)) bridge.kill();
    for (const Json& c : connections(data)) kill(c.value("pid", 0LL));
    for (auto& p : programs) {
        p->kill();
        p->waitForFinished(5000);
    }
    return ok && r.passed();
}

}

int runMcpReplay(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("construe");
    Options o;
    o.program = QCoreApplication::applicationFilePath();
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool value = i + 1 < argc;
        if (a == "--mcp-replay" && value) o.inputs << QString::fromLocal8Bit(argv[++i]);
        else if (a == "--program" && value) o.program = QFileInfo(QString::fromLocal8Bit(argv[++i])).absoluteFilePath();
        else if (a == "--work" && value) o.work = QFileInfo(QString::fromLocal8Bit(argv[++i])).absoluteFilePath();
        else if (a == "--record" && value) o.record = QFileInfo(QString::fromLocal8Bit(argv[++i])).absoluteFilePath();
        else if (a == "--headless") o.headless = true;
        else if (a.rfind("--", 0) != 0) o.inputs << QString::fromLocal8Bit(argv[i]);
    }
    QStringList files;
    for (const QString& in : o.inputs) {
        const QFileInfo fi(in);
        if (fi.isDir()) {
            for (const QString& name : QDir(in).entryList({QString("*") + api_mcp::RECORD_SUFFIX}, QDir::Files, QDir::Name))
                files << QDir(in).filePath(name);
        } else {
            files << fi.absoluteFilePath();
        }
    }
    if (files.isEmpty()) {
        std::fprintf(stderr, "construe --mcp-replay <file|folder> [--program <construe>] [--headless] [--work <folder>] [--record <file>]: no recordings\n");
        return 2;
    }
    if (!o.record.isEmpty() && files.size() != 1) {
        std::fprintf(stderr, "--record: one recording at a time\n");
        return 2;
    }
    int failed = 0;
    for (const QString& file : files) {
        std::string report;
        const bool passed = replay(file, o, report);
        if (!passed) ++failed;
        std::printf("%s %s: %s\n", passed ? "PASSED" : "FAILED", QDir::toNativeSeparators(file).toUtf8().constData(), report.c_str());
        std::fflush(stdout);
    }
    std::printf("%d of %d recordings passed\n", int(files.size()) - failed, int(files.size()));
    return failed == 0 ? 0 : 1;
}

}
