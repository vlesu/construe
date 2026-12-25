// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/startup_guard.h"

#include "app_widgets/portable.h"
#include "app_service/startup.h"
#include "base_util/session_temp.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QStandardPaths>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace construe::app {

namespace {

QString guardDataDir;
QStringList guardArgs;
QString guardStarted;
std::atomic<bool> guardActive{false};
QtMessageHandler previousHandler = nullptr;
QStringList recentMessages;
constexpr int RECENT_MESSAGES = 5;

#ifdef _WIN32
HHOOK dialogHook = nullptr;

LRESULT CALLBACK noDialogDuringStart(int code, WPARAM w, LPARAM l) {
    if (code == HCBT_CREATEWND && guardActive.load()) {
        const auto* cw = reinterpret_cast<const CBT_CREATEWNDW*>(l);
        const LPCWSTR cls = cw && cw->lpcs ? cw->lpcs->lpszClass : nullptr;
        const bool dialog = cls && (IS_INTRESOURCE(cls) ? LOWORD(reinterpret_cast<ULONG_PTR>(cls)) == 0x8002
                                                        : std::wstring(cls) == L"#32770");
        if (dialog) return 1;
    }
    return CallNextHookEx(dialogHook, code, w, l);
}
#endif

void writeStartupMarker(const QString& text) {
    std::fprintf(stderr, "construe: %s\n", text.toLocal8Bit().constData());
    std::fflush(stderr);
    if (guardDataDir.isEmpty()) return;
    app_service::StartupFailure f;
    f.pid = QCoreApplication::applicationPid();
    f.started = guardStarted.toStdString();
    f.text = text.toStdString();
    for (const QString& a : guardArgs) f.args.push_back(a.toStdString());
    const app_service::StartupMarker m = app_service::writeStartupFailure(guardDataDir.toStdString(), f);
    if (!m.written)
        std::fprintf(stderr, "construe: the failure marker is not written: %s\n", QString::fromStdString(m.file).toLocal8Bit().constData());
}

void guardHandler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    if (type == QtFatalMsg && guardActive.load()) {
        writeStartupMarker((recentMessages + QStringList{msg}).join("\n"));
        endProcessTemp();
        std::_Exit(STARTUP_FAILURE_EXIT);
    }
    if (guardActive.load() && (type == QtWarningMsg || type == QtCriticalMsg)) {
        recentMessages << msg;
        while (recentMessages.size() > RECENT_MESSAGES) recentMessages.removeFirst();
    }
    if (previousHandler) previousHandler(type, ctx, msg);
    else std::fprintf(stderr, "%s\n", msg.toLocal8Bit().constData());
}

}

void installStartupGuard(const QString& dataDir, const QStringList& args) {
    guardDataDir = dataDir;
    guardArgs = args;
    guardStarted = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    guardActive = true;
    previousHandler = qInstallMessageHandler(guardHandler);
#ifdef _WIN32
    if (!dialogHook) dialogHook = SetWindowsHookExW(WH_CBT, noDialogDuringStart, nullptr, GetCurrentThreadId());
#endif
}

void reportStartupFailure(const QString& text) { writeStartupMarker(text); }

void endStartupGuard() {
    guardActive = false;
#ifdef _WIN32
    if (dialogHook) UnhookWindowsHookEx(dialogHook);
    dialogHook = nullptr;
#endif
}

QString startDataDir(int argc, char** argv, bool profile) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--data-dir") return QString::fromLocal8Bit(argv[i + 1]);
    if (!profile || argc < 1) return {};
    const QString appDir = QFileInfo(QString::fromLocal8Bit(argv[0])).absolutePath();
    return storageLayout(appDir, QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation),
                         QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
        .dataDir;
}

QStringList startArgs(int argc, char** argv) {
    QStringList out;
    for (int i = 1; i < argc; ++i) out << QString::fromLocal8Bit(argv[i]);
    return out;
}

}
