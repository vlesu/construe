// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QObject>
#include <QString>
#include <QWidget>

#include <functional>

namespace construe::app {

class DeleteSource {
public:
    virtual ~DeleteSource() = default;
    virtual bool canDelete() const = 0;
    virtual void deleteSelection() = 0;
    virtual QString deleteRefusal() const { return {}; }
};

CONSTRUE_APP_WIDGETS_API void bindDeleteKey(QWidget* w, DeleteSource* source, std::function<void(const QString&)> refused);

CONSTRUE_APP_WIDGETS_API void runDelete(DeleteSource& source, const std::function<void(const QString&)>& refused);

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API DeleteActions {
public:
    virtual ~DeleteActions();
    virtual bool canDelete() const = 0;
    virtual void deleteSelection() = 0;
    virtual QString deleteRefusal() const = 0;
};
CONSTRUE_APP_WIDGETS_API std::unique_ptr<DeleteActions> createDeleteActions(std::function<bool()> can, std::function<void()> del, std::function<QString()> why = {});

}
