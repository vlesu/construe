// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include <QObject>
#include <QString>
#include <QTimer>

#include <atomic>
#include <functional>
#include <thread>

namespace construe::app {

inline constexpr int HANG_LIMIT_S = 20;
inline constexpr int BUSY_STUCK_S = 300;

class CONSTRUE_APP_SERVICE_API HangWatchdog : public QObject {
public:
    HangWatchdog(const QString& dataDir, int limitMs, QObject* parent = nullptr);
    ~HangWatchdog() override;
    std::function<void()> onHangEnded;
    int hangs() const { return hangs_.load(); }

private:
    void beat();
    void watch();

    QString dataDir_;
    int limitMs_;
    QTimer timer_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<long long> lastBeat_{0};
    std::atomic<bool> recorded_{false};
    std::atomic<int> hangs_{0};
    qint64 pid_ = 0;
    QString started_, version_;
};

CONSTRUE_APP_SERVICE_API void setBusyStuckLimitForTest(int ms);

CONSTRUE_APP_SERVICE_API bool writeThreadDump(const QString& path);
CONSTRUE_APP_SERVICE_API void rememberInterfaceThread();

}
