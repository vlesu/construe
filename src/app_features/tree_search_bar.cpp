// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/tree_search_bar.h"

#include "app_widgets/messages.h"
#include "app_widgets/theme.h"

#include <QAbstractScrollArea>
#include <QAction>
#include <QEvent>
#include <QIconEngine>
#include <QPainter>
#include <QPixmap>
#include <QScrollBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

namespace construe::app {

namespace {

using Draw = std::function<void(QPainter&, const QColor&)>;

class TokenIconEngine : public QIconEngine {
public:
    TokenIconEngine(Draw d, const ColorToken* token) : draw_(std::move(d)), token_(token) {}
    QPixmap pixmap(const QSize& size, QIcon::Mode, QIcon::State) override {
        const int s = std::max(1, std::min(size.width(), size.height()));
        QPixmap pm(s, s);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.scale(s / 16.0, s / 16.0);
        draw_(p, token_->color);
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
    QIconEngine* clone() const override { return new TokenIconEngine(draw_, token_); }
    QString key() const override { return QStringLiteral("construeTreeBar"); }
    bool isNull() override { return false; }

private:
    Draw draw_;
    const ColorToken* token_;
};

class ScrollBarKeeper : public QObject {
public:
    ScrollBarKeeper(QAbstractScrollArea* area, QWidget* bar) : QObject(bar), area_(area), bar_(bar) {}
    bool eventFilter(QObject* o, QEvent* e) override {
        if ((o == bar_ || o == area_->viewport()) && (e->type() == QEvent::Move || e->type() == QEvent::Resize || e->type() == QEvent::Show))
            fit();
        return false;
    }
    void fit() {
        const int top = area_->viewport()->geometry().top();
        const QRect g = bar_->geometry();
        if (g.top() < top && g.bottom() > top) bar_->setGeometry(g.x(), top, g.width(), g.bottom() - top + 1);
    }

private:
    QAbstractScrollArea* area_;
    QWidget* bar_;
};

}

QIcon treeSearchIcon() {
    return QIcon(new TokenIconEngine(
        [](QPainter& p, const QColor& c) {
            p.setPen(QPen(c, 1.6, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QPointF(6.8, 6.8), 4.3, 4.3);
            p.drawLine(QPointF(10.0, 10.0), QPointF(14.0, 14.0));
        },
        &COLOR_TREE_SEARCH_DIM));
}

QIcon collapseTreeIcon() {
    return QIcon(new TokenIconEngine(
        [](QPainter& p, const QColor& c) {
            p.setPen(QPen(c, 1.2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(QPolygonF{{5.5, 2.5}, {13.5, 2.5}, {13.5, 10.5}});
            p.drawRect(QRectF(2.5, 5.5, 8, 8));
            p.drawLine(QPointF(4.5, 9.5), QPointF(8.5, 9.5));
        },
        &COLOR_TREE_TOOL));
}

QLineEdit* createTreeSearchField(QWidget* parent) { return new TreeSearchField(parent); }

void setTreeSearchMagnifier(QLineEdit* field, bool on) {
    if (auto* f = dynamic_cast<TreeSearchField*>(field)) f->setMagnifier(on);
}

bool treeSearchHasMagnifier(const QLineEdit* field) {
    const auto* f = dynamic_cast<const TreeSearchField*>(field);
    return f && f->hasMagnifier();
}

TreeSearchField::TreeSearchField(QWidget* parent) : QLineEdit(parent) {
    setFrame(false);
    setTextMargins(TREE_SEARCH_TEXT_MARGIN_PX, 0, TREE_SEARCH_TEXT_MARGIN_PX, 0);
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
}

void TreeSearchField::setMagnifier(bool on) {
    if (on == hasMagnifier()) return;
    if (on) {
        magnifier_ = addAction(treeSearchIcon(), QLineEdit::LeadingPosition);
        magnifier_->setObjectName("treeSearchMagnifier");
    } else {
        removeAction(magnifier_);
        delete magnifier_;
        magnifier_ = nullptr;
    }
}

QSize TreeSearchField::sizeHint() const {
    return QLineEdit::sizeHint() + QSize(0, 2 * TREE_SEARCH_FRAME_PAD_PX);
}

QSize TreeSearchField::minimumSizeHint() const { return QLineEdit::minimumSizeHint() + QSize(0, 2 * TREE_SEARCH_FRAME_PAD_PX); }

void TreeSearchField::paintEvent(QPaintEvent* e) {
    QLineEdit::paintEvent(e);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(hasFocus() ? COLOR_TREE_TOOL.color : COLOR_TREE_SEARCH_FRAME.color, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 2.0, 2.0);
}

QToolButton* createCollapseTreeButton(const QString& name, QWidget* parent) {
    auto* b = new QToolButton(parent);
    b->setObjectName(name);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    b->setIcon(collapseTreeIcon());
    b->setIconSize(QSize(TREE_TOOL_ICON_PX, TREE_TOOL_ICON_PX));
    b->setToolTip(text("ui.tree.collapseAll"));
    b->setAccessibleName(text("ui.tree.collapseAll"));
    return b;
}

int collapseTreeToTopLevel(QTreeWidget* tree) {
    if (!tree) return 0;
    std::vector<QTreeWidgetItem*> open;
    for (QTreeWidgetItemIterator i(tree); *i; ++i)
        if ((*i)->childCount() > 0 && (*i)->isExpanded()) open.push_back(*i);
    std::reverse(open.begin(), open.end());
    for (QTreeWidgetItem* it : open) it->setExpanded(false);
    return int(open.size());
}

void keepScrollBarInViewport(QAbstractScrollArea* area) {
    QWidget* bar = area->verticalScrollBar();
    if (bar->parentWidget() && bar->parentWidget() != area) bar = bar->parentWidget();
    auto* keeper = new ScrollBarKeeper(area, bar);
    bar->installEventFilter(keeper);
    area->viewport()->installEventFilter(keeper);
    keeper->fit();
}

}
