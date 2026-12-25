// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/ui_clock.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <map>
#include <vector>

namespace construe::app {

namespace {

struct State {
    QElapsedTimer wall;
    bool manual = false;
    qint64 offset = 0;
    qint64 manualNow = 0;
    int nextId = 1;
    std::map<int, std::function<void()>> listeners;
    struct Due {
        qint64 at;
        QPointer<QObject> context;
        std::function<void()> fn;
    };
    std::vector<Due> due;
    State() { wall.start(); }
};

State& st() {
    static State s;
    return s;
}

}

qint64 UiClock::nowMs() {
    State& s = st();
    return s.manual ? s.manualNow : s.wall.elapsed() + s.offset;
}

void UiClock::setManualForTest(bool manual) {
    State& s = st();
    if (manual == s.manual) return;
    if (manual) {
        s.manualNow = s.wall.elapsed() + s.offset;
    } else {
        s.offset = s.manualNow - s.wall.elapsed();
        if (s.offset < 0) s.offset = 0;
        auto due = std::move(s.due);
        s.due.clear();
        for (auto& d : due)
            if (d.context) QTimer::singleShot(int(std::max<qint64>(0, d.at - s.manualNow)), d.context.data(), std::move(d.fn));
    }
    s.manual = manual;
}

void UiClock::singleShot(int ms, QObject* context, std::function<void()> fn) {
    State& s = st();
    if (!s.manual) {
        QTimer::singleShot(ms, context, std::move(fn));
        return;
    }
    s.due.push_back({s.manualNow + std::max(0, ms), QPointer<QObject>(context), std::move(fn)});
}

bool UiClock::manualForTest() { return st().manual; }

void UiClock::advanceForTest(qint64 ms) {
    State& s = st();
    if (!s.manual || ms <= 0) return;
    s.manualNow += ms;
    for (;;) {
        auto it = std::min_element(s.due.begin(), s.due.end(), [](const auto& a, const auto& b) { return a.at < b.at; });
        if (it == s.due.end() || it->at > s.manualNow) break;
        State::Due d = std::move(*it);
        s.due.erase(it);
        if (d.context) d.fn();
    }
    const auto listeners = s.listeners;
    for (const auto& [id, fn] : listeners) fn();
}

int UiClock::addListener(std::function<void()> fn) {
    State& s = st();
    const int id = s.nextId++;
    s.listeners[id] = std::move(fn);
    return id;
}

void UiClock::removeListener(int id) { st().listeners.erase(id); }

}
