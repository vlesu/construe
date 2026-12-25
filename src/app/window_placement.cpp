// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/window_placement.h"

#include "app_widgets/theme.h"

#include <QGuiApplication>
#include <QScreen>
#include <QStringList>

#include <algorithm>
#include <cstdlib>

namespace construe::app {

WindowPlacement initialWindowPlacement(const QRect& available, const QSize& defaultSize, const QSize& minimumSize,
                                       const QMargins& frame) {
    WindowPlacement p;
    const int frameW = frame.left() + frame.right(), frameH = frame.top() + frame.bottom();
    const QSize room(std::max(1, available.width() - frameW), std::max(1, available.height() - frameH));
    p.minimum = minimumSize.boundedTo(room);
    if (defaultSize.width() <= room.width() && defaultSize.height() <= room.height()) {
        p.size = defaultSize;
        p.pos = QPoint(available.x() + (available.width() - (defaultSize.width() + frameW)) / 2,
                       available.y() + (available.height() - (defaultSize.height() + frameH)) / 2);
        return p;
    }
    p.maximized = true;
    p.size = room;
    p.pos = available.topLeft();
    return p;
}

QString windowGeometryText(const SavedWindowGeometry& g) {
    return QString("%1,%2,%3,%4,%5").arg(g.rect.x()).arg(g.rect.y()).arg(g.rect.width()).arg(g.rect.height()).arg(g.maximized ? 1 : 0);
}

std::optional<SavedWindowGeometry> parseWindowGeometry(const QString& text) {
    const QStringList parts = text.split(',');
    if (parts.size() != 5) return std::nullopt;
    int v[5];
    for (int i = 0; i < 5; ++i) {
        bool ok = false;
        v[i] = parts[i].trimmed().toInt(&ok);
        if (!ok) return std::nullopt;
    }
    if (v[2] <= 0 || v[3] <= 0 || (v[4] != 0 && v[4] != 1)) return std::nullopt;
    return SavedWindowGeometry{QRect(v[0], v[1], v[2], v[3]), v[4] == 1};
}

namespace {
long long intersectionArea(const QRect& a, const QRect& b) {
    const QRect i = a.intersected(b);
    return i.isEmpty() ? 0 : static_cast<long long>(i.width()) * i.height();
}

QPoint inside(QPoint pos, const QSize& framed, const QRect& area) {
    pos.setX(std::max(area.left(), std::min(pos.x(), area.left() + area.width() - framed.width())));
    pos.setY(std::max(area.top(), std::min(pos.y(), area.top() + area.height() - framed.height())));
    return pos;
}
}

WindowPlacement restoredWindowPlacement(const SavedWindowGeometry& saved, const std::vector<QRect>& screens, const QRect& primary,
                                        const QSize& minimumSize, const QMargins& frame, const std::vector<QPoint>& occupied) {
    const int frameW = frame.left() + frame.right(), frameH = frame.top() + frame.bottom();
    const QRect framed(saved.rect.topLeft(), saved.rect.size() + QSize(frameW, frameH));
    QRect area = primary;
    long long best = 0;
    for (const QRect& s : screens)
        if (const long long a = intersectionArea(framed, s); a > best) {
            best = a;
            area = s;
        }
    WindowPlacement p;
    const QSize room(std::max(1, area.width() - frameW), std::max(1, area.height() - frameH));
    p.minimum = minimumSize.boundedTo(room);
    p.size = saved.rect.size().boundedTo(room).expandedTo(p.minimum);
    const QSize outer = p.size + QSize(frameW, frameH);
    p.pos = inside(saved.rect.topLeft(), outer, area);
    const auto taken = [&occupied](const QPoint& at) {
        return std::any_of(occupied.begin(), occupied.end(), [&at](const QPoint& o) {
            return std::abs(o.x() - at.x()) < WINDOW_CASCADE_STEP / 2 && std::abs(o.y() - at.y()) < WINDOW_CASCADE_STEP / 2;
        });
    };
    for (int step = 0; step < 10 && taken(p.pos); ++step)
        p.pos = inside(p.pos + QPoint(WINDOW_CASCADE_STEP, WINDOW_CASCADE_STEP), outer, area);
    p.maximized = saved.maximized;
    return p;
}

std::vector<QRect> availableScreenAreas() {
    std::vector<QRect> out;
    for (const QScreen* s : QGuiApplication::screens()) out.push_back(s->availableGeometry());
    return out;
}

}
