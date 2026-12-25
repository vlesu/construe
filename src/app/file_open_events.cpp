// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/file_open_events.h"

#include <QCoreApplication>
#include <QFileOpenEvent>

namespace construe::app {

FileOpenEvents::FileOpenEvents(std::function<void(const QString&)> open, QObject* parent)
    : QObject(parent), open_(std::move(open)) {
    if (auto* app = QCoreApplication::instance()) app->installEventFilter(this);
}

bool FileOpenEvents::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::FileOpen) {
        const QString path = static_cast<QFileOpenEvent*>(event)->file();
        if (!path.isEmpty() && open_) {
            open_(path);
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

}
