// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/agent_sheet.h"

#include "api_drawing/drawings.h"
#include "app_drawing/sheet_output.h"

#include <QPainter>
#include <QPointF>

#include <algorithm>

namespace construe::app {

Result<QImage> sheetImage(api::Session& s, const std::string& sheet, int w, int h) {
    auto g = api_drawing::drawingsOf(s).sheetGraphics(sheet);
    if (!g) return g.error();
    QImage img(w, h, QImage::Format_ARGB32);
    img.fill(Qt::white);
    if (g->width > 0 && g->height > 0) {
        const double px = std::min(w / g->width, h / g->height);
        const QPointF origin((w - g->width * px) / 2, (h + g->height * px) / 2);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        app_drawing::paintSheet(p, *g, px, origin.x(), origin.y());
    }
    return img;
}

}
