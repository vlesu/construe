// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QObject>
#include <QtGlobal>

#include <functional>

namespace construe::app {

class CONSTRUE_APP_WIDGETS_API UiClock {
public:
    static qint64 nowMs();
    static void setManualForTest(bool manual);
    static bool manualForTest();
    static void advanceForTest(qint64 ms);
    static void singleShot(int ms, QObject* context, std::function<void()> fn);
    static int addListener(std::function<void()> fn);
    static void removeListener(int id);
};

}
