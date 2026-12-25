// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/hang_watchdog.h"

#include "app_service/problem_report.h"
#include "app_widgets/busy_indicator_api.h"
#include "app_widgets/session_log_api.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbghelp.h>
#else
#include <execinfo.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#ifdef __linux__
#include <dirent.h>
#include <sys/syscall.h>
#endif
#endif

namespace construe::app {

namespace {

long long nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::atomic<long long> busyMarkMs{0};
std::atomic<long long> busyStageMs{0};
std::atomic<int> stuckLimitMs{0};

void onBusyMark(BusyMark m) {
    const long long now = nowMs();
    busyMarkMs = now;
    if (m == BusyMark::Stage) busyStageMs = now;
    else if (m == BusyMark::End) busyStageMs = 0;
}

int stuckMs() {
    const int t = stuckLimitMs.load();
    return t > 0 ? t : BUSY_STUCK_S * 1000;
}

#ifndef _WIN32
std::atomic<int> dumpFd{-1};
std::atomic<bool> dumpDone{false};
pthread_t interfaceThread;
std::atomic<bool> interfaceKnown{false};

void dumpSignalHandler(int) {
    void* frames[64];
    const int n = backtrace(frames, 64);
    const int fd = dumpFd.load();
    if (fd >= 0) backtrace_symbols_fd(frames, n, fd);
    dumpDone = true;
}

int dumpSignal() {
#ifdef __linux__
    return SIGRTMIN + 5;
#else
    return SIGUSR2;
#endif
}

void installDumpSignal() {
    static bool done = false;
    if (done) return;
    done = true;
    void* warm[4];
    backtrace(warm, 4);
    struct sigaction sa {};
    sa.sa_handler = dumpSignalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(dumpSignal(), &sa, nullptr);
}

void writeText(int fd, const std::string& s) {
    const ssize_t n = ::write(fd, s.data(), s.size());
    (void)n;
}

template <class Send>
void stackOf(int fd, const std::string& header, Send send) {
    writeText(fd, header);
    dumpDone = false;
    if (send() != 0) {
        writeText(fd, "  (no answer to the signal)\n");
        return;
    }
    for (int i = 0; i < 50 && !dumpDone.load(); ++i) ::usleep(10000);
    if (!dumpDone.load()) writeText(fd, "  (no answer within 0.5 s)\n");
}
#endif

}

void setBusyStuckLimitForTest(int ms) { stuckLimitMs = std::max(ms, 0); }

void rememberInterfaceThread() {
#ifndef _WIN32
    interfaceThread = pthread_self();
    interfaceKnown = true;
    installDumpSignal();
#endif
}

bool writeThreadDump(const QString& path) {
#ifdef _WIN32
    HANDLE f = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f, MiniDumpNormal, nullptr, nullptr, nullptr);
    CloseHandle(f);
    return ok == TRUE;
#else
    installDumpSignal();
    const int fd = ::open(QFile::encodeName(path).constData(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    dumpFd = fd;
#ifdef __linux__
    const pid_t self = static_cast<pid_t>(::syscall(SYS_gettid));
    if (DIR* d = ::opendir("/proc/self/task")) {
        while (dirent* e = ::readdir(d)) {
            if (e->d_name[0] == '.') continue;
            const pid_t tid = static_cast<pid_t>(std::atoi(e->d_name));
            if (tid == self) continue;
            std::string name;
            QFile comm(QString("/proc/self/task/%1/comm").arg(tid));
            if (comm.open(QIODevice::ReadOnly)) name = comm.readAll().trimmed().toStdString();
            stackOf(fd, "thread " + std::to_string(tid) + " (" + name + ")" + (tid == ::getpid() ? " interface" : "") + ":\n",
                    [tid] { return int(::syscall(SYS_tgkill, ::getpid(), tid, dumpSignal())); });
        }
        ::closedir(d);
    }
#else
    if (interfaceKnown.load())
        stackOf(fd, "thread interface:\n", [] { return pthread_kill(interfaceThread, dumpSignal()); });
    else
        writeText(fd, "the interface thread is not known\n");
#endif
    dumpFd = -1;
    ::close(fd);
    return true;
#endif
}

HangWatchdog::HangWatchdog(const QString& dataDir, int limitMs, QObject* parent)
    : QObject(parent), dataDir_(dataDir), limitMs_(limitMs) {
    rememberInterfaceThread();
    pid_ = QCoreApplication::applicationPid();
    started_ = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    version_ = reportVersion();
    lastBeat_ = nowMs();
    busyMarkMs = 0;
    busyStageMs = 0;
    setBusyMarkHook(&onBusyMark);
    timer_.setInterval(std::max(50, std::min(250, limitMs / 4)));
    connect(&timer_, &QTimer::timeout, this, [this] { beat(); });
    timer_.start();
    thread_ = std::thread([this] { watch(); });
}

HangWatchdog::~HangWatchdog() {
    setBusyMarkHook(nullptr);
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

void HangWatchdog::beat() {
    lastBeat_ = nowMs();
    if (recorded_.exchange(false)) {
        logSession(LogLevel::Warning, "the interface thread answers again after a hang");
        if (onHangEnded) onHangEnded();
    }
}

void HangWatchdog::watch() {
    bool inHang = false;
    while (!stop_.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::max(20, std::min(200, limitMs_ / 10))));
        const long long now = nowMs();
        const long long beat = lastBeat_.load();
        const long long stage = busyStageMs.load();
        const long long silent = now - std::max(beat, busyMarkMs.load());
        const long long stuck = stage > 0 && now - beat > limitMs_ ? now - stage : 0;
        const bool noAnswer = silent > limitMs_;
        if (!noAnswer && stuck <= stuckMs()) {
            inHang = false;
            continue;
        }
        if (inHang) continue;
        inHang = true;
        const int n = hangs_.load() + 1;
        CrashMarker m;
        m.pid = pid_;
        m.started = started_;
        m.kind = "hang";
        m.text = noAnswer ? QString("the interface thread did not answer for %1 s").arg(silent / 1000.0, 0, 'f', 1)
                          : QString("a work of the interface thread stayed in one stage for %1 s").arg(stuck / 1000.0, 0, 'f', 1);
        m.version = version_;
        auto agent = runningAgentCommand();
        if (!dataDir_.isEmpty() && QDir().mkpath(crashDir(dataDir_))) {
            m.file = failureMarkerPath(dataDir_, "hang", pid_, n);
            m.dump = writeThreadDump(failureDumpPath(m.file));
            if (agent) {
                agent->time = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
                QFile f(m.file);
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(agentFailureMarkerText(m, *agent));
            } else {
                writeFailureMarker(dataDir_, m);
            }
        }
        hangs_ = n;
        recorded_ = true;
    }
}

}
