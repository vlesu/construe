// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QToolButton>

namespace construe::app {

inline const QString FLIP_GLYPH = QString::fromUtf8("⇅");

class CONSTRUE_APP_WIDGETS_API FlipButton : public QToolButton {
    Q_OBJECT
public:
    explicit FlipButton(const QString& objectName, const QString& tip = {}, QWidget* parent = nullptr);
};

}
