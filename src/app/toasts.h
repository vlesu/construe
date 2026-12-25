// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app/app_export.h"

#include <QString>

class QWidget;

namespace construe::app {

enum class ToastKind { Info, Warning, Error };
CONSTRUE_APP_API int toastDurationMs(ToastKind kind);
CONSTRUE_APP_API QString toastIcon(ToastKind kind);

struct ToastView {
    QString text, title;
    ToastKind kind = ToastKind::Info;
    int remainingMs = 0;
    bool paused = false;
    QWidget* frame = nullptr;
};

}
