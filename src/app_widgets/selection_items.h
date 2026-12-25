// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/selection_items_api.h"
#include "app_widgets/pick_target.h"
#include <QString>
#include <QStringList>
#include <QWidget>
#include <string>
#include <vector>

namespace construe::app {

class SelectionItems : public QWidget, public app_widgets::SelectionItems {
    Q_OBJECT
public:
    QWidget* widget() override { return this; }
    QMetaObject::Connection onRemoved(QObject* receiver, std::function<void(int)> slot) override;
    QMetaObject::Connection onHoveredChanged(QObject* receiver, std::function<void(int)> slot) override;
    QMetaObject::Connection onActivated(QObject* receiver, std::function<void(int)> slot) override;
    explicit SelectionItems(const QString& name, QWidget* parent = nullptr);
    ~SelectionItems() override;
    void setItems(std::vector<SelectionItem> items);
    void setItems(const QStringList& labels);
    int count() const { return int(rows_.size()); }
    const std::vector<SelectionItem>& items() const { return items_; }
    int hovered() const { return hovered_; }

    static void setView(SelectionView* v);
    static SelectionView* view();

signals:
    void removed(int index);
    void hoveredChanged(int index);
    void activated(int index);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void setHovered(int i);

    QString name_;
    std::vector<QWidget*> rows_;
    std::vector<SelectionItem> items_;
    int hovered_ = -1;
};

}
