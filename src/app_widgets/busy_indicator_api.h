// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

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

class CONSTRUE_APP_WIDGETS_API BusyScope {
public:
    BusyScope();
    ~BusyScope();
    BusyScope(const BusyScope&) = delete;
    BusyScope& operator=(const BusyScope&) = delete;
};

CONSTRUE_APP_WIDGETS_API void busyRunCall(const std::function<void()>& fn, const char* what);

template <class F>
auto busyRun(const char* what, F&& fn) -> std::invoke_result_t<F&> {
    using R = std::invoke_result_t<F&>;
    if constexpr (std::is_void_v<R>) {
        busyRunCall([&] { fn(); }, what);
    } else {
        std::optional<R> r;
        busyRunCall([&] { r.emplace(fn()); }, what);
        return std::move(*r);
    }
}
template <class F>
auto busyRun(F&& fn) -> std::invoke_result_t<F&> {
    return busyRun(nullptr, std::forward<F>(fn));
}

CONSTRUE_APP_WIDGETS_API void busyTick();

enum class BusyMark { Stage, Tick, End };
using BusyMarkHook = void (*)(BusyMark mark);
CONSTRUE_APP_WIDGETS_API void setBusyMarkHook(BusyMarkHook hook);

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API BusyDelay {
public:
    virtual ~BusyDelay();
    virtual bool update(bool busy, qint64 nowMs) = 0;
    virtual bool shown() const = 0;
};
CONSTRUE_APP_WIDGETS_API std::unique_ptr<BusyDelay> createBusyDelay(qint64 delayMs);

class CONSTRUE_APP_WIDGETS_API BusyBar {
public:
    virtual ~BusyBar();
    virtual QWidget* widget() = 0;
    virtual void start() = 0;
    static double segmentStart(qint64 elapsedMs);
};
CONSTRUE_APP_WIDGETS_API BusyBar* createBusyBar(QWidget* parent);

class CONSTRUE_APP_WIDGETS_API BusyIndicator {
public:
    virtual ~BusyIndicator();
    virtual QObject* object() = 0;
    virtual BusyBar* bar() const = 0;
    virtual int shownCount() const = 0;
    virtual int idlePolls() const = 0;
    virtual void relayout() = 0;
    static void tick();
    static void run(const std::function<void()>& fn, const char* what = nullptr);
    static void setRunDelayForTest(int ms);
    static int runShownCount();
    static std::vector<std::string> shownRunsForTest();
    static void clearShownRunsForTest();
};
CONSTRUE_APP_WIDGETS_API BusyIndicator* createBusyIndicator(QWidget* host, std::function<bool()> busy);

class CONSTRUE_APP_WIDGETS_API BusyTask {
public:
    virtual ~BusyTask();
    virtual bool ended() const = 0;
};
CONSTRUE_APP_WIDGETS_API bool busyTasksRunning();
CONSTRUE_APP_WIDGETS_API std::unique_ptr<BusyTask> createBusyTask(std::function<void()> fn, const char* what, int limitMs, QObject* context, std::function<void()> finished);

}
