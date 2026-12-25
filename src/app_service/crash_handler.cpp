// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/crash_handler.h"

#include "app_service/problem_report.h"
#include "app_widgets/session_log_api.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#include <stdlib.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace construe::app {

namespace {

QtMessageHandler previousHandler = nullptr;

void logHandler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    static const char* const levels[] = {"debug", "warning", "critical", "fatal", "info"};
    const int t = int(type);
    logSessionRaw(t >= 0 && t < 5 ? levels[t] : "?", msg);
    if (previousHandler) previousHandler(type, ctx, msg);
    else std::fprintf(stderr, "%s\n", msg.toLocal8Bit().constData());
}

std::string markerTexts[3];
std::atomic<int> activeText{0};
bool installed = false;
CrashMarker installedMarker;

std::mutex agentsMutex;
std::vector<FailureAgent> agents;
std::map<quintptr, std::pair<quint64, FailureAgent>> agentRevisions;

void prepareAgentText(const std::optional<FailureAgent>& a) {
    if (!installed) return;
    if (!a) {
        activeText = 0;
        return;
    }
    const int slot = activeText.load() == 1 ? 2 : 1;
    markerTexts[slot] = agentFailureMarkerText(installedMarker, *a).toStdString();
    activeText = slot;
}
#ifdef _WIN32
std::wstring markerPath, dumpPath;
#else
std::string markerPath;
#endif

void writeMarker() {
    const std::string& markerText = markerTexts[activeText.load()];
#ifdef _WIN32
    HANDLE h = CreateFileW(markerPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, markerText.data(), DWORD(markerText.size()), &written, nullptr);
    CloseHandle(h);
#else
    const int fd = ::open(markerPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    const ssize_t n = ::write(fd, markerText.data(), markerText.size());
    (void)n;
    ::close(fd);
#endif
}

#ifdef _WIN32
void writeDump(EXCEPTION_POINTERS* info) {
    HANDLE f = CreateFileW(dumpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei{GetCurrentThreadId(), info, FALSE};
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f, MiniDumpNormal, &mei, nullptr, nullptr);
        CloseHandle(f);
    }
}

LONG WINAPI unhandledFilter(EXCEPTION_POINTERS* info) {
    writeDump(info);
    writeMarker();
    return EXCEPTION_CONTINUE_SEARCH;
}

constexpr DWORD kAbortDumpException = 0xE0000ABBu;

LONG dumpFilter(EXCEPTION_POINTERS* info) {
    writeDump(info);
    return EXCEPTION_EXECUTE_HANDLER;
}

void dumpCurrentThread() {
    __try {
        RaiseException(kAbortDumpException, 0, 0, nullptr);
    } __except (dumpFilter(GetExceptionInformation())) {
    }
}

void abortHandler(int) {
    dumpCurrentThread();
    writeMarker();
}
#else
void signalHandler(int sig) {
    writeMarker();
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}
#endif

}

void installLogFile(const QString& dataDir) {
    if (!openSessionLog(dataDir)) return;
    previousHandler = qInstallMessageHandler(logHandler);
}

void installCrashHandler(const QString& dataDir) {
    if (dataDir.isEmpty()) return;
    QDir().mkpath(crashDir(dataDir));
#ifdef _WIN32
    markerPath = QDir::toNativeSeparators(crashMarkerPath(dataDir)).toStdWString();
    dumpPath = QDir::toNativeSeparators(crashDumpPath(dataDir)).toStdWString();
    const bool dump = true;
#else
    markerPath = QFile::encodeName(crashMarkerPath(dataDir)).toStdString();
    const bool dump = false;
#endif
    const QDateTime started = QDateTime::currentDateTime();
    markerTexts[0] = crashMarkerText(QCoreApplication::applicationPid(), started, dump).toStdString();
    installedMarker.pid = QCoreApplication::applicationPid();
    installedMarker.started = started.toUTC().toString(Qt::ISODate);
    installedMarker.dump = dump;
    activeText = 0;
    installed = true;
#ifdef _WIN32
    SetUnhandledExceptionFilter(unhandledFilter);
    _set_abort_behavior(0, _CALL_REPORTFAULT);
    std::signal(SIGABRT, abortHandler);
#else
    for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) std::signal(sig, signalHandler);
#endif
}

void beginAgentCommand(const FailureAgent& a) {
    FailureAgent started = a;
    if (started.time.isEmpty()) started.time = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    {
        const std::lock_guard<std::mutex> lock(agentsMutex);
        agents.push_back(started);
    }
    prepareAgentText(started);
}

void endAgentCommand() {
    std::optional<FailureAgent> inner;
    {
        const std::lock_guard<std::mutex> lock(agentsMutex);
        if (!agents.empty()) agents.pop_back();
        if (!agents.empty()) inner = agents.back();
    }
    prepareAgentText(inner);
}

std::optional<FailureAgent> runningAgentCommand() {
    const std::lock_guard<std::mutex> lock(agentsMutex);
    if (agents.empty()) return std::nullopt;
    return agents.back();
}

void noteAgentRevision(quintptr document, quint64 revision, const FailureAgent& a) {
    const std::lock_guard<std::mutex> lock(agentsMutex);
    agentRevisions[document] = {revision, a};
}

std::optional<FailureAgent> agentOfRevision(quintptr document, quint64 revision) {
    const std::lock_guard<std::mutex> lock(agentsMutex);
    const auto it = agentRevisions.find(document);
    if (it == agentRevisions.end() || it->second.first != revision) return std::nullopt;
    return it->second.second;
}

}
