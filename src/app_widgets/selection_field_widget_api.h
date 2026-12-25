// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/selection_items_api.h"

#include <QLabel>
#include <QObject>
#include <QString>

#include <vector>

class QBoxLayout;
class QFormLayout;

namespace construe::app {

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API SelectionFieldWidget {
public:
    virtual ~SelectionFieldWidget();
    virtual QLabel* widget() = 0;
    virtual SelectionItems* items() const = 0;
    virtual void addTo(QFormLayout* form, const QString& label) = 0;
    virtual void addTo(QFormLayout* form, QWidget* label) = 0;
    virtual void addTo(QBoxLayout* box) = 0;
    virtual void setFieldVisible(bool on) = 0;
    virtual void setPrompt(const QString& prompt) = 0;
    virtual void retranslate(const QString& from, const QString& to) = 0;
    virtual void setManyFormat(const QString& format) = 0;
    virtual void setSelection(std::vector<app::SelectionItem> items, const QString& caption = {}) = 0;
    virtual int count() const = 0;
    static QString headerCaption(const std::vector<app::SelectionItem>& items, const QString& prompt, const QString& manyFormat);
    static SelectionFieldWidget* of(const QWidget* w);
    virtual void setActive(bool on) = 0;
    virtual bool isActive() const = 0;
    virtual void setRequired(bool on) = 0;
    virtual bool isRequired() const = 0;
    virtual QString state() const = 0;
    virtual QMetaObject::Connection onActivated(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onRemoved(QObject* receiver, std::function<void(int)> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API SelectionFieldWidget* createSelectionFieldWidget(const QString& name, const QString& prompt, QWidget* parent = nullptr);

class CONSTRUE_APP_WIDGETS_API SelectionFieldGroup {
public:
    virtual ~SelectionFieldGroup();
    virtual QObject* object() = 0;
    virtual void add(SelectionFieldWidget* f) = 0;
    virtual void setActive(SelectionFieldWidget* f) = 0;
    virtual SelectionFieldWidget* active() const = 0;
    virtual int activeIndex() const = 0;
    virtual std::vector<SelectionFieldWidget*> fields() const = 0;
    virtual void activateNextEmpty() = 0;
    virtual QMetaObject::Connection onActiveChanged(QObject* receiver, std::function<void(SelectionFieldWidget*)> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API SelectionFieldGroup* createSelectionFieldGroup(QObject* parent = nullptr);

}
