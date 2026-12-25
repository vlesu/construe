// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.
#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QAction>
#include <QMenu>
#include <QObject>

#include <utility>

namespace construe::app {

CONSTRUE_APP_WIDGETS_API QAction* addCommandItem(QMenu& menu, const char* object, int variant = 0);

template <class F>
QAction* addCommandItem(QMenu& menu, const char* object, F&& fn, int variant = 0) {
    QAction* a = addCommandItem(menu, object, variant);
    QObject::connect(a, &QAction::triggered, &menu, std::forward<F>(fn));
    return a;
}

template <class F>
QAction* addCommandItem(QMenu& menu, const char* object, int variant, F&& fn) {
    return addCommandItem(menu, object, std::forward<F>(fn), variant);
}

CONSTRUE_APP_WIDGETS_API void setFromFileHint(QAction* a, bool hasPath);

CONSTRUE_APP_WIDGETS_API QAction* addReplaceFromFileItem(QMenu& menu, bool hasPath);

}
