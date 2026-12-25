// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/pick_target.h"

#include <QString>
#include <QStringList>
#include <QWidget>

#include <string>
#include <vector>

namespace construe::app {

struct SelectionItem {
    QString label;
    std::vector<PickTarget> targets;
    std::string ref;
};

class SelectionView {
public:
    virtual ~SelectionView() = default;
    virtual void hoverSelectionItem(const SelectionItem* item) = 0;
    virtual void centerOnSelectionItem(const SelectionItem& item) = 0;
};

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API SelectionItems {
public:
    virtual ~SelectionItems();
    virtual QWidget* widget() = 0;
    virtual void setItems(std::vector<app::SelectionItem> items) = 0;
    virtual void setItems(const QStringList& labels) = 0;
    virtual int count() const = 0;
    virtual const std::vector<app::SelectionItem>& items() const = 0;
    virtual int hovered() const = 0;
    static void setView(app::SelectionView* v);
    static app::SelectionView* view();
    static SelectionItems* of(const QWidget* w);
    virtual QMetaObject::Connection onRemoved(QObject* receiver, std::function<void(int)> slot) = 0;
    virtual QMetaObject::Connection onHoveredChanged(QObject* receiver, std::function<void(int)> slot) = 0;
    virtual QMetaObject::Connection onActivated(QObject* receiver, std::function<void(int)> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API SelectionItems* createSelectionItems(const QString& name, QWidget* parent = nullptr);

}
