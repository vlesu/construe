// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/busy_indicator_api.h"
#include "base_util/thread.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <functional>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace construe::app {

class BusyDelay : public app_widgets::BusyDelay {
public:
    explicit BusyDelay(qint64 delayMs) : delayMs_(delayMs) {}
    bool update(bool busy, qint64 nowMs);
    bool shown() const { return shown_; }

private:
    qint64 delayMs_;
    qint64 since_ = -1;
    bool shown_ = false;
};

class BusyBar : public QWidget, public app_widgets::BusyBar {
public:
    QWidget* widget() override { return this; }
    explicit BusyBar(QWidget* parent);
    void start();
    static double segmentStart(qint64 elapsedMs);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    qint64 startMs_ = 0;
};

class BusyIndicator : public QObject, public app_widgets::BusyIndicator {
public:
    QObject* object() override { return this; }
    BusyIndicator(QWidget* host, std::function<bool()> busy);
    ~BusyIndicator() override;
    BusyBar* bar() const { return bar_; }
    int shownCount() const { return shownCount_; }
    int idlePolls() const { return idlePolls_; }
    void relayout();

    using Scope = BusyScope;

    static void tick();

    static void run(const std::function<void()>& fn, const char* what = nullptr);
    static void setRunDelayForTest(int ms);
    static int runShownCount();
    static std::vector<std::string> shownRunsForTest();
    static void clearShownRunsForTest();

private:
    void poll();

    QWidget* host_;
    std::function<bool()> busy_;
    BusyBar* bar_;
    QTimer timer_;
    int clockListener_ = 0;
    BusyDelay delay_;
    qint64 lastTick_ = -1;
    int shownCount_ = 0;
    int idlePolls_ = 0;
    friend class BusyTask;
};

class BusyTask : public app_widgets::BusyTask {
public:
    BusyTask(std::function<void()> fn, const char* what, int limitMs, QObject* context, std::function<void()> finished);
    ~BusyTask();
    BusyTask(const BusyTask&) = delete;
    BusyTask& operator=(const BusyTask&) = delete;
    bool ended() const { return ended_; }

private:
    void end();

    const char* what_;
    std::mutex mu_;
    std::condition_variable cv_;
    bool done_ = false, detached_ = false;
    bool ended_ = false;
    bool sawStripe_ = false;
    std::exception_ptr error_;
    std::function<void()> finished_;
    QObject* context_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    WorkerThread worker_;
    friend class BusyIndicator;
};

}
