// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"

#include <QString>

#include <functional>

class QWidget;

namespace construe::app {

class LongOperation {
public:
    static bool run(QWidget* parent, const QString& title, const std::function<void(const Cancel*)>& work);
    static void setHoldForTest(bool hold);
    static void releaseForTest();
};

}
