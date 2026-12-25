// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/delete_source.h"

#include "app_widgets/keys.h"

#include <QEvent>
#include <QKeyEvent>

namespace construe::app {

namespace {

class DeleteKeyFilter : public QObject {
public:
    DeleteKeyFilter(QWidget* w, DeleteSource* s, std::function<void(const QString&)> refused)
        : QObject(w), source_(s), refused_(std::move(refused)) {}

protected:
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() != QEvent::KeyPress || !isDeleteKey(static_cast<QKeyEvent*>(e))) return false;
        runDelete(*source_, refused_);
        return true;
    }

private:
    DeleteSource* source_;
    std::function<void(const QString&)> refused_;
};

}

void runDelete(DeleteSource& source, const std::function<void(const QString&)>& refused) {
    if (source.canDelete()) {
        source.deleteSelection();
        return;
    }
    if (const QString why = source.deleteRefusal(); !why.isEmpty() && refused) refused(why);
}

void bindDeleteKey(QWidget* w, DeleteSource* source, std::function<void(const QString&)> refused) {
    if (!w || !source) return;
    w->installEventFilter(new DeleteKeyFilter(w, source, std::move(refused)));
}

}
