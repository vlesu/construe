// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/tree_search_bar_api.h"
#include <QIcon>
#include <QLineEdit>

class QAbstractScrollArea;
class QToolButton;
class QTreeWidget;

namespace construe::app {

class TreeSearchField : public QLineEdit {
public:
    explicit TreeSearchField(QWidget* parent = nullptr);
    void setMagnifier(bool on);
    bool hasMagnifier() const { return magnifier_ != nullptr; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    QAction* magnifier_ = nullptr;
};

void keepScrollBarInViewport(QAbstractScrollArea* area);

}
