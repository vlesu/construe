// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/messages.h"
#include "app_widgets/panel_header.h"

#include "app_widgets/theme.h"

#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>

namespace construe::app {

void PanelHeader::makeRow(const QString& title) {
    row_ = new QHBoxLayout(this);
    row_->setContentsMargins(0, 0, 0, 0);
    title_ = new QLabel(title);
    title_->setObjectName("panelTitle");
    QFont f = title_->font();
    f.setBold(true);
    title_->setFont(f);
    row_->addWidget(title_, 1);
}

void PanelHeader::setIcon(const QIcon& icon) {
    if (!icon_) {
        if (icon.isNull()) return;
        icon_ = new QLabel;
        icon_->setObjectName("panelIcon");
        row_->insertWidget(0, icon_);
    }
    icon_->setPixmap(icon.isNull() ? QPixmap() : icon.pixmap(PANEL_CLOSE_PX, PANEL_CLOSE_PX));
    icon_->setVisible(!icon.isNull());
}

PanelHeader::PanelHeader(const QString& title, const QString& closeName, QWidget* parent) : QWidget(parent) {
    setObjectName(closeName + "Header");
    makeRow(title);
    close_ = new QToolButton;
    close_->setObjectName(closeName);
    close_->setText(QString::fromUtf8("✕"));
    close_->setToolTip(txt("ui.common.close"));
    close_->setAutoRaise(true);
    close_->setFixedSize(PANEL_CLOSE_PX, PANEL_CLOSE_PX);
    row_->addWidget(close_, 0, Qt::AlignRight | Qt::AlignTop);
    connect(close_, &QToolButton::clicked, this, &PanelHeader::closeRequested);
}

void PanelHeader::addButton(QWidget* w) {
    if (close_) row_->insertWidget(row_->indexOf(close_), w);
    else row_->insertWidget(row_->indexOf(ok_), w);
}

PanelHeader::PanelHeader(const QString& title, const CommandButtons& names, QWidget* parent) : QWidget(parent) {
    setObjectName(names.ok + "Header");
    makeRow(title);
    ok_ = new QPushButton(QString::fromUtf8("✓"));
    ok_->setObjectName(names.ok);
    ok_->setToolTip(text("ui.confirm.okTip"));
    cancel_ = new QPushButton(QString::fromUtf8("✗"));
    cancel_->setObjectName(names.cancel);
    cancel_->setToolTip(txt("ui.feature.cancelEsc"));
    for (auto* b : {ok_, cancel_}) {
        b->setFixedSize(CONFIRM_CORNER_BTN_PX, CONFIRM_CORNER_BTN_PX);
        b->setAutoDefault(false);
        row_->addWidget(b);
    }
    ok_->setStyleSheet(QString("color: %1; font-weight: bold;").arg(COLOR_OK.color.name()));
    cancel_->setStyleSheet(QString("color: %1; font-weight: bold;").arg(COLOR_CANCEL.color.name()));
    connect(ok_, &QPushButton::clicked, this, [this] {
        if (ok_->isEnabled()) emit accepted();
    });
    connect(cancel_, &QPushButton::clicked, this, &PanelHeader::cancelled);
}

void PanelHeader::acceptOnEnter(QWidget* panel, std::function<bool()> canAccept) {
    if (!ok_ || !panel) return;
    for (QLineEdit* e : panel->findChildren<QLineEdit*>()) {
        if (e->property(PANEL_OWN_ENTER).toBool() || e->property("construeEnterAccept").toBool()) continue;
        e->setProperty("construeEnterAccept", true);
        connect(e, &QLineEdit::returnPressed, this, [this, canAccept] {
            if (canAccept ? canAccept() : ok_->isEnabled()) emit accepted();
        });
    }
}

}
