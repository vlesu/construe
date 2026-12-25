// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/selection_bubble.h"

#include "app_widgets/messages.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/theme.h"

#include <QHBoxLayout>

namespace construe::app {

SelectionHint::SelectionHint(QWidget* parent) : QFrame(parent) {}
SelectionHint::~SelectionHint() = default;

SelectionHint* createSelectionHint(QWidget* parent) { return new SelectionBubble(parent); }

SelectionBubble::SelectionBubble(QWidget* parent) : SelectionHint(parent) {
    setObjectName("selBubble");
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    setStyleSheet(QString("#selBubble { background: %1; border: 1px solid %2; }").arg(COLOR_FIELD_ACTIVE_BG.color.name(), COLOR_DIM_WEAK.color.name()));
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(6, 3, 6, 3);
    label_ = new QLabel;
    label_->setObjectName("selBubbleText");
    yes_ = new QPushButton(text("ui.sel.yes"));
    yes_->setObjectName("selYes");
    next_ = new QPushButton(text("ui.sel.next"));
    next_->setObjectName("selNext");
    reset_ = new QPushButton(text("ui.sel.reset"));
    reset_->setObjectName("selReset");
    for (auto* b : {yes_, next_, reset_}) b->setFocusPolicy(Qt::NoFocus);
    row->addWidget(label_);
    row->addWidget(yes_);
    row->addWidget(next_);
    row->addWidget(reset_);
    connect(yes_, &QPushButton::clicked, this, &SelectionBubble::yes);
    connect(next_, &QPushButton::clicked, this, &SelectionBubble::next);
    connect(reset_, &QPushButton::clicked, this, &SelectionBubble::reset);
    hide();
}

void SelectionBubble::showAt(const QPoint& at, const QString& t, bool pending, int variants) {
    label_->setText(t);
    yes_->setVisible(pending);
    next_->setVisible(pending && variants > 1);
    adjustSize();
    moveInside(this, at + QPoint(CONTEXT_BAR_OFFSET_X_PX, CONTEXT_BAR_OFFSET_X_PX));
    show();
    raise();
}

}
