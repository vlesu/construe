// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/session_log_api.h"
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <deque>
#include <functional>

namespace construe::app {

class ActionTrace : public app_widgets::ActionTrace {
public:
    using Clock = ActionTraceClock;
    ActionTrace();
    void setClock(Clock clock);
    int64_t now() const;
    void add(const QString& text);
    QStringList lines() const;
    QByteArray text() const;
    int size() const;
    void clear();

private:
    void prune(int64_t now) const;
    struct Record {
        int64_t at;
        QString text;
    };
    mutable std::deque<Record> records_;
    Clock clock_;
};

ActionTrace& actionTrace();

}
