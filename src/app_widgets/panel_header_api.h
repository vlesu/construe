// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QWidget>

#include <functional>

class QHBoxLayout;
class QLabel;
class QIcon;
class QPushButton;
class QToolButton;

namespace construe::app {

struct PanelHeaderCommandButtons {
    QString ok, cancel;
};

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API PanelHeader {
public:
    using CommandButtons = app::PanelHeaderCommandButtons;
    virtual ~PanelHeader();
    virtual QWidget* widget() = 0;
    virtual QLabel* title() const = 0;
    virtual void setIcon(const QIcon& icon) = 0;
    virtual QLabel* iconLabel() const = 0;
    virtual QToolButton* closeButton() const = 0;
    virtual void addButton(QWidget* w) = 0;
    virtual QPushButton* okButton() const = 0;
    virtual QPushButton* cancelButton() const = 0;
    virtual void acceptOnEnter(QWidget* panel, std::function<bool()> canAccept = {}) = 0;
    static constexpr const char* PANEL_OWN_ENTER = "construeOwnEnter";
    virtual QMetaObject::Connection onCloseRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API PanelHeader* createPanelHeader(const QString& title, const QString& closeName, QWidget* parent = nullptr);
CONSTRUE_APP_WIDGETS_API PanelHeader* createPanelHeader(const QString& title, const PanelHeader::CommandButtons& names, QWidget* parent = nullptr);

}
