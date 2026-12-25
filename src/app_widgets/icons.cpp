// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/icons.h"

#include "app_widgets/theme.h"

#include <QFile>
#include <QFont>
#include <QImage>
#include <QIconEngine>
#include <QApplication>
#include <QStyle>
#include <QStyleOption>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <tuple>

namespace construe::app {

QIcon appIcon() {
    QIcon icon;
    for (int s : APP_ICON_SIZES) {
        const QString path = QString(":/appicon/construe-%1.png").arg(s);
        if (QFile::exists(path)) icon.addFile(path, QSize(s, s));
    }
    return icon;
}

namespace {

using Draw = std::function<void(QPainter&, const QPen& ink, const QPen& accent)>;

QPixmap render(const Draw& draw, int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.scale(size / 24.0, size / 24.0);
    QPen ink(COLOR_ICON.color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    QPen accent(COLOR_ICON_ACCENT.color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setBrush(Qt::NoBrush);
    draw(p, ink, accent);
    return pm;
}

class ThemeIconEngine : public QIconEngine {
public:
    explicit ThemeIconEngine(Draw d) : draw_(std::move(d)) {}
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State) override {
        QPixmap pm = render(draw_, std::max(1, std::min(size.width(), size.height())));
        if (mode == QIcon::Disabled && qApp) {
            QStyleOption opt;
            opt.palette = QApplication::palette();
            if (const QPixmap g = QApplication::style()->generatedIconPixmap(mode, pm, &opt); !g.isNull()) return g;
        }
        return pm;
    }
    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        QPixmap pm = pixmap(size * scale, mode, state);
        pm.setDevicePixelRatio(scale);
        return pm;
    }
    void paint(QPainter* p, const QRect& rect, QIcon::Mode mode, QIcon::State state) override {
        const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : 1.0;
        p->drawPixmap(rect, scaledPixmap(rect.size(), mode, state, dpr));
    }
    QSize actualSize(const QSize& size, QIcon::Mode, QIcon::State) override {
        const int s = std::min(size.width(), size.height());
        return {s, s};
    }
    QList<QSize> availableSizes(QIcon::Mode, QIcon::State) override {
        return {QSize(RIBBON_ICON_PX, RIBBON_ICON_PX), QSize(RIBBON_ICON_PX * 2, RIBBON_ICON_PX * 2)};
    }
    QIconEngine* clone() const override { return new ThemeIconEngine(draw_); }
    QString key() const override { return QStringLiteral("construeTheme"); }
    bool isNull() override { return false; }

private:
    Draw draw_;
};

QIcon themeIcon(const Draw& d) { return QIcon(new ThemeIconEngine(d)); }

void dot(QPainter& p, const QPen& pen, QPointF c, double r = 1.6) {
    p.setPen(Qt::NoPen);
    p.setBrush(pen.color());
    p.drawEllipse(c, r, r);
    p.setBrush(Qt::NoBrush);
}

void styleCube(QPainter& p, const QPen& ink, const QColor* fill, bool edges, int hidden) {
    const QPolygonF top{{12, 3}, {20, 7}, {12, 11}, {4, 7}}, left{{4, 7}, {12, 11}, {12, 20}, {4, 16}},
        right{{12, 11}, {20, 7}, {20, 16}, {12, 20}};
    if (hidden) {
        QPen h = ink;
        h.setWidthF(1.0);
        if (hidden == 1) h.setStyle(Qt::DashLine);
        p.setPen(h);
        p.drawLine(QPointF(12, 12), QPointF(4, 16)), p.drawLine(QPointF(12, 12), QPointF(20, 16)), p.drawLine(QPointF(12, 12), QPointF(12, 3));
    }
    p.setPen(edges ? ink : QPen(Qt::NoPen));
    for (const auto* f : {&top, &left, &right}) {
        if (fill) p.setBrush(f == &top ? fill->lighter(115) : f == &left ? *fill : fill->darker(115));
        p.drawPolygon(*f);
    }
    p.setBrush(Qt::NoBrush);
}

QPolygonF solidBlock(QPainter& p, const QPen& edge, double cx, double top, double a, double h, int alpha = 255) {
    const double b = a / 2;
    const QPolygonF up{{cx, top}, {cx + a, top + b}, {cx, top + 2 * b}, {cx - a, top + b}},
        left{{cx - a, top + b}, {cx, top + 2 * b}, {cx, top + 2 * b + h}, {cx - a, top + b + h}},
        right{{cx, top + 2 * b}, {cx + a, top + b}, {cx + a, top + b + h}, {cx, top + 2 * b + h}};
    QColor c = COLOR_ICON_SOLID.color;
    c.setAlpha(alpha);
    QPen pen = edge;
    pen.setWidthF(std::min(edge.widthF(), a < 6 ? 1.1 : 1.3));
    p.setPen(pen);
    for (const auto* f : {&up, &left, &right}) {
        p.setBrush(f == &up ? c.lighter(125) : f == &left ? c : c.darker(125));
        p.drawPolygon(*f);
    }
    p.setBrush(Qt::NoBrush);
    return QPolygonF{{cx, top}, {cx + a, top + b}, {cx + a, top + b + h}, {cx, top + 2 * b + h}, {cx - a, top + b + h}, {cx - a, top + b}};
}

void plusMark(QPainter& p, const QPen& ac) {
    QPen plus = ac;
    plus.setWidthF(2.2);
    p.setPen(plus);
    p.drawLine(QPointF(19, 15), QPointF(19, 23)), p.drawLine(QPointF(15, 19), QPointF(23, 19));
}

const std::map<QString, Draw>& drawers() {
    static const std::map<QString, Draw> m = {
        {"style_shadedEdges", [](QPainter& p, const QPen& ink, const QPen&) {
             const QColor c("#9AA6B2");
             styleCube(p, ink, &c, true, 0);
         }},
        {"style_shaded", [](QPainter& p, const QPen& ink, const QPen&) {
             const QColor c("#9AA6B2");
             styleCube(p, ink, &c, false, 0);
         }},
        {"style_hiddenRemoved", [](QPainter& p, const QPen& ink, const QPen&) {
             const QColor c(Qt::white);
             styleCube(p, ink, &c, true, 0);
         }},
        {"style_hiddenDashed", [](QPainter& p, const QPen& ink, const QPen&) { styleCube(p, ink, nullptr, true, 1); }},
        {"style_wireframe", [](QPainter& p, const QPen& ink, const QPen&) { styleCube(p, ink, nullptr, true, 2); }},
        {"style_textured", [](QPainter& p, const QPen& ink, const QPen&) {
             const QColor c("#B07A45");
             styleCube(p, ink, &c, true, 0);
             QPen g(QColor("#6E4520"));
             g.setWidthF(0.8);
             p.setPen(g);
             p.drawLine(QPointF(5, 10.5), QPointF(11, 13.5)), p.drawLine(QPointF(5, 13.5), QPointF(11, 16.5));
             p.drawLine(QPointF(13, 13.5), QPointF(19, 10.5)), p.drawLine(QPointF(13, 16.5), QPointF(19, 13.5));
         }},
        {"interference", [](QPainter& p, const QPen& ink, const QPen&) {
             const QPolygonF back = solidBlock(p, ink, 14, 2, 7, 8);
             const QPolygonF front = solidBlock(p, ink, 9, 8, 7, 8);
             QPainterPath a, b;
             a.addPolygon(back), b.addPolygon(front);
             p.setPen(Qt::NoPen);
             p.setBrush(QColor(214, 40, 40, 150));
             p.drawPath(a.intersected(b));
             p.setBrush(Qt::NoBrush);
         }},
        {"clearance", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 6, 7, 4, 10);
             solidBlock(p, ink, 18, 7, 4, 10);
             p.setPen(ac);
             p.drawLine(QPointF(10.5, 14), QPointF(13.5, 14));
             p.drawLine(QPointF(10.5, 12), QPointF(10.5, 16)), p.drawLine(QPointF(13.5, 12), QPointF(13.5, 16));
         }},
        {"elasticElements", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(5, 5), QPointF(19, 5)), p.drawLine(QPointF(5, 21), QPointF(19, 21));
             p.drawPolyline(QPolygonF{{12, 5}, {8, 7}, {16, 10}, {8, 13}, {16, 16}, {8, 19}, {12, 21}});
             p.setPen(ac);
             p.drawLine(QPointF(21, 9), QPointF(21, 17));
             p.drawLine(QPointF(19, 15), QPointF(21, 17)), p.drawLine(QPointF(23, 15), QPointF(21, 17));
         }},
        {"sectionAsm", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.setBrush(COLOR_ICON_SOLID.color);
             p.drawPolygon(QPolygonF{{4, 9}, {10, 6}, {10, 18}, {4, 21}});
             p.setBrush(Qt::NoBrush);
             p.drawLine(QPointF(10, 6), QPointF(14, 8));
             p.setPen(ac);
             p.setBrush(QColor(242, 140, 40, 90));
             p.drawPolygon(QPolygonF{{10, 6}, {20, 11}, {20, 21}, {10, 18}});
             p.setBrush(Qt::NoBrush);
         }},
        {"asmProperties", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 3, 16, 18));
             p.setPen(ac);
             for (int y = 8; y <= 16; y += 4) p.drawLine(QPointF(7, y), QPointF(17, y));
         }},
        {"mate", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 7, 6, 5, 9);
             solidBlock(p, ink, 17, 6, 5, 9);
             p.setPen(ac);
             p.drawLine(QPointF(12, 3), QPointF(12, 22));
         }},
        {"mateScrew", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(9, 2, 6, 20));
             p.setPen(ac);
             for (int y = 5; y <= 17; y += 4) p.drawLine(QPointF(9, y + 2), QPointF(15, y));
             p.setPen(ink);
             p.drawRect(QRectF(4, 10, 16, 5));
         }},
        {"mateCam", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(10, 15), 7, 7);
             p.drawEllipse(QPointF(8, 15), 1, 1);
             p.setPen(ac);
             p.drawRect(QRectF(15, 6, 6, 3));
             p.drawLine(QPointF(18, 2), QPointF(18, 6));
         }},
        {"weld", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 15, 18, 5));
             p.drawRect(QRectF(9, 4, 4, 11));
             p.setPen(ac);
             p.setBrush(ac.color());
             p.drawPolygon(QPolygonF({QPointF(13, 15), QPointF(18, 15), QPointF(13, 10)}));
             p.drawPolygon(QPolygonF({QPointF(9, 15), QPointF(4, 15), QPointF(9, 10)}));
             p.setBrush(Qt::NoBrush);
         }},
        {"assembly", [](QPainter& p, const QPen& ink, const QPen&) {
             solidBlock(p, ink, 15, 2, 6.5, 7);
             solidBlock(p, ink, 9, 9, 6.5, 7);
         }},
        {"newAssembly", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 12, 1, 5.5, 6);
             solidBlock(p, ink, 7, 7, 5.5, 6);
             plusMark(p, ac);
         }},
        {"drawing", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 4, 18, 16));
             p.setPen(ac);
             p.drawRect(QRectF(12, 15, 9, 5));
         }},
        {"newDrawing", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 3, 14, 13));
             p.drawRect(QRectF(10, 12, 7, 4));
             p.setPen(ac);
             p.drawLine(QPointF(19, 15), QPointF(19, 23)), p.drawLine(QPointF(15, 19), QPointF(23, 19));
         }},
        {"specification", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(5, 3, 14, 18));
             p.drawLine(QPointF(9, 3), QPointF(9, 21));
             p.setPen(ac);
             for (double y : {8.0, 12.0, 16.0}) p.drawLine(QPointF(5, y), QPointF(19, y));
         }},
        {"newSpecification", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 3, 13, 15));
             p.drawLine(QPointF(7, 3), QPointF(7, 18));
             for (double y : {7.0, 11.0, 15.0}) p.drawLine(QPointF(3, y), QPointF(16, y));
             p.setPen(ac);
             p.drawLine(QPointF(19, 15), QPointF(19, 23)), p.drawLine(QPointF(15, 19), QPointF(23, 19));
         }},
        {"sheet", [](QPainter& p, const QPen& ink, const QPen&) {
             p.setPen(ink);
             p.drawRect(QRectF(5, 3, 14, 18));
         }},
        {"addSheet", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 2, 12, 16));
             p.setPen(ac);
             p.drawLine(QPointF(19, 15), QPointF(19, 23)), p.drawLine(QPointF(15, 19), QPointF(23, 19));
         }},
        {"titleBlock", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 3, 18, 18));
             p.setPen(ac);
             p.drawRect(QRectF(9, 14, 12, 7));
             p.drawLine(QPointF(9, 17.5), QPointF(21, 17.5)), p.drawLine(QPointF(15, 14), QPointF(15, 21));
         }},
        {"view", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 4, 18, 16));
             p.setPen(ac);
             p.drawRect(QRectF(7, 9, 10, 6));
         }},
        {"baseView", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(2, 3, 20, 18));
             p.setPen(ac);
             p.drawRect(QRectF(6, 8, 12, 8));
             p.drawLine(QPointF(10, 8), QPointF(10, 16));
         }},
        {"projectedView", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 2, 12, 7));
             p.setPen(ac);
             p.drawRect(QRectF(4, 15, 12, 7));
             p.drawLine(QPointF(10, 10), QPointF(10, 14));
             p.drawLine(QPointF(8, 12), QPointF(10, 14)), p.drawLine(QPointF(12, 12), QPointF(10, 14));
         }},
        {"sectionView", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(5, 7, 14, 10));
             p.drawLine(QPointF(8, 17), QPointF(15, 10)), p.drawLine(QPointF(12, 17), QPointF(19, 10));
             p.setPen(ac);
             p.drawLine(QPointF(2, 3), QPointF(2, 21));
             p.drawLine(QPointF(2, 3), QPointF(5, 3)), p.drawLine(QPointF(2, 21), QPointF(5, 21));
             p.drawLine(QPointF(22, 3), QPointF(22, 21));
             p.drawLine(QPointF(22, 3), QPointF(19, 3)), p.drawLine(QPointF(22, 21), QPointF(19, 21));
         }},
        {"steppedSection", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 5, 16, 14));
             p.setPen(ac);
             p.drawLine(QPointF(1, 9), QPointF(12, 9)), p.drawLine(QPointF(12, 9), QPointF(12, 15));
             p.drawLine(QPointF(12, 15), QPointF(23, 15));
         }},
        {"brokenSection", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(12, 12), 9, 9);
             p.setPen(ac);
             p.drawLine(QPointF(1, 12), QPointF(12, 12)), p.drawLine(QPointF(12, 12), QPointF(20, 3));
         }},
        {"localSection", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 4, 18, 16));
             p.setPen(ac);
             QPainterPath w;
             w.moveTo(8, 8);
             w.cubicTo(11, 6, 14, 10, 17, 8);
             w.cubicTo(19, 11, 15, 14, 17, 16);
             w.cubicTo(14, 18, 11, 14, 8, 16);
             w.cubicTo(6, 13, 10, 11, 8, 8);
             p.drawPath(w);
             p.drawLine(QPointF(10, 14), QPointF(14, 10));
         }},
        {"viewBreak", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 8), QPointF(9, 8)), p.drawLine(QPointF(2, 16), QPointF(9, 16)), p.drawLine(QPointF(2, 8), QPointF(2, 16));
             p.drawLine(QPointF(15, 8), QPointF(22, 8)), p.drawLine(QPointF(15, 16), QPointF(22, 16)), p.drawLine(QPointF(22, 8), QPointF(22, 16));
             p.setPen(ac);
             for (double x : {9.0, 15.0}) {
                 QPainterPath w;
                 w.moveTo(x, 5);
                 w.cubicTo(x + 2, 9, x - 2, 15, x, 19);
                 p.drawPath(w);
             }
         }},
        {"auxView", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(3, 20), QPointF(3, 10)), p.drawLine(QPointF(3, 10), QPointF(10, 4)), p.drawLine(QPointF(10, 4), QPointF(14, 4));
             p.drawLine(QPointF(14, 4), QPointF(14, 20)), p.drawLine(QPointF(3, 20), QPointF(14, 20));
             p.setPen(ac);
             p.drawLine(QPointF(21, 15), QPointF(13, 9)), p.drawLine(QPointF(13, 9), QPointF(17, 9.5)), p.drawLine(QPointF(13, 9), QPointF(14.5, 12.5));
         }},
        {"localView", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(12, 12), 4, 4);
             p.drawLine(QPointF(4, 12), QPointF(20, 12));
             p.setPen(ac);
             QPainterPath w;
             w.moveTo(4, 5);
             w.cubicTo(10, 3, 14, 7, 20, 5);
             w.lineTo(20, 19);
             w.cubicTo(14, 21, 10, 17, 4, 19);
             w.closeSubpath();
             p.drawPath(w);
         }},
        {"detailView", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(7, 15), 5, 5);
             p.drawLine(QPointF(10.5, 11.5), QPointF(14, 8)), p.drawLine(QPointF(14, 8), QPointF(20, 8));
             p.setPen(ac);
             p.drawEllipse(QPointF(17, 17), 5, 5);
         }},
        {"drawingDimension", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(4, 22), QPointF(4, 8)), p.drawLine(QPointF(20, 22), QPointF(20, 8));
             p.setPen(ac);
             p.drawLine(QPointF(4, 12), QPointF(20, 12));
             p.drawLine(QPointF(4, 12), QPointF(8, 10)), p.drawLine(QPointF(4, 12), QPointF(8, 14));
             p.drawLine(QPointF(20, 12), QPointF(16, 10)), p.drawLine(QPointF(20, 12), QPointF(16, 14));
             p.drawLine(QPointF(10, 3), QPointF(14, 3)), p.drawLine(QPointF(12, 3), QPointF(12, 8));
         }},
        {"threeViews", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(2, 2, 10, 9));
             p.setPen(ac);
             p.drawRect(QRectF(2, 14, 10, 8));
             p.drawRect(QRectF(15, 2, 7, 9));
         }},
        {"modelDimensions", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 12, 10, 7, 6);
             p.setPen(ac);
             p.drawLine(QPointF(5, 6), QPointF(19, 6));
             p.drawLine(QPointF(5, 6), QPointF(8, 4)), p.drawLine(QPointF(5, 6), QPointF(8, 8));
             p.drawLine(QPointF(19, 6), QPointF(16, 4)), p.drawLine(QPointF(19, 6), QPointF(16, 8));
             p.drawLine(QPointF(5, 3), QPointF(5, 13)), p.drawLine(QPointF(19, 3), QPointF(19, 13));
         }},
        {"modelMarks", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 9, 11, 6.5, 6);
             p.setPen(ac);
             p.drawLine(QPointF(13, 14), QPointF(19, 6));
             p.drawLine(QPointF(19, 6), QPointF(13, 6)), p.drawLine(QPointF(13, 6), QPointF(11, 2));
             p.drawLine(QPointF(19, 6), QPointF(21, 3)), p.drawLine(QPointF(21, 3), QPointF(23, 3));
         }},
        {"showUndimensioned", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(4, 3), QPointF(4, 10)), p.drawLine(QPointF(20, 3), QPointF(20, 10));
             p.drawLine(QPointF(4, 6), QPointF(20, 6));
             p.drawLine(QPointF(4, 6), QPointF(7, 4.5)), p.drawLine(QPointF(4, 6), QPointF(7, 7.5));
             p.drawLine(QPointF(20, 6), QPointF(17, 4.5)), p.drawLine(QPointF(20, 6), QPointF(17, 7.5));
             p.setPen(ac);
             QPainterPath eye;
             eye.moveTo(4, 16.5);
             eye.quadTo(12, 9.5, 20, 16.5);
             eye.quadTo(12, 23.5, 4, 16.5);
             p.setBrush(Qt::NoBrush);
             p.drawPath(eye);
             p.setBrush(ac.color());
             p.drawEllipse(QPointF(12, 16.5), 2.2, 2.2);
             p.setBrush(Qt::NoBrush);
         }},
        {"drawingSelect", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.setBrush(ac.color());
             QPainterPath a;
             a.moveTo(6, 3);
             a.lineTo(6, 19);
             a.lineTo(10, 15.5);
             a.lineTo(13, 21);
             a.lineTo(15.5, 19.8);
             a.lineTo(12.6, 14.4);
             a.lineTo(18, 14);
             a.closeSubpath();
             p.drawPath(a);
             p.setBrush(Qt::NoBrush);
         }},
        {"sheetText", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 3, 18, 18));
             p.setPen(ac);
             p.drawLine(QPointF(7, 7), QPointF(17, 7)), p.drawLine(QPointF(12, 7), QPointF(12, 18));
         }},
        {"sheetTable", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 5, 18, 14));
             p.setPen(ac);
             p.drawLine(QPointF(9, 5), QPointF(9, 19)), p.drawLine(QPointF(15, 5), QPointF(15, 19));
             p.drawLine(QPointF(3, 9.7), QPointF(21, 9.7)), p.drawLine(QPointF(3, 14.3), QPointF(21, 14.3));
         }},
        {"consPitch", [](QPainter& p, const QPen& ink, const QPen& ac) {
             QPen d = ac;
             d.setDashPattern({4, 1.5, 1, 1.5});
             p.setPen(d);
             p.drawEllipse(QPointF(12, 12), 7, 7);
             p.setPen(ink);
             for (const QPointF c : {QPointF(12, 5), QPointF(18.06, 15.5), QPointF(5.94, 15.5)}) p.drawEllipse(c, 2.2, 2.2);
         }},
        {"drawingBalloon", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.setBrush(ink.color());
             p.drawEllipse(QPointF(5, 19), 1.6, 1.6);
             p.setBrush(Qt::NoBrush);
             p.drawLine(QPointF(5, 19), QPointF(12, 11)), p.drawLine(QPointF(12, 11), QPointF(21, 11));
             p.setPen(ac);
             p.drawLine(QPointF(16.5, 3), QPointF(16.5, 9)), p.drawLine(QPointF(15, 4.5), QPointF(16.5, 3));
         }},
        {"drawingEdgeMark", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(3, 21), QPointF(3, 12)), p.drawLine(QPointF(3, 12), QPointF(6, 9)), p.drawLine(QPointF(6, 9), QPointF(13, 9));
             p.setPen(ac);
             p.setBrush(ac.color());
             p.drawPolygon(QPolygonF({QPointF(5, 11), QPointF(8.5, 13.2), QPointF(7.2, 9.8)}));
             p.setBrush(Qt::NoBrush);
             p.drawLine(QPointF(5, 11), QPointF(13, 19)), p.drawLine(QPointF(13, 19), QPointF(21, 19));
             p.drawLine(QPointF(13, 15.5), QPointF(13, 19));
         }},
        {"drawingCenterHole", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(4, 4), QPointF(4, 20));
             p.setPen(ac);
             p.drawLine(QPointF(4, 12), QPointF(10, 8.5)), p.drawLine(QPointF(4, 12), QPointF(10, 15.5));
             p.setPen(ink);
             p.drawLine(QPointF(10, 12), QPointF(14, 6)), p.drawLine(QPointF(14, 6), QPointF(21, 6));
         }},
        {"drawingMassCenter", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 8, 12, 12));
             p.setPen(ac);
             p.drawLine(QPointF(6, 14), QPointF(12, 14)), p.drawLine(QPointF(9, 11), QPointF(9, 17));
             p.setPen(ink);
             p.drawLine(QPointF(9, 14), QPointF(15, 4)), p.drawLine(QPointF(15, 4), QPointF(21, 4));
         }},
        {"partsList", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 4, 18, 16));
             p.drawLine(QPointF(7, 4), QPointF(7, 20)), p.drawLine(QPointF(17, 4), QPointF(17, 20));
             p.setPen(ac);
             p.drawLine(QPointF(3, 9), QPointF(21, 9));
             p.setPen(ink);
             p.drawLine(QPointF(3, 14.5), QPointF(21, 14.5));
         }},
        {"print", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 9, 18, 8));
             p.drawRect(QRectF(7, 3, 10, 6));
             p.setPen(ac);
             p.drawRect(QRectF(7, 14, 10, 7));
         }},
        {"sheetProperties", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(6, 3, 14, 18));
             p.setPen(ac);
             p.drawLine(QPointF(2, 3), QPointF(2, 21)), p.drawLine(QPointF(6, 23), QPointF(20, 23));
         }},
        {"insert", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 15, 8, 7, 8);
             p.setPen(ac);
             p.drawLine(QPointF(2, 3), QPointF(10, 11)), p.drawLine(QPointF(10, 11), QPointF(10, 6)), p.drawLine(QPointF(10, 11), QPointF(5, 11));
         }},
        {"text", [](QPainter& p, const QPen& ink, const QPen& ac) {
             QFont f("Arial");
             f.setBold(true);
             f.setPixelSize(19);
             QPainterPath glyph;
             glyph.addText(QPointF(1, 19), f, QString::fromUtf8("А"));
             p.setPen(Qt::NoPen);
             p.setBrush(ink.color());
             p.drawPath(glyph);
             p.setBrush(Qt::NoBrush);
             QPen caret = ac;
             caret.setWidthF(1.8);
             p.setPen(caret);
             p.drawLine(QPointF(19.5, 4), QPointF(19.5, 20));
             p.drawLine(QPointF(17, 4), QPointF(22, 4)), p.drawLine(QPointF(17, 20), QPointF(22, 20));
         }},
        {"reconstruct", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 11, 6, 8, 9);
             p.setPen(ac);
             p.drawArc(QRectF(12, 1, 10, 10), 30 * 16, 260 * 16);
             p.drawLine(QPointF(12.5, 3), QPointF(13.5, 7));
             p.drawLine(QPointF(13.5, 7), QPointF(17, 5));
         }},
        {"section", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.setBrush(COLOR_ICON_SOLID.color);
             p.drawPolygon(QPolygonF{{4, 9}, {10, 6}, {10, 18}, {4, 21}});
             p.setBrush(Qt::NoBrush);
             p.drawLine(QPointF(10, 6), QPointF(14, 8));
             p.setPen(ac);
             p.setBrush(QColor(242, 140, 40, 90));
             p.drawPolygon(QPolygonF{{10, 6}, {20, 11}, {20, 21}, {10, 18}});
             p.setBrush(Qt::NoBrush);
         }},
        {"displayStyle", [](QPainter& p, const QPen& ink, const QPen&) {
             const QColor c("#9AA6B2");
             styleCube(p, ink, &c, true, 0);
         }},
        {"sketch", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{3, 17}, {9, 21}, {21, 15}, {15, 11}});
             p.setPen(ac);
             p.drawLine(QPointF(6, 6), QPointF(15, 13));
             p.drawLine(QPointF(15, 13), QPointF(13, 14.5));
         }},
        {"sketch3d", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(3, 20), QPointF(13, 20)), p.drawLine(QPointF(13, 20), QPointF(19, 15)), p.drawLine(QPointF(19, 15), QPointF(19, 5));
             p.setPen(ac);
             p.drawLine(QPointF(4, 5), QPointF(12, 12));
             p.drawLine(QPointF(12, 12), QPointF(10, 13.5));
         }},
        {"extrude", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 12, 10, 8));
             p.drawLine(QPointF(4, 12), QPointF(9, 7)), p.drawLine(QPointF(14, 12), QPointF(19, 7));
             p.drawLine(QPointF(9, 7), QPointF(19, 7)), p.drawLine(QPointF(19, 7), QPointF(19, 15)), p.drawLine(QPointF(14, 20), QPointF(19, 15));
             p.setPen(ac);
             p.drawLine(QPointF(9, 16), QPointF(9, 3)), p.drawLine(QPointF(9, 3), QPointF(6.5, 5.5)), p.drawLine(QPointF(9, 3), QPointF(11.5, 5.5));
         }},
        {"revolve", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(12, 2), QPointF(12, 22));
             p.drawEllipse(QRectF(4, 14, 16, 6));
             p.drawEllipse(QRectF(4, 4, 16, 6));
             p.setPen(ac);
             p.drawArc(QRectF(3, 8, 18, 8), 200 * 16, 140 * 16);
             p.drawLine(QPointF(20, 13), QPointF(21, 10.5));
         }},
        {"fillet", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(4, 20), QPointF(4, 10)), p.drawLine(QPointF(14, 4), QPointF(20, 4));
             p.setPen(ac);
             p.drawArc(QRectF(4, 4, 20, 12), 90 * 16, 90 * 16);
         }},
        {"sheetRoundAll", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(8, 5), QPointF(16, 5)), p.drawLine(QPointF(8, 19), QPointF(16, 19));
             p.drawLine(QPointF(4, 9), QPointF(4, 15)), p.drawLine(QPointF(20, 9), QPointF(20, 15));
             p.setPen(ac);
             p.drawArc(QRectF(4, 5, 8, 8), 90 * 16, 90 * 16), p.drawArc(QRectF(12, 5, 8, 8), 0, 90 * 16);
             p.drawArc(QRectF(4, 11, 8, 8), 180 * 16, 90 * 16), p.drawArc(QRectF(12, 11, 8, 8), 270 * 16, 90 * 16);
         }},
        {"chamfer", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(4, 20), QPointF(4, 11)), p.drawLine(QPointF(12, 4), QPointF(20, 4));
             p.setPen(ac);
             p.drawLine(QPointF(4, 11), QPointF(12, 4));
         }},
        {"variables", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             QFont f;
             f.setPixelSize(13);
             f.setItalic(true);
             f.setBold(true);
             p.setFont(f);
             p.drawText(QRectF(2, 3, 20, 18), Qt::AlignCenter, "x=");
             p.setPen(ac);
             p.drawLine(QPointF(4, 21), QPointF(20, 21));
         }},
        {"point", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(12, 5), QPointF(12, 9)), p.drawLine(QPointF(12, 15), QPointF(12, 19));
             p.drawLine(QPointF(5, 12), QPointF(9, 12)), p.drawLine(QPointF(15, 12), QPointF(19, 12));
             dot(p, ac, {12, 12}, 2.2);
         }},
        {"line", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(5, 19), QPointF(19, 5));
             dot(p, ac, {5, 19}), dot(p, ac, {19, 5});
         }},
        {"centerline", [](QPainter& p, const QPen& ink, const QPen&) {
             QPen d = ink;
             d.setDashPattern({4, 1.5, 1, 1.5});
             p.setPen(d);
             p.drawLine(QPointF(4, 20), QPointF(20, 4));
         }},
        {"rectangle", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 7, 16, 11));
             dot(p, ac, {4, 18}), dot(p, ac, {20, 7});
         }},
        {"centerRectangle", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 7, 16, 11));
             dot(p, ac, {12, 12.5}), dot(p, ac, {20, 7});
         }},
        {"circle", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(12, 12), 8, 8);
             dot(p, ac, {12, 12});
         }},
        {"arc3", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawArc(QRectF(4, 6, 16, 16), 0, 180 * 16);
             dot(p, ac, {4, 14}), dot(p, ac, {20, 14}), dot(p, ac, {12, 6});
         }},
        {"arcCenter", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawArc(QRectF(4, 6, 16, 16), 0, 135 * 16);
             dot(p, ac, {12, 14}), dot(p, ac, {20, 14});
         }},
        {"tangentArc", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(3, 18), QPointF(11, 18));
             p.setPen(ac);
             p.drawArc(QRectF(5, 6, 12, 12), 270 * 16, 180 * 16);
         }},
        {"trim", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(7, 17), 3, 3), p.drawEllipse(QPointF(17, 17), 3, 3);
             p.drawLine(QPointF(9, 15), QPointF(18, 4)), p.drawLine(QPointF(15, 15), QPointF(6, 4));
             QPen d = ac;
             d.setDashPattern({2, 2});
             p.setPen(d);
             p.drawLine(QPointF(2, 9), QPointF(22, 9));
         }},
        {"extend", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(20, 3), QPointF(20, 21));
             p.drawLine(QPointF(3, 12), QPointF(11, 12));
             QPen d = ac;
             d.setDashPattern({2, 2});
             p.setPen(d);
             p.drawLine(QPointF(11, 12), QPointF(19, 12));
         }},
        {"split", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(3, 17), QPointF(10, 10)), p.drawLine(QPointF(14, 10), QPointF(21, 17));
             dot(p, ac, QPointF(12, 10), 2.2);
         }},
        {"sketchGrid", [](QPainter& p, const QPen& ink, const QPen& ac) {
             QPen thin = ink;
             thin.setWidthF(1.0);
             p.setPen(thin);
             for (double v : {4.0, 10.0, 16.0}) p.drawLine(QPointF(v, 3), QPointF(v, 21)), p.drawLine(QPointF(3, v + 1), QPointF(21, v + 1));
             dot(p, ac, QPointF(10, 11), 2.4);
         }},
        {"sketchUnderlay", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 5, 16, 14));
             QPen m = ink;
             m.setWidthF(1.0);
             p.setPen(m);
             p.drawLine(QPointF(5, 17), QPointF(10, 11)), p.drawLine(QPointF(10, 11), QPointF(13, 14)),
                 p.drawLine(QPointF(13, 14), QPointF(16, 10)), p.drawLine(QPointF(16, 10), QPointF(19, 15));
             p.setPen(ac);
             p.drawLine(QPointF(3, 21), QPointF(21, 3));
         }},
        {"importVectors", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(5, 3), QPointF(14, 3)), p.drawLine(QPointF(14, 3), QPointF(19, 8)), p.drawLine(QPointF(19, 8), QPointF(19, 21)),
                 p.drawLine(QPointF(19, 21), QPointF(5, 21)), p.drawLine(QPointF(5, 21), QPointF(5, 3));
             p.setPen(ac);
             p.drawArc(QRectF(8, 10, 8, 8), 0, 180 * 16);
             p.drawLine(QPointF(8, 14), QPointF(16, 14));
         }},
        {"corner", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(4, 20), QPointF(4, 9)), p.drawLine(QPointF(15, 4), QPointF(20, 4));
             QPen d = ac;
             d.setDashPattern({2, 2});
             p.setPen(d);
             p.drawLine(QPointF(4, 9), QPointF(4, 4)), p.drawLine(QPointF(4, 4), QPointF(15, 4));
         }},
        {"splitAll", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 12), QPointF(22, 12));
             p.drawLine(QPointF(8, 4), QPointF(8, 20)), p.drawLine(QPointF(16, 4), QPointF(16, 20));
             dot(p, ac, QPointF(8, 12), 2.0), dot(p, ac, QPointF(16, 12), 2.0);
         }},
        {"project", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(5, 3, 14, 8));
             QPen d = ac;
             d.setDashPattern({4, 1.5, 1, 1.5});
             p.setPen(d);
             p.drawLine(QPointF(5, 19), QPointF(19, 19));
             p.setPen(ink);
             p.drawLine(QPointF(12, 12), QPointF(12, 17)), p.drawLine(QPointF(12, 17), QPointF(10, 15)), p.drawLine(QPointF(12, 17), QPointF(14, 15));
         }},
        {"construction", [](QPainter& p, const QPen& ink, const QPen&) {
             QPen d = ink;
             d.setDashPattern({3, 2});
             p.setPen(d);
             p.drawEllipse(QPointF(12, 12), 8, 8);
             p.drawLine(QPointF(4, 20), QPointF(20, 4));
         }},
        {"drawConstruction", [](QPainter& p, const QPen& ink, const QPen& ac) {
             QPen d = ac;
             d.setDashPattern({3, 2});
             p.setPen(d);
             p.drawLine(QPointF(3, 20), QPointF(12, 20));
             p.setPen(ink);
             const QPointF body[] = {QPointF(12, 18), QPointF(20, 6), QPointF(22, 8), QPointF(14, 20)};
             p.drawPolygon(body, 4);
             p.drawLine(QPointF(12, 18), QPointF(12, 21)), p.drawLine(QPointF(12, 21), QPointF(14, 20));
         }},
        {"dimension", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(4, 6), QPointF(4, 18)), p.drawLine(QPointF(20, 6), QPointF(20, 18));
             p.setPen(ac);
             p.drawLine(QPointF(5, 12), QPointF(19, 12));
             p.drawLine(QPointF(5, 12), QPointF(8, 10)), p.drawLine(QPointF(5, 12), QPointF(8, 14));
             p.drawLine(QPointF(19, 12), QPointF(16, 10)), p.drawLine(QPointF(19, 12), QPointF(16, 14));
         }},
        {"new", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{6, 3}, {14, 3}, {18, 7}, {18, 21}, {6, 21}});
             p.setPen(ac);
             p.drawLine(QPointF(12, 10), QPointF(12, 16)), p.drawLine(QPointF(9, 13), QPointF(15, 13));
         }},
        {"open", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{3, 7}, {9, 7}, {11, 9}, {21, 9}, {21, 19}, {3, 19}});
             p.setPen(ac);
             p.drawLine(QPointF(12, 17), QPointF(12, 11)), p.drawLine(QPointF(12, 11), QPointF(9.5, 13.5)), p.drawLine(QPointF(12, 11), QPointF(14.5, 13.5));
         }},
        {"measure", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 13, 18, 6));
             for (int x = 6; x <= 18; x += 3) p.drawLine(QPointF(x, 13), QPointF(x, x % 2 ? 15.5 : 16.5));
             p.setPen(ac);
             p.drawLine(QPointF(4, 7), QPointF(20, 7));
             p.drawLine(QPointF(4, 7), QPointF(7, 5)), p.drawLine(QPointF(4, 7), QPointF(7, 9));
             p.drawLine(QPointF(20, 7), QPointF(17, 5)), p.drawLine(QPointF(20, 7), QPointF(17, 9));
         }},
        {"study", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(3, 5), QPointF(3, 19));
             for (int y = 7; y <= 17; y += 5) p.drawLine(QPointF(3, y), QPointF(1, y + 2));
             QPainterPath beam;
             beam.moveTo(3, 10);
             beam.quadTo(13, 10, 21, 14);
             beam.lineTo(21, 17);
             beam.quadTo(13, 13, 3, 14);
             beam.closeSubpath();
             p.drawPath(beam);
             p.setPen(ac);
             p.drawLine(QPointF(19, 3), QPointF(19, 11));
             p.drawLine(QPointF(19, 11), QPointF(17, 8.5)), p.drawLine(QPointF(19, 11), QPointF(21, 8.5));
         }},
        {"motion", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(7, 16), 2.5, 2.5);
             p.drawLine(QPointF(9, 14.5), QPointF(17, 9));
             p.drawEllipse(QPointF(18, 8), 1.8, 1.8);
             p.drawLine(QPointF(3, 21), QPointF(11, 21));
             p.setPen(ac);
             p.drawArc(QRectF(1, 3, 14, 14), 60 * 16, 110 * 16);
             p.drawLine(QPointF(3.5, 8), QPointF(2.5, 5)), p.drawLine(QPointF(3.5, 8), QPointF(6, 6.5));
         }},
        {"motionRock", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(12, 19), 2, 2);
             p.drawLine(QPointF(12, 17), QPointF(12, 7));
             p.setPen(ac);
             p.drawArc(QRectF(4, 3, 16, 16), 35 * 16, 110 * 16);
             p.drawLine(QPointF(5.5, 7.5), QPointF(5, 4.5)), p.drawLine(QPointF(5.5, 7.5), QPointF(8.5, 6.5));
             p.drawLine(QPointF(18.5, 7.5), QPointF(19, 4.5)), p.drawLine(QPointF(18.5, 7.5), QPointF(15.5, 6.5));
         }},
        {"motionExtremes", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(3, 15), QPointF(21, 15));
             p.drawLine(QPointF(4, 9), QPointF(4, 18)), p.drawLine(QPointF(20, 9), QPointF(20, 18));
             p.drawRect(QRectF(9, 10, 6, 5));
             p.setPen(ac);
             p.drawLine(QPointF(7, 6), QPointF(17, 6));
             p.drawLine(QPointF(7, 6), QPointF(9, 4.5)), p.drawLine(QPointF(7, 6), QPointF(9, 7.5));
             p.drawLine(QPointF(17, 6), QPointF(15, 4.5)), p.drawLine(QPointF(17, 6), QPointF(15, 7.5));
         }},
        {"motionVideo", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 6, 14, 12));
             p.drawPolygon(QPolygonF{{17, 10}, {21, 7}, {21, 17}, {17, 14}});
             p.setPen(ac);
             p.setBrush(ac.color());
             p.drawEllipse(QPointF(7, 10), 1.5, 1.5);
             p.setBrush(Qt::NoBrush);
         }},
        {"elementGroup", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{3, 7}, {9, 7}, {11, 9}, {21, 9}, {21, 19}, {3, 19}});
             p.setPen(ac);
             p.drawRect(QRectF(7, 12, 4, 4)), p.drawRect(QRectF(13, 12, 4, 4));
         }},
        {"save", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 4, 16, 16));
             p.drawRect(QRectF(8, 4, 8, 5));
             p.setPen(ac);
             p.drawRect(QRectF(7, 13, 10, 7));
         }},
        {"undo", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             QPainterPath path(QPointF(7, 10));
             path.cubicTo(QPointF(12, 4), QPointF(21, 8), QPointF(19, 16));
             p.drawPath(path);
             p.setPen(ac);
             p.drawLine(QPointF(7, 10), QPointF(7, 4)), p.drawLine(QPointF(7, 10), QPointF(13, 10));
         }},
        {"redo", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             QPainterPath path(QPointF(17, 10));
             path.cubicTo(QPointF(12, 4), QPointF(3, 8), QPointF(5, 16));
             p.drawPath(path);
             p.setPen(ac);
             p.drawLine(QPointF(17, 10), QPointF(17, 4)), p.drawLine(QPointF(17, 10), QPointF(11, 10));
         }},
        {"polygonInscribed", [](QPainter& p, const QPen& ink, const QPen& ac) {
             QPolygonF h;
             for (int i = 0; i < 5; ++i) h << QPointF(12 + 9 * std::sin(i * 2 * 3.14159265 / 5), 12 - 9 * std::cos(i * 2 * 3.14159265 / 5));
             p.setPen(ac);
             p.drawEllipse(QPointF(12, 12), 9, 9);
             p.setPen(ink);
             p.drawPolygon(h);
         }},
        {"polygonCircumscribed", [](QPainter& p, const QPen& ink, const QPen& ac) {
             QPolygonF h;
             for (int i = 0; i < 5; ++i) h << QPointF(12 + 10.6 * std::sin(i * 2 * 3.14159265 / 5), 12 - 10.6 * std::cos(i * 2 * 3.14159265 / 5));
             p.setPen(ink);
             p.drawPolygon(h);
             p.setPen(ac);
             p.drawEllipse(QPointF(12, 12), 8.6, 8.6);
         }},
        {"ellipse", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(12, 12), 10, 6);
             p.setPen(ac);
             p.drawLine(QPointF(12, 12), QPointF(22, 12));
             p.drawLine(QPointF(12, 12), QPointF(12, 6));
             p.drawEllipse(QPointF(12, 12), 1.4, 1.4);
         }},
        {"ellipseArc", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawArc(QRectF(2, 6, 20, 12), 0, 180 * 16);
             p.setPen(ac);
             p.drawLine(QPointF(12, 12), QPointF(22, 12));
             p.drawLine(QPointF(12, 12), QPointF(12, 6));
             p.drawEllipse(QPointF(12, 12), 1.4, 1.4);
         }},
        {"splineControl", [](QPainter& p, const QPen& ink, const QPen& ac) {
             const QPointF P[4] = {QPointF(3, 19), QPointF(7, 4), QPointF(17, 4), QPointF(21, 19)};
             QPen dash = ac;
             dash.setStyle(Qt::DashLine);
             p.setPen(dash);
             p.drawPolyline(P, 4);
             p.setPen(ink);
             QPainterPath path(P[0]);
             path.cubicTo(P[1], P[2], P[3]);
             p.drawPath(path);
             p.setPen(ac);
             for (const QPointF& q : P) p.drawRect(QRectF(q.x() - 1.3, q.y() - 1.3, 2.6, 2.6));
         }},
        {"splineThrough", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             QPainterPath path(QPointF(3, 18));
             path.cubicTo(QPointF(7, 2), QPointF(12, 22), QPointF(21, 6));
             p.drawPath(path);
             p.setPen(ac);
             for (const QPointF& q : {QPointF(3, 18), QPointF(9.5, 11.6), QPointF(21, 6)}) p.drawEllipse(q, 1.8, 1.8);
         }},
        {"formulaCurve", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             QPainterPath path(QPointF(3, 15));
             path.cubicTo(QPointF(7, 5), QPointF(10, 5), QPointF(12, 15));
             path.cubicTo(QPointF(14, 25), QPointF(17, 25), QPointF(21, 15));
             p.drawPath(path);
             p.setPen(ac);
             p.drawLine(QPointF(3, 21), QPointF(21, 21));
             for (double x : {3.0, 12.0, 21.0}) p.drawLine(QPointF(x, 19.5), QPointF(x, 22.5));
         }},
        {"star", [](QPainter& p, const QPen& ink, const QPen& ac) {
             QPolygonF h;
             for (int i = 0; i < 10; ++i) {
                 const double r = i % 2 ? 4.2 : 10, a = i * 3.14159265 / 5;
                 h << QPointF(12 + r * std::sin(a), 12.5 - r * std::cos(a));
             }
             p.setPen(ink);
             p.drawPolygon(h);
             p.setPen(ac);
             p.drawEllipse(QPointF(12, 12.5), 1.4, 1.4);
         }},
        {"slotCenters", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRoundedRect(QRectF(2.5, 7.5, 19, 9), 4.5, 4.5);
             p.setPen(ac);
             for (const QPointF& q : {QPointF(7, 12), QPointF(17, 12)}) p.drawEllipse(q, 1.5, 1.5);
         }},
        {"slotCenter", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRoundedRect(QRectF(2.5, 7.5, 19, 9), 4.5, 4.5);
             p.setPen(ac);
             p.drawEllipse(QPointF(12, 12), 1.5, 1.5);
         }},
        {"slotArc", [](QPainter& p, const QPen& ink, const QPen& ac) {
             const QPointF c(4, 21);
             auto ring = [&](double r) { return QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r); };
             p.setPen(ink);
             p.drawArc(ring(18), 10 * 16, 70 * 16);
             p.drawArc(ring(10), 10 * 16, 70 * 16);
             for (double a : {10.0, 80.0}) {
                 const double t = a * 3.14159265 / 180;
                 const QPointF e(c.x() + 14 * std::cos(t), c.y() - 14 * std::sin(t));
                 p.drawArc(QRectF(e.x() - 4, e.y() - 4, 8, 8), int((a == 10.0 ? a - 180 : a) * 16), 180 * 16);
             }
             p.setPen(ac);
             p.drawEllipse(c, 1.4, 1.4);
         }},
        {"circle3", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(12, 12), 8, 8);
             p.setPen(ac);
             for (const QPointF& q : {QPointF(4, 12), QPointF(17.7, 6.3), QPointF(17.7, 17.7)}) p.drawEllipse(q, 1.6, 1.6);
         }},
        {"mirror", [](QPainter& p, const QPen& ink, const QPen& ac) {
             QPen d = ink;
             d.setStyle(Qt::DashDotLine);
             p.setPen(d);
             p.drawLine(QPointF(12, 2), QPointF(12, 22));
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{10, 6}, {10, 18}, {3, 18}});
             p.setPen(ac);
             p.drawPolygon(QPolygonF{{14, 6}, {14, 18}, {21, 18}});
         }},
        {"sketchFillet", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(4, 20), QPointF(4, 12)), p.drawLine(QPointF(12, 4), QPointF(20, 4));
             p.setPen(ac);
             p.drawArc(QRectF(4, 4, 16, 16), 90 * 16, 90 * 16);
         }},
        {"sketchChamfer", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(4, 20), QPointF(4, 11)), p.drawLine(QPointF(11, 4), QPointF(20, 4));
             p.setPen(ac);
             p.drawLine(QPointF(4, 11), QPointF(11, 4));
         }},
        {"sketchPatternLinear", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(2, 14, 7, 7));
             p.setPen(ac);
             p.drawRect(QRectF(14, 14, 7, 7)), p.drawRect(QRectF(2, 3, 7, 7)), p.drawRect(QRectF(14, 3, 7, 7));
         }},
        {"sketchPatternCircular", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(20, 12), 2.5, 2.5);
             p.setPen(ac);
             for (int i = 1; i < 6; ++i)
                 p.drawEllipse(QPointF(12 + 8 * std::cos(i * 3.14159265 / 3), 12 + 8 * std::sin(i * 3.14159265 / 3)), 2.5, 2.5);
             dot(p, ink, QPointF(12, 12), 1.2);
         }},
        {"sketchMove", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(2, 13, 8, 8));
             p.setPen(ac);
             p.drawRect(QRectF(14, 3, 8, 8));
             p.drawLine(QPointF(9, 14), QPointF(15, 10)), p.drawLine(QPointF(15, 10), QPointF(11, 10)), p.drawLine(QPointF(15, 10), QPointF(14, 14));
         }},
        {"sketchRotate", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(4, 20), QPointF(20, 20));
             p.setPen(ac);
             p.drawLine(QPointF(4, 20), QPointF(15, 8));
             p.drawArc(QRectF(-6, 10, 20, 20), 0, 48 * 16);
             dot(p, ink, QPointF(4, 20), 1.5);
         }},
        {"sketchCopy", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(2, 9, 6, 6));
             p.setPen(ac);
             p.drawRect(QRectF(9, 9, 6, 6)), p.drawRect(QRectF(16, 9, 6, 6));
         }},
        {"sketchScale", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 13, 8, 8));
             p.setPen(ac);
             p.drawRect(QRectF(3, 3, 18, 18));
             dot(p, ink, QPointF(3, 21), 1.5);
         }},
        {"sketchUnlink", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRoundedRect(QRectF(2, 8, 9, 8), 4, 4);
             p.setPen(ac);
             p.drawRoundedRect(QRectF(13, 8, 9, 8), 4, 4);
             p.setPen(ink);
             p.drawLine(QPointF(11, 4), QPointF(13, 2)), p.drawLine(QPointF(11, 20), QPointF(13, 22));
         }},
        {"offset", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolyline(QPolygonF{{4, 20}, {4, 9}, {13, 9}, {13, 4}});
             p.setPen(ac);
             p.drawPolyline(QPolygonF{{9, 20}, {9, 14}, {18, 14}, {18, 4}});
         }},
        {"planeOffset", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{2, 18}, {8, 22}, {22, 16}, {16, 12}});
             p.setPen(ac);
             p.drawPolygon(QPolygonF{{2, 9}, {8, 13}, {22, 7}, {16, 3}});
         }},
        {"planeAngle", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{2, 18}, {8, 22}, {22, 16}, {16, 12}});
             p.setPen(ac);
             p.drawPolygon(QPolygonF{{8, 22}, {22, 16}, {18, 3}, {4, 9}});
         }},
        {"planeThreePoints", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{2, 16}, {8, 20}, {22, 14}, {16, 10}});
             dot(p, ac, QPointF(6, 16), 2), dot(p, ac, QPointF(16, 16), 2), dot(p, ac, QPointF(14, 11.5), 2);
         }},
        {"planeMid", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{2, 20}, {8, 23}, {22, 18}, {16, 15}});
             p.drawPolygon(QPolygonF{{2, 6}, {8, 9}, {22, 4}, {16, 1}});
             p.setPen(ac);
             p.drawPolygon(QPolygonF{{2, 13}, {8, 16}, {22, 11}, {16, 8}});
         }},
        {"fullyDefine", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(7, 7, 14, 10));
             p.setPen(ac);
             p.drawLine(QPointF(7, 21), QPointF(21, 21)), p.drawLine(QPointF(3, 7), QPointF(3, 17));
             p.drawLine(QPointF(7, 19), QPointF(7, 23)), p.drawLine(QPointF(21, 19), QPointF(21, 23));
         }},
        {"properties", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 3, 16, 18));
             p.setPen(ac);
             for (int y = 8; y <= 16; y += 4) p.drawLine(QPointF(7, y), QPointF(17, y));
         }},
        {"gear", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(12, 12), 3, 3);
             p.setPen(ac);
             QPolygonF teeth;
             for (int i = 0; i < 32; ++i) {
                 const double a = i * 3.14159265358979323846 / 16;
                 const double r = (i % 4 == 0 || i % 4 == 1) ? 10 : 7;
                 teeth << QPointF(12 + r * std::cos(a), 12 + r * std::sin(a));
             }
             p.drawPolygon(teeth);
         }},
        {"asmDrive", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(7, 12), 4, 4);
             p.drawEllipse(QPointF(18, 12), 2.5, 2.5);
             p.setPen(ac);
             p.drawLine(QPointF(7, 6), QPointF(18, 8.5));
             p.drawLine(QPointF(7, 18), QPointF(18, 15.5));
         }},
        {"pulleyGroove", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(12, 2), QPointF(12, 22));
             p.setPen(ac);
             p.drawPolyline(QPolygonF({QPointF(5, 3), QPointF(19, 3), QPointF(19, 21), QPointF(5, 21), QPointF(5, 3)}));
             for (const double y : {8.0, 16.0}) {
                 p.drawPolyline(QPolygonF({QPointF(5, y - 3), QPointF(9, y), QPointF(5, y + 3)}));
                 p.drawPolyline(QPolygonF({QPointF(19, y - 3), QPointF(15, y), QPointF(19, y + 3)}));
             }
         }},
        {"coil", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(12, 2), QPointF(12, 22));
             p.setPen(ac);
             QPainterPath path;
             for (int i = 0; i <= 80; ++i) {
                 const double t = i / 80.0;
                 const QPointF q(12 + 8 * std::cos(t * 4 * 2 * 3.14159265358979323846), 3 + 18 * t);
                 if (i == 0) path.moveTo(q);
                 else path.lineTo(q);
             }
             p.drawPath(path);
         }},
        {"thread", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(7, 2, 10, 20));
             p.setPen(ac);
             for (int y = 5; y <= 19; y += 4) p.drawLine(QPointF(7, y + 2), QPointF(17, y));
         }},
        {"asmHole", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 12, 8, 9, 3);
             solidBlock(p, ink, 12, 4, 9, 3);
             p.setPen(ac);
             p.drawEllipse(QPointF(12, 8.5), 2.6, 1.3);
             p.drawLine(QPointF(12, 1), QPointF(12, 23));
         }},
        {"asmFrame", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.setBrush(COLOR_ICON_SOLID.color);
             p.drawPolygon(QPolygonF({QPointF(3, 3), QPointF(21, 3), QPointF(17, 7), QPointF(7, 7)}));
             p.drawPolygon(QPolygonF({QPointF(3, 21), QPointF(21, 21), QPointF(17, 17), QPointF(7, 17)}));
             p.drawPolygon(QPolygonF({QPointF(3, 3), QPointF(7, 7), QPointF(7, 17), QPointF(3, 21)}));
             p.drawPolygon(QPolygonF({QPointF(21, 3), QPointF(17, 7), QPointF(17, 17), QPointF(21, 21)}));
             p.setBrush(Qt::NoBrush);
             p.setPen(ac);
             p.drawLine(QPointF(3, 3), QPointF(7, 7));
         }},
        {"asmSolution", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             const QColor c = COLOR_ICON_SOLID.color;
             p.setBrush(c), p.drawRect(QRectF(6, 2, 3, 6));
             p.setBrush(c.lighter(125)), p.drawRect(QRectF(9, 2, 6, 6));
             p.setBrush(c.darker(125)), p.drawRect(QRectF(15, 2, 3, 6));
             p.setBrush(c), p.drawRect(QRectF(9.5, 8, 5, 14));
             p.setBrush(Qt::NoBrush);
             p.setPen(ac);
             for (double y = 13; y <= 21; y += 2) p.drawLine(QPointF(9.5, y), QPointF(14.5, y - 1.2));
         }},
        {"refresh", [](QPainter& p, const QPen& ink, const QPen&) {
             p.setPen(ink);
             p.setBrush(Qt::NoBrush);
             p.drawArc(QRectF(5, 5, 14, 14), 60 * 16, 290 * 16);
             p.drawLine(QPointF(15.5, 6), QPointF(16.2, 1.5)), p.drawLine(QPointF(15.5, 6), QPointF(20, 7));
         }},
        {"insertFromLibrary", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.setBrush(Qt::NoBrush);
             QPen ring = ink;
             ring.setWidthF(ink.widthF() * 1.6);
             p.setPen(ring);
             p.drawEllipse(QPointF(12, 6.5), 4.5, 4.5);
             p.setPen(ink);
             p.setBrush(COLOR_ICON_SOLID.color);
             p.drawRect(QRectF(7.5, 11, 9, 2.5));
             p.drawRect(QRectF(10, 13.5, 4, 9));
             p.setBrush(Qt::NoBrush);
             p.setPen(ac);
             for (double y = 16; y <= 22; y += 2) p.drawLine(QPointF(10, y), QPointF(14, y - 1));
         }},
        {"asmPattern", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 4.5, 8, 3.5, 5);
             solidBlock(p, ac, 12, 8, 3.5, 5);
             solidBlock(p, ac, 19.5, 8, 3.5, 5);
         }},
        {"exploded", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 12, 1, 4.5, 3);
             solidBlock(p, ink, 12, 13, 9, 4);
             p.setPen(ac);
             p.drawLine(QPointF(12, 8), QPointF(12, 14));
             p.drawLine(QPointF(10, 10), QPointF(12, 8)), p.drawLine(QPointF(14, 10), QPointF(12, 8));
         }},
        {"explodeReset", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 7, 2, 3.5, 3);
             solidBlock(p, ink, 8, 13, 6, 4);
             p.setPen(ac);
             p.drawArc(QRectF(13, 6, 9, 9), 30 * 16, 270 * 16);
             p.drawLine(QPointF(21, 6), QPointF(21, 10)), p.drawLine(QPointF(21, 10), QPointF(17, 10));
         }},
        {"hole", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 6), QPointF(22, 6));
             p.setPen(ac);
             p.drawPolyline(QPolygonF({QPointF(6, 6), QPointF(6, 11), QPointF(9, 11), QPointF(9, 21), QPointF(15, 21), QPointF(15, 11),
                                       QPointF(18, 11), QPointF(18, 6)}));
         }},
        {"loft", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 16, 16, 5));
             p.drawEllipse(QRectF(7, 2, 10, 4));
             p.setPen(ac);
             p.drawLine(QPointF(4, 16), QPointF(7, 4)), p.drawLine(QPointF(20, 16), QPointF(17, 4));
         }},
        {"sweep", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(5, 19), 3, 3);
             p.setPen(ac);
             QPainterPath path(QPointF(5, 19));
             path.cubicTo(QPointF(5, 6), QPointF(12, 4), QPointF(21, 4));
             p.drawPath(path);
         }},
        {"draft", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 21), QPointF(22, 21));
             p.setPen(ac);
             p.drawPolyline(QPolygonF({QPointF(4, 21), QPointF(8, 4), QPointF(16, 4), QPointF(20, 21)}));
         }},
        {"sheetMetal", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolyline(QPolygonF({QPointF(3, 4), QPointF(3, 17)}));
             p.drawArc(QRectF(3, 13, 8, 8), 180 * 16, 90 * 16);
             p.drawLine(QPointF(7, 21), QPointF(21, 21));
             p.setPen(ac);
             p.drawText(QRectF(9, 3, 13, 13), Qt::AlignCenter, "T");
         }},
        {"sheetWall", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF({QPointF(3, 15), QPointF(14, 19), QPointF(21, 11), QPointF(10, 7)}));
             p.setPen(ac);
             p.drawLine(QPointF(3, 15), QPointF(3, 17)), p.drawLine(QPointF(3, 17), QPointF(14, 21)), p.drawLine(QPointF(14, 21), QPointF(21, 13));
         }},
        {"sheetFlange", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 20), QPointF(16, 20));
             p.setPen(ac);
             p.drawArc(QRectF(12, 12, 8, 8), 270 * 16, 90 * 16);
             p.drawLine(QPointF(20, 16), QPointF(20, 3));
             QPen plus = ac;
             plus.setWidthF(2.2);
             p.setPen(plus);
             p.drawLine(QPointF(7, 3), QPointF(7, 11)), p.drawLine(QPointF(3, 7), QPointF(11, 7));
         }},
        {"sheetCorner", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF({QPointF(3, 17), QPointF(12, 21), QPointF(21, 15), QPointF(12, 11)}));
             p.drawLine(QPointF(3, 17), QPointF(3, 6));
             p.drawLine(QPointF(3, 6), QPointF(12, 0.5 + 10));
             p.setPen(ac);
             p.drawLine(QPointF(12, 21), QPointF(12, 10.5));
             p.drawLine(QPointF(12, 10.5), QPointF(21, 4));
             p.drawLine(QPointF(21, 4), QPointF(21, 15));
         }},
        {"sheetForm", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 17), QPointF(7, 17));
             p.drawLine(QPointF(17, 17), QPointF(22, 17));
             p.setPen(ac);
             p.drawLine(QPointF(7, 17), QPointF(9, 10));
             p.drawLine(QPointF(9, 10), QPointF(15, 10));
             p.drawLine(QPointF(15, 10), QPointF(17, 17));
         }},
        {"sheetBend", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 20), QPointF(12, 20));
             p.drawLine(QPointF(12, 20), QPointF(20, 6));
             QPen d = ac;
             d.setStyle(Qt::DashLine);
             p.setPen(d);
             p.drawLine(QPointF(12, 3), QPointF(12, 22));
         }},
        {"sheetHem", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 18), QPointF(17, 18));
             p.setPen(ac);
             p.drawArc(QRectF(13, 10, 8, 8), 270 * 16, 180 * 16);
             p.drawLine(QPointF(17, 10), QPointF(7, 10));
         }},
        {"sheetJog", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 18), QPointF(9, 18));
             p.setPen(ac);
             p.drawLine(QPointF(9, 18), QPointF(14, 8));
             p.setPen(ink);
             p.drawLine(QPointF(14, 8), QPointF(22, 8));
         }},
        {"sheetCut", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(3, 6, 18, 12));
             p.setPen(ac);
             p.drawRect(QRectF(9, 9, 6, 6));
         }},
        {"sheetLoft", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QRectF(3, 3, 18, 5));
             p.drawEllipse(QRectF(7, 16, 10, 4));
             p.setPen(ac);
             p.drawLine(QPointF(3, 5.5), QPointF(7, 18)), p.drawLine(QPointF(21, 5.5), QPointF(17, 18));
         }},
        {"sheetFlatCut", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(2, 8, 20, 8));
             QPen d = ink;
             d.setStyle(Qt::DashLine);
             p.setPen(d);
             p.drawLine(QPointF(12, 8), QPointF(12, 16));
             p.setPen(ac);
             p.drawRect(QRectF(9, 10, 6, 4));
         }},
        {"sheetUnfold", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(2, 8, 20, 8));
             QPen d = ac;
             d.setStyle(Qt::DashLine);
             p.setPen(d);
             p.drawLine(QPointF(8, 8), QPointF(8, 16)), p.drawLine(QPointF(16, 8), QPointF(16, 16));
         }},
        {"shell", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolyline(QPolygonF({QPointF(3, 5), QPointF(3, 20), QPointF(21, 20), QPointF(21, 5)}));
             p.setPen(ac);
             p.drawPolyline(QPolygonF({QPointF(6, 5), QPointF(6, 17), QPointF(18, 17), QPointF(18, 5)}));
         }},
        {"rib", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolyline(QPolygonF({QPointF(3, 3), QPointF(3, 21), QPointF(21, 21)}));
             p.setPen(ac);
             p.drawPolygon(QPolygonF({QPointF(3, 8), QPointF(3, 21), QPointF(16, 21)}));
         }},
        {"thicken", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             QPainterPath sheet;
             sheet.moveTo(3, 16);
             sheet.cubicTo(8, 8, 16, 8, 21, 16);
             p.drawPath(sheet);
             p.setPen(ac);
             QPainterPath thick;
             thick.moveTo(3, 11);
             thick.cubicTo(8, 3, 16, 3, 21, 11);
             thick.lineTo(21, 16);
             p.drawPath(thick);
             p.drawLine(QPointF(3, 11), QPointF(3, 16));
         }},
        {"surfaceTrim", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(4, 4, 16, 16));
             p.setPen(ac);
             QPainterPath cut;
             cut.moveTo(2, 13);
             cut.cubicTo(8, 7, 14, 19, 22, 11);
             p.drawPath(cut);
         }},
        {"freeform", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ac);
             QPainterPath body;
             body.moveTo(4, 16);
             body.cubicTo(4, 4, 20, 4, 20, 16);
             body.cubicTo(20, 20, 4, 20, 4, 16);
             p.drawPath(body);
             p.setPen(ink);
             p.drawRect(QRectF(2, 4, 20, 16));
             p.drawLine(QPointF(12, 4), QPointF(12, 20));
             for (const QPointF& c : {QPointF(2, 4), QPointF(12, 4), QPointF(22, 4), QPointF(2, 20), QPointF(12, 20), QPointF(22, 20)})
                 p.drawEllipse(c, 1.2, 1.2);
         }},
        {"mirrorFeature", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 6, 6, 4, 8);
             p.setPen(ink);
             p.drawLine(QPointF(12, 2), QPointF(12, 22));
             solidBlock(p, ac, 18, 6, 4, 8);
         }},
        {"patternLinear", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(2, 9, 5, 5));
             p.setPen(ac);
             p.drawRect(QRectF(9.5, 9, 5, 5)), p.drawRect(QRectF(17, 9, 5, 5));
         }},
        {"patternCircular", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(12, 4), 2.5, 2.5);
             p.setPen(ac);
             for (const QPointF c : {QPointF(19, 12), QPointF(12, 20), QPointF(5, 12)}) p.drawEllipse(c, 2.5, 2.5);
         }},
        {"axisTwoPoints", [](QPainter& p, const QPen& ink, const QPen& ac) {
             QPen d = ink;
             d.setStyle(Qt::DashDotLine);
             p.setPen(d);
             p.drawLine(QPointF(3, 21), QPointF(21, 3));
             dot(p, ac, QPointF(7, 17), 2.2), dot(p, ac, QPointF(17, 7), 2.2);
         }},
        {"axisEdge", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(5, 9, 12, 10));
             QPen d = ac;
             d.setStyle(Qt::DashDotLine);
             p.setPen(d);
             p.drawLine(QPointF(2, 9), QPointF(22, 9));
         }},
        {"axisFace", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QRectF(6, 3, 12, 5));
             p.drawLine(QPointF(6, 5.5), QPointF(6, 18.5)), p.drawLine(QPointF(18, 5.5), QPointF(18, 18.5));
             p.drawArc(QRectF(6, 16, 12, 5), 180 * 16, 180 * 16);
             QPen d = ac;
             d.setStyle(Qt::DashDotLine);
             p.setPen(d);
             p.drawLine(QPointF(12, 1), QPointF(12, 23));
         }},
        {"csys", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(8, 16), QPointF(21, 16)), p.drawLine(QPointF(21, 16), QPointF(18, 13)), p.drawLine(QPointF(21, 16), QPointF(18, 19));
             p.drawLine(QPointF(8, 16), QPointF(8, 3)), p.drawLine(QPointF(8, 3), QPointF(5, 6)), p.drawLine(QPointF(8, 3), QPointF(11, 6));
             p.setPen(ac);
             p.drawLine(QPointF(8, 16), QPointF(2, 22));
             dot(p, ac, QPointF(8, 16), 1.5);
         }},
        {"refPoint", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 20), QPointF(16, 20)), p.drawLine(QPointF(2, 20), QPointF(8, 14)), p.drawLine(QPointF(8, 14), QPointF(22, 14));
             p.setPen(ac);
             p.drawLine(QPointF(9, 3), QPointF(17, 11)), p.drawLine(QPointF(9, 11), QPointF(17, 3));
             dot(p, ac, QPointF(13, 7), 1.5);
         }},
        {"paramCurve", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(2, 22), QPointF(22, 22)), p.drawLine(QPointF(2, 22), QPointF(2, 2));
             p.setPen(ac);
             QPainterPath c(QPointF(4, 20));
             c.cubicTo(QPointF(8, 2), QPointF(12, 2), QPointF(13, 12));
             c.cubicTo(QPointF(14, 22), QPointF(18, 22), QPointF(21, 4));
             p.drawPath(c);
         }},
        {"paramSurface", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             QPainterPath s(QPointF(2, 16));
             s.cubicTo(QPointF(8, 10), QPointF(14, 22), QPointF(20, 14));
             s.lineTo(QPointF(22, 6));
             s.cubicTo(QPointF(16, 14), QPointF(10, 2), QPointF(4, 8));
             s.closeSubpath();
             p.drawPath(s);
             p.setPen(ac);
             p.drawLine(QPointF(8, 13), QPointF(10, 6)), p.drawLine(QPointF(14, 16), QPointF(16, 9));
         }},
        {"planeNormalToCurve", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ac);
             QPainterPath c(QPointF(2, 20));
             c.cubicTo(QPointF(8, 20), QPointF(14, 4), QPointF(22, 4));
             p.drawPath(c);
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{8, 4}, {16, 2}, {16, 20}, {8, 22}});
         }},
        {"axisPlanes", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{2, 12}, {12, 7}, {22, 12}, {12, 17}});
             p.drawLine(QPointF(12, 2), QPointF(12, 22));
             QPen d = ac;
             d.setStyle(Qt::DashDotLine);
             p.setPen(d);
             p.drawLine(QPointF(12, 2), QPointF(12, 22));
         }},
        {"rebuild", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawArc(QRectF(5, 5, 14, 14), 30 * 16, 150 * 16);
             p.drawArc(QRectF(5, 5, 14, 14), 210 * 16, 150 * 16);
             p.setPen(ac);
             p.drawLine(QPointF(18, 8), QPointF(19, 3)), p.drawLine(QPointF(18, 8), QPointF(13, 7));
             p.drawLine(QPointF(6, 16), QPointF(5, 21)), p.drawLine(QPointF(6, 16), QPointF(11, 17));
         }},
        {"views", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{12, 3}, {20, 7}, {12, 11}, {4, 7}});
             p.drawLine(QPointF(4, 7), QPointF(4, 16)), p.drawLine(QPointF(20, 7), QPointF(20, 16)), p.drawLine(QPointF(12, 11), QPointF(12, 20));
             p.drawLine(QPointF(4, 16), QPointF(12, 20)), p.drawLine(QPointF(20, 16), QPointF(12, 20));
             p.setPen(ac);
             p.drawPolygon(QPolygonF{{12, 3}, {20, 7}, {12, 11}, {4, 7}});
         }},
        {"fit", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             for (const auto& [a, b, c] : {std::tuple{QPointF(3, 8), QPointF(3, 3), QPointF(8, 3)}, std::tuple{QPointF(16, 3), QPointF(21, 3), QPointF(21, 8)},
                                           std::tuple{QPointF(21, 16), QPointF(21, 21), QPointF(16, 21)}, std::tuple{QPointF(8, 21), QPointF(3, 21), QPointF(3, 16)}})
                p.drawLine(a, b), p.drawLine(b, c);
             p.setPen(ac);
             p.drawRect(QRectF(8, 8, 8, 8));
         }},
        {"select", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.setBrush(QColor(255, 255, 255));
             p.drawPolygon(QPolygonF{{6, 3}, {6, 19}, {10, 15}, {13, 21}, {15, 20}, {12, 14}, {17, 14}});
             p.setBrush(Qt::NoBrush);
             (void)ac;
         }},
        {"selectAll", [](QPainter& p, const QPen& ink, const QPen& ac) {
             QPen dash = ink;
             dash.setStyle(Qt::DashLine);
             p.setPen(dash);
             p.drawRect(QRectF(3, 3, 18, 18));
             p.setPen(ac);
             p.drawLine(QPointF(7, 16), QPointF(17, 8));
             dot(p, ac, QPointF(7, 16)), dot(p, ac, QPointF(17, 8));
         }},
        {"normalTo", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(5, 5, 14, 14));
             p.setPen(ac);
             dot(p, ac, QPointF(12, 12), 2.2);
         }},
        {"showConstraints", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawLine(QPointF(3, 18), QPointF(21, 18));
             p.setPen(ac);
             p.drawRect(QRectF(8, 6, 8, 8));
             p.drawLine(QPointF(10, 10), QPointF(14, 10));
         }},
        {"part", [](QPainter& p, const QPen& ink, const QPen&) {
             solidBlock(p, ink, 12, 3, 8.5, 9.5);
         }},
        {"newPart", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 9.5, 2, 7, 7);
             plusMark(p, ac);
         }},
        {"newMachining", [](QPainter& p, const QPen& ink, const QPen& ac) {
             solidBlock(p, ink, 8.5, 11, 6.5, 4);
             p.setPen(ink);
             p.drawRect(QRectF(7, 1.5, 3, 4));
             p.setPen(ac);
             p.drawLine(QPointF(8.5, 5.5), QPointF(8.5, 12.5));
             p.drawLine(QPointF(7.5, 7), QPointF(9.5, 8.5)), p.drawLine(QPointF(7.5, 9.5), QPointF(9.5, 11));
             plusMark(p, ac);
         }},
        {"eye", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             QPainterPath e;
             e.moveTo(3, 12), e.quadTo(12, 3, 21, 12), e.quadTo(12, 21, 3, 12);
             p.drawPath(e);
             dot(p, ac, QPointF(12, 12), 3);
         }},
        {"eyeOff", [](QPainter& p, const QPen& ink, const QPen&) {
             QPen light = ink;
             light.setColor(QColor(150, 155, 162));
             p.setPen(light);
             QPainterPath e;
             e.moveTo(3, 12), e.quadTo(12, 3, 21, 12), e.quadTo(12, 21, 3, 12);
             p.drawPath(e);
             p.drawLine(QPointF(4, 20), QPointF(20, 4));
         }},
        {"pmiRoughness", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolyline(QPolygonF({QPointF(4, 14), QPointF(8, 21), QPointF(15, 5)}));
             p.drawLine(QPointF(4, 14), QPointF(12, 14));
             p.setPen(ac);
             p.drawLine(QPointF(15, 5), QPointF(22, 5));
         }},
        {"pmiRest", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolyline(QPolygonF({QPointF(1, 13), QPointF(4, 19), QPointF(9, 6)}));
             p.drawLine(QPointF(9, 6), QPointF(12, 6));
             p.setPen(ac);
             p.drawArc(QRectF(12, 6, 6, 14), 100 * 16, 160 * 16);
             p.drawPolyline(QPolygonF({QPointF(15, 14), QPointF(17, 18), QPointF(20, 9)}));
             p.drawArc(QRectF(17, 6, 6, 14), -80 * 16, 160 * 16);
         }},
        {"pmiFit", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawEllipse(QPointF(8, 13), 5, 5);
             p.drawLine(QPointF(2, 19), QPointF(14, 7));
             p.setPen(ac);
             p.drawLine(QPointF(16, 9), QPointF(22, 9)), p.drawLine(QPointF(19, 6), QPointF(19, 12));
             p.drawLine(QPointF(16, 16), QPointF(22, 16));
         }},
        {"pmiGeometric", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(2, 7, 20, 10));
             p.drawLine(QPointF(9, 7), QPointF(9, 17)), p.drawLine(QPointF(16, 7), QPointF(16, 17));
             p.setPen(ac);
             p.drawLine(QPointF(5.5, 9), QPointF(5.5, 15)), p.drawLine(QPointF(3.5, 15), QPointF(7.5, 15));
         }},
        {"pmiDatum", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawRect(QRectF(7, 2, 10, 9));
             p.drawPolyline(QPolygonF({QPointF(10, 9), QPointF(12, 4), QPointF(14, 9)}));
             p.drawLine(QPointF(12, 11), QPointF(12, 15));
             p.setPen(ac);
             p.setBrush(ac.color());
             p.drawPolygon(QPolygonF({QPointF(7, 21), QPointF(17, 21), QPointF(12, 15)}));
             p.setBrush(Qt::NoBrush);
         }},
        {"exitSketch", [](QPainter& p, const QPen& ink, const QPen& ac) {
             p.setPen(ink);
             p.drawPolygon(QPolygonF{{3, 17}, {9, 21}, {21, 15}, {15, 11}});
             QPen ok = ac;
             ok.setWidthF(2.2);
             p.setPen(ok);
             p.drawLine(QPointF(7, 8), QPointF(10, 11)), p.drawLine(QPointF(10, 11), QPointF(17, 3));
         }},
    };
    return m;
}

}

QString constraintSymbol(const QString& type) {
    static const std::map<QString, QString> s = {
        {"coincident", "●"}, {"horizontal", "H"}, {"vertical", "V"}, {"parallel", "∥"}, {"perpendicular", "⊥"},
        {"tangent", "◠"}, {"curvature", "κ"}, {"equal", "="}, {"concentric", "◎"}, {"midpoint", "◆"}, {"symmetric", "⇋"}, {"fix", "⚓"}, {"collinear", "≡"}, {"coradial", "⊚"},
        {"intersection", "✕"}, {"pathLength", "Σ"},
        {"translate", "⇉"}, {"rotate", "↻"}, {"offsetCurve", "∥"}, {"carrierJoint", "●"}};
    const auto it = s.find(type);
    return it != s.end() ? it->second : QString();
}

QIcon commandIcon(const QString& name) {
    const auto& m = drawers();
    static const std::map<QString, QString> alias = {{"asmSketch", "sketch"}, {"asmPlane", "planeOffset"}, {"asmAxis", "axisTwoPoints"},
                                                     {"planeAuto", "planeOffset"}, {"axisAuto", "axisTwoPoints"},
                                                     {"asmCut", "extrude"}, {"asmRevolveCut", "revolve"}, {"asmFeaturePattern", "patternLinear"},
                                                     {"asmRoughness", "pmiRoughness"}, {"asmPmiGeometric", "pmiGeometric"},
                                                     {"asmPmiDatum", "pmiDatum"}, {"asmMeasure", "measure"}, {"studyResult", "study"}, {"drawingMeasure", "measure"},
                                                     {"placeBalloons", "drawingBalloon"},
                                                     {"dimBaseline", "drawingDimension"}, {"dimChain", "drawingDimension"},
                                                     {"dimOrdinate", "drawingDimension"}, {"dimHoleCallout", "drawingDimension"},
                                                     {"body", "part"},
                                                     {"moldDraftAnalysis", "draft"}, {"moldPartingLine", "paramCurve"}, {"moldMold", "shell"},
                                                     {"moldSide", "extrude"}, {"moldInsert", "sheetCut"}, {"moldFeed", "sweep"},
                                                     {"moldAssemble", "asmSolution"}, {"moldOpening", "patternLinear"},
                                                     {"moldCheck", "interference"}, {"moldDrawing", "newDrawing"},
                                                     {"drawingRoughness", "pmiRoughness"}, {"drawingGeometric", "pmiGeometric"},
                                                     {"drawingDatum", "pmiDatum"},
                                                     {"consLine", "line"}, {"consCircle", "circle"}, {"consArc", "arcCenter"},
                                                     {"consAxis", "centerline"}, {"drawingConsGroup", "consPitch"}};
    const auto al = alias.find(name);
    auto it = m.find(al != alias.end() ? al->second : name);
    QString sym;
    if (name.startsWith("constraint_")) sym = constraintSymbol(name.mid(int(sizeof("constraint_")) - 1));
    if (name == "constraints") sym = QString::fromUtf8("⊥");
    static const std::map<QString, const char*> filterSyms = {{"selFilter_All", "✱"}, {"selFilter_Faces", "▰"}, {"selFilter_Edges", "╱"},
                                                              {"selFilter_Vertices", "•"}, {"selFilter_SketchesPlanes", "▱"}, {"selectionFilter", "✱"}};
    if (const auto fs = filterSyms.find(name); fs != filterSyms.end()) sym = QString::fromUtf8(fs->second);
    if (!sym.isEmpty()) {
        const Draw d = [sym](QPainter& p, const QPen& ink, const QPen&) {
            QFont f = p.font();
            f.setPixelSize(18);
            p.setFont(f);
            p.setPen(ink);
            p.drawText(QRectF(0, 0, 24, 24), Qt::AlignCenter, sym);
        };
        return themeIcon(d);
    }
    if (it == m.end()) return {};
    return themeIcon(it->second);
}

QString featureIconName(const std::string& type, const std::string& mode) {
    static const std::map<std::string, const char*> names = {
        {"sketch", "sketch"},       {"sketch3d", "sketch3d"},       {"extrude", "extrude"},         {"revolve", "revolve"},       {"fillet", "fillet"},
        {"chamfer", "chamfer"},     {"plane", "planeOffset"},       {"axis", "axisTwoPoints"},    {"mirror", "mirrorFeature"},
        {"shell", "shell"},         {"draft", "draft"},             {"sweep", "sweep"},           {"loft", "loft"},
        {"hole", "hole"},           {"thread", "thread"},           {"import", "part"},           {"sheetMetal", "sheetMetal"},
        {"sheetWall", "sheetWall"}, {"sheetFlange", "sheetFlange"}, {"sheetBend", "sheetBend"},   {"sheetCut", "sheetCut"},
        {"sheetCorner", "sheetCorner"}, {"sheetForm", "sheetForm"},
        {"sprocket", "gear"},       {"pulleyGroove", "pulleyGroove"}, {"drive", "asmDrive"},
        {"gear", "gear"},           {"connection", "asmSolution"},  {"connectionCut", "asmHole"}, {"rib", "rib"}, {"freeform", "freeform"},
        {"frame", "asmFrame"}, {"csys", "csys"}, {"point", "refPoint"},
        {"paramCurve", "paramCurve"}, {"paramSurface", "paramSurface"}, {"solidFromSurface", "paramSurface"},
        {"surfaceCopy", "paramSurface"},
        {"thicken", "thicken"}, {"surfaceTrim", "surfaceTrim"},
        {"partingLine", "paramCurve"}, {"mold", "shell"}, {"moldSide", "extrude"}, {"moldInsert", "sheetCut"}, {"moldFeed", "sweep"},
        {"moldPocket", "sheetCut"}, {"moldCooling", "hole"}};
    if (type == "sweep" && mode == "helix") return "coil";
    if (type == "pattern") return mode == "circular" ? "patternCircular" : "patternLinear";
    if (type == "sheetFlange" && mode == "hem") return "sheetHem";
    if (type == "sheetBend" && mode == "jog") return "sheetJog";
    if (type == "sheetWall" && mode == "loft") return "sheetLoft";
    const auto it = names.find(type);
    return it == names.end() ? QString() : QString::fromLatin1(it->second);
}

QIcon featureIcon(const std::string& type, const std::string& mode, FeatureIconLook look) {
    const QString name = featureIconName(type, mode);
    if (name.isEmpty()) return {};
    const QIcon base = commandIcon(name);
    if (look == FeatureIconLook::Plain) return base;
    QIcon out;
    for (int sz : {RIBBON_ICON_PX, RIBBON_ICON_PX * 2}) {
        QImage img = base.pixmap(sz, sz).toImage().convertToFormat(QImage::Format_ARGB32);
        if (look == FeatureIconLook::Suppressed) {
            for (int y = 0; y < img.height(); ++y) {
                auto* row = reinterpret_cast<QRgb*>(img.scanLine(y));
                for (int x = 0; x < img.width(); ++x) {
                    const int g = qGray(row[x]);
                    row[x] = qRgba(g, g, g, qAlpha(row[x]) / 2);
                }
            }
        } else {
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing, true);
            const QColor c = look == FeatureIconLook::Warning ? COLOR_WARNING.color : COLOR_ERROR.color;
            const QRectF r(sz * 0.5, sz * 0.5, sz * 0.5, sz * 0.5);
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::white);
            p.drawEllipse(r);
            QFont f = p.font();
            f.setPixelSize(int(sz * 0.45));
            f.setBold(true);
            p.setFont(f);
            p.setPen(c);
            p.drawText(r, Qt::AlignCenter, QString::fromUtf8(look == FeatureIconLook::Warning ? "⚠" : "ⓧ"));
        }
        out.addPixmap(QPixmap::fromImage(img));
    }
    return out;
}

}
