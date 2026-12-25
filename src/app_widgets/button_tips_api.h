// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QBasicTimer>
#include <QElapsedTimer>
#include <QObject>
#include <QPoint>
#include <QPointer>

class QAbstractButton;

namespace construe::app {

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API ButtonTips {
public:
    virtual ~ButtonTips();
    virtual QObject* object() = 0;
    static void install();
};

}
