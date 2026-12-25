// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/flip_button.h"

#include "app_widgets/messages.h"

namespace construe::app {

FlipButton::FlipButton(const QString& objectName, const QString& tip, QWidget* parent) : QToolButton(parent) {
    setObjectName(objectName);
    setText(FLIP_GLYPH);
    setToolTip(tip.isEmpty() ? QString(txt("ui.common.flip")) : tip);
    setCheckable(true);
}

}
