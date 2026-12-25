// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/selection_field_widget_api.h"
#include "app_widgets/selection_items.h"
#include <QLabel>
#include <QObject>
#include <QString>
#include <vector>

namespace construe::app {

class SelectionFieldWidget : public QLabel, public app_widgets::SelectionFieldWidget {
    Q_OBJECT
public:
    QLabel* widget() override { return this; }
    QMetaObject::Connection onActivated(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onRemoved(QObject* receiver, std::function<void(int)> slot) override;
    SelectionFieldWidget(const QString& name, const QString& prompt, QWidget* parent = nullptr);

    SelectionItems* items() const { return items_; }
    void addTo(QFormLayout* form, const QString& label);
    void addTo(QFormLayout* form, QWidget* label);
    void addTo(QBoxLayout* box);
    void setFieldVisible(bool on);

    void setPrompt(const QString& prompt);
    void retranslate(const QString& from, const QString& to);
    void setManyFormat(const QString& format);
    void setSelection(std::vector<SelectionItem> items, const QString& caption = {});
    int count() const { return items_->count(); }

    static QString headerCaption(const std::vector<SelectionItem>& items, const QString& prompt, const QString& manyFormat);

    void setActive(bool on);
    bool isActive() const { return active_; }
    void setRequired(bool on);
    bool isRequired() const { return required_; }
    QString state() const;

signals:
    void activated();
    void removed(int index);

protected:
    void mousePressEvent(QMouseEvent* e) override;

private:
    void updateStyle();
    QFormLayout* form_ = nullptr;
    SelectionItems* items_;
    QString prompt_;
    QString many_;
    QString caption_;
    bool active_ = true;
    bool required_ = false;
};

class SelectionFieldGroup : public QObject, public app_widgets::SelectionFieldGroup {
    Q_OBJECT
public:
    QObject* object() override { return this; }
    QMetaObject::Connection onActiveChanged(QObject* receiver, std::function<void(app_widgets::SelectionFieldWidget*)> slot) override;
    explicit SelectionFieldGroup(QObject* parent = nullptr) : QObject(parent) {}
    void add(SelectionFieldWidget* f);
    void setActive(SelectionFieldWidget* f);
    void add(app_widgets::SelectionFieldWidget* f) override;
    void setActive(app_widgets::SelectionFieldWidget* f) override;
    SelectionFieldWidget* active() const override { return active_; }
    int activeIndex() const override;
    std::vector<app_widgets::SelectionFieldWidget*> fields() const override { return {fields_.begin(), fields_.end()}; }
    void activateNextEmpty();

signals:
    void activeChanged(SelectionFieldWidget* f);

private:
    std::vector<SelectionFieldWidget*> fields_;
    SelectionFieldWidget* active_ = nullptr;
};

}
