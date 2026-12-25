// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QMargins>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>

#include <optional>
#include <vector>

namespace construe::app {

struct WindowPlacement {
    QPoint pos;
    QSize size;
    QSize minimum;
    bool maximized = false;
};

WindowPlacement initialWindowPlacement(const QRect& available, const QSize& defaultSize, const QSize& minimumSize,
                                       const QMargins& frame);

struct SavedWindowGeometry {
    QRect rect;
    bool maximized = false;
    bool operator==(const SavedWindowGeometry&) const = default;
};

QString windowGeometryText(const SavedWindowGeometry& g);
std::optional<SavedWindowGeometry> parseWindowGeometry(const QString& text);

WindowPlacement restoredWindowPlacement(const SavedWindowGeometry& saved, const std::vector<QRect>& screens, const QRect& primary,
                                        const QSize& minimumSize, const QMargins& frame, const std::vector<QPoint>& occupied = {});

std::vector<QRect> availableScreenAreas();

}
