// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_editor.h"

#include "app_widgets/theme.h"

#include <QPainter>
#include <QPainterPath>

namespace construe::app {

void SketchEditor::setImportPreview(std::vector<std::vector<Point2>> polylines) {
    importPreview_ = std::move(polylines);
    view_.update();
}

void SketchEditor::paintImportPreview(QPainter& p) const {
    if (importPreview_.empty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(COLOR_SNAP.color);
    pen.setWidthF(1.5);
    pen.setStyle(Qt::DashLine);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    for (const auto& line : importPreview_) {
        if (line.size() == 1) {
            p.drawEllipse(toScreen(line[0]), 2.0, 2.0);
            continue;
        }
        QPainterPath path;
        for (size_t i = 0; i < line.size(); ++i) {
            const QPointF q = toScreen(line[i]);
            if (i == 0) path.moveTo(q);
            else path.lineTo(q);
        }
        p.drawPath(path);
    }
    p.restore();
}

}
