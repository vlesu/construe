// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/panel_float.h"

#include <QApplication>
#include <QCloseEvent>
#include <QEvent>
#include <QSplitter>
#include <QVBoxLayout>

namespace construe::app {

namespace {
QWidget* lastInFocusChain(QWidget* w) {
    QWidget* last = w;
    for (QWidget* n = w->nextInFocusChain(); n && n != w && w->isAncestorOf(n); n = n->nextInFocusChain()) last = n;
    return last;
}
}

PanelFloatWindow::PanelFloatWindow(const QString& title, const QString& objectName, QWidget* owner) : QWidget(owner, Qt::Tool) {
    setObjectName(objectName);
    setWindowTitle(title);
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
}

void PanelFloatWindow::closeEvent(QCloseEvent* e) {
    QWidget* owner = parentWidget();
    if (owner && owner->isVisible()) {
        e->ignore();
        emit dockRequested();
        return;
    }
    e->accept();
}

PanelFloat::PanelFloat(QWidget* panel, QSplitter* host, const QString& name, const QString& title, QWidget* owner)
    : QObject(owner), panel_(panel), host_(host), name_(name) {
    window_ = new PanelFloatWindow(title, name + "Float", owner);
    placeholder_ = new QWidget(window_);
    placeholder_->setObjectName(name + "FloatPlace");
    placeholder_->hide();
    connect(window_, &PanelFloatWindow::dockRequested, this, [this] { setFloating(false); });
    if (panel_) panel_->installEventFilter(this);
}

QRect PanelFloat::windowRect() const {
    if (floating_ && window_->isVisible()) return QRect(window_->pos(), window_->size());
    return windowRect_;
}

void PanelFloat::setFloating(bool on) {
    if (on == floating_ || !panel_ || !host_) return;
    const bool shown = !panel_->isHidden();
    for (QWidget* w = QApplication::focusWidget(); w; w = w->parentWidget())
        if (w == panel_) {
            QApplication::focusWidget()->clearFocus();
            break;
        }
    for (QWidget* f : panel_->findChildren<QWidget*>())
        if (f->hasFocus()) f->clearFocus();
    if (on) {
        const int idx = host_->indexOf(panel_);
        if (idx < 0) return;
        hostSizes_ = host_->sizes();
        if (!windowRect_.isValid()) {
            const bool seen = panel_->isVisible() && panel_->width() > 0 && panel_->height() > 0;
            const QSize size = seen ? panel_->size() : panel_->sizeHint().expandedTo(QSize(200, 200));
            const QPoint at = seen ? panel_->mapToGlobal(QPoint(0, 0)) : host_->mapToGlobal(QPoint(0, 0));
            windowRect_ = QRect(at, size);
        }
        moving_ = true;
        host_->replaceWidget(idx, placeholder_);
        placeholder_->hide();
        window_->layout()->addWidget(panel_);
        panel_->setVisible(shown);
        window_->resize(windowRect_.size());
        window_->move(windowRect_.topLeft());
        moving_ = false;
        floating_ = true;
        window_->setVisible(shown);
    } else {
        if (window_->isVisible()) windowRect_ = QRect(window_->pos(), window_->size());
        const int idx = host_->indexOf(placeholder_);
        if (idx < 0) return;
        moving_ = true;
        window_->hide();
        window_->layout()->removeWidget(panel_);
        host_->replaceWidget(idx, panel_);
        placeholder_->setParent(window_);
        placeholder_->hide();
        panel_->setVisible(shown);
        if (hostSizes_.size() == host_->count()) host_->setSizes(hostSizes_);
        const int at = host_->indexOf(panel_);
        QWidget* before = at > 0 ? lastInFocusChain(host_->widget(at - 1)) : host_.data();
        if (before) QWidget::setTabOrder(before, panel_);
        moving_ = false;
        floating_ = false;
    }
    emit floatingChanged(floating_);
}

bool PanelFloat::eventFilter(QObject* o, QEvent* e) {
    if (o == panel_ && floating_ && !moving_) {
        if (e->type() == QEvent::ShowToParent && !window_->isVisible()) window_->show();
        else if (e->type() == QEvent::HideToParent && window_->isVisible()) window_->hide();
    }
    return QObject::eventFilter(o, e);
}

}
