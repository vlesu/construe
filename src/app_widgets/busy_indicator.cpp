// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/busy_indicator.h"

#include "app_widgets/theme.h"
#include "app_widgets/ui_clock.h"
#include "base_util/thread.h"

#include <QCoreApplication>
#include <QPainter>
#include <QThread>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace construe::app {

namespace {

std::vector<BusyIndicator*>& indicators() {
    static std::vector<BusyIndicator*> v;
    return v;
}
int g_scopes = 0;
int g_runDelayMs = 0;
int g_runShown = 0;
bool g_inRun = false;
bool g_runSawStripe = false;
std::vector<std::string> g_shownRuns;
std::vector<BusyTask*> g_tasks;
BusyMarkHook g_markHook = nullptr;

bool inInterfaceThread() { return QCoreApplication::instance() && QThread::currentThread() == QCoreApplication::instance()->thread(); }

}

bool BusyDelay::update(bool busy, qint64 nowMs) {
    if (!busy) {
        since_ = -1;
        shown_ = false;
        return false;
    }
    if (since_ < 0) since_ = nowMs;
    shown_ = nowMs - since_ >= delayMs_;
    return shown_;
}

BusyBar::BusyBar(QWidget* parent) : QWidget(parent) {
    setObjectName("busyBar");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFixedHeight(BUSY_BAR_H);
    startMs_ = UiClock::nowMs();
}

void BusyBar::start() { startMs_ = UiClock::nowMs(); }

double BusyBar::segmentStart(qint64 elapsedMs) {
    const double phase = double(elapsedMs % BUSY_PERIOD_MS) / BUSY_PERIOD_MS;
    return -BUSY_SEGMENT_FRACTION + phase * (1 + BUSY_SEGMENT_FRACTION);
}

void BusyBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    QColor track = COLOR_INFO.color;
    track.setAlpha(BUSY_TRACK_ALPHA);
    p.fillRect(rect(), track);
    const double x0 = segmentStart(UiClock::nowMs() - startMs_) * width();
    p.fillRect(QRectF(x0, 0, BUSY_SEGMENT_FRACTION * width(), height()), COLOR_INFO.color);
}

BusyIndicator::BusyIndicator(QWidget* host, std::function<bool()> busy)
    : QObject(host), host_(host), busy_(std::move(busy)), bar_(new BusyBar(host)), delay_(BUSY_SHOW_DELAY_MS) {
    bar_->hide();
    timer_.setInterval(BUSY_POLL_MS);
    connect(&timer_, &QTimer::timeout, this, &BusyIndicator::poll);
    timer_.start();
    clockListener_ = UiClock::addListener([this] { poll(); });
    indicators().push_back(this);
}

BusyIndicator::~BusyIndicator() {
    UiClock::removeListener(clockListener_);
    auto& v = indicators();
    v.erase(std::remove(v.begin(), v.end(), this), v.end());
}

void BusyIndicator::relayout() {
    bar_->setGeometry(0, 0, host_->width(), BUSY_BAR_H);
    bar_->raise();
}

void BusyIndicator::poll() {
    const bool was = delay_.shown();
    const bool working = g_scopes > 0 || !g_tasks.empty() || (busy_ && busy_());
    const bool show = delay_.update(working, UiClock::nowMs());
    if (!working) ++idlePolls_;
    if (show && !was) {
        ++shownCount_;
        relayout();
        bar_->start();
        bar_->show();
        timer_.setInterval(BUSY_FRAME_MS);
    } else if (!show && was) {
        bar_->hide();
        timer_.setInterval(BUSY_POLL_MS);
    }
    if (show) bar_->update();
    if (show && g_inRun) g_runSawStripe = true;
    if (show)
        for (BusyTask* t : g_tasks) t->sawStripe_ = true;
}

namespace {

void mark(BusyMark m) {
    if (g_markHook && inInterfaceThread()) g_markHook(m);
}

}

BusyScope::BusyScope() {
    ++g_scopes;
    mark(BusyMark::Stage);
}

BusyScope::~BusyScope() {
    --g_scopes;
    mark(g_scopes > 0 ? BusyMark::Stage : BusyMark::End);
}

void setBusyMarkHook(BusyMarkHook hook) { g_markHook = hook; }

void BusyIndicator::tick() {
    if (g_scopes <= 0 || !inInterfaceThread()) return;
    if (g_markHook) g_markHook(BusyMark::Tick);
    const qint64 now = UiClock::nowMs();
    const auto all = indicators();
    for (BusyIndicator* b : all) {
        if (b->lastTick_ >= 0 && now - b->lastTick_ < BUSY_FRAME_MS) continue;
        b->lastTick_ = now;
        b->poll();
        if (b->delay_.shown()) b->bar_->repaint();
    }
}

void BusyIndicator::run(const std::function<void()>& fn, const char* what) {
    if (indicators().empty() || !inInterfaceThread() || g_inRun) {
        fn();
        return;
    }
    const Scope scope;
    std::mutex m;
    std::condition_variable cv;
    bool done = false;
    std::exception_ptr error;
    const int delay = g_runDelayMs;
    g_inRun = true;
    g_runSawStripe = false;
    WorkerThread worker([&] {
        try {
            if (delay > 0) std::this_thread::sleep_for(std::chrono::milliseconds(delay));
            fn();
        } catch (...) {
            error = std::current_exception();
        }
        {
            const std::lock_guard lk(m);
            done = true;
        }
        cv.notify_one();
    });
    {
        std::unique_lock lk(m);
        while (!done) {
            cv.wait_for(lk, std::chrono::milliseconds(BUSY_FRAME_MS));
            if (done) break;
            lk.unlock();
            tick();
            lk.lock();
        }
    }
    worker.join();
    g_inRun = false;
    if (g_runSawStripe) {
        ++g_runShown;
        if (what) g_shownRuns.emplace_back(what);
    }
    if (error) std::rethrow_exception(error);
}

BusyTask::BusyTask(std::function<void()> fn, const char* what, int limitMs, QObject* context, std::function<void()> finished)
    : what_(what), finished_(std::move(finished)), context_(context) {
    if (indicators().empty() || !inInterfaceThread()) {
        fn();
        ended_ = true;
        return;
    }
    const BusyScope scope;
    const int delay = g_runDelayMs;
    worker_ = WorkerThread([this, fn = std::move(fn), delay] {
        std::exception_ptr error;
        try {
            if (delay > 0) std::this_thread::sleep_for(std::chrono::milliseconds(delay));
            fn();
        } catch (...) {
            error = std::current_exception();
        }
        const std::lock_guard lk(mu_);
        error_ = error;
        done_ = true;
        cv_.notify_all();
        if (detached_ && context_)
            QMetaObject::invokeMethod(context_, [this, alive = alive_] {
                if (!*alive) return;
                end();
                const auto f = finished_;
                if (f) f();
            }, Qt::QueuedConnection);
    });
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(limitMs, 0));
    std::unique_lock lk(mu_);
    while (!done_ && std::chrono::steady_clock::now() < until) {
        cv_.wait_until(lk, std::min(until, std::chrono::steady_clock::now() + std::chrono::milliseconds(BUSY_FRAME_MS)));
        if (done_) break;
        lk.unlock();
        BusyIndicator::tick();
        lk.lock();
        for (BusyIndicator* b : indicators())
            if (b->delay_.shown()) sawStripe_ = true;
    }
    if (done_) {
        lk.unlock();
        end();
        return;
    }
    detached_ = true;
    g_tasks.push_back(this);
}

BusyTask::~BusyTask() {
    *alive_ = false;
    if (worker_.joinable()) worker_.join();
    std::erase(g_tasks, this);
}

void BusyTask::end() {
    if (worker_.joinable()) worker_.join();
    std::erase(g_tasks, this);
    ended_ = true;
    if (sawStripe_) {
        ++g_runShown;
        if (what_) g_shownRuns.emplace_back(what_);
    }
    if (error_) std::rethrow_exception(error_);
}

void BusyIndicator::setRunDelayForTest(int ms) { g_runDelayMs = ms; }

int BusyIndicator::runShownCount() { return g_runShown; }

std::vector<std::string> BusyIndicator::shownRunsForTest() { return g_shownRuns; }
void BusyIndicator::clearShownRunsForTest() { g_shownRuns.clear(); }

void busyRunCall(const std::function<void()>& fn, const char* what) { BusyIndicator::run(fn, what); }

void busyTick() { BusyIndicator::tick(); }

}

namespace construe::app_widgets {

bool busyTasksRunning() { return !app::g_tasks.empty(); }

}
