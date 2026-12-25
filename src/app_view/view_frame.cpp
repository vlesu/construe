// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/view_frame.h"

#include "app_view/view.h"

#include <QPainter>

#include <cmath>

namespace construe::app {

QImage renderFrame(View& view, int width, int height) {
    if (width <= 0 || height <= 0) return {};
    const double dpr = view.devicePixelRatioF() > 0 ? view.devicePixelRatioF() : 1.0;
    const QSize before = view.size();
    const QSize want(int(std::lround(width / dpr)), int(std::lround(height / dpr)));
    const bool resize = want != before;
    if (resize) view.resize(want);
    QImage img = view.grabFramebuffer();
    if (resize) view.resize(before);
    if (img.isNull()) return {};
    img = img.convertToFormat(QImage::Format_RGBA8888);
    if (img.width() != width || img.height() != height)
        img = img.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    img.setDevicePixelRatio(1);
    return img;
}

}
