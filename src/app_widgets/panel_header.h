// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/panel_header_api.h"
#include <QWidget>
#include <functional>

namespace construe::app {

class PanelHeader : public QWidget, public app_widgets::PanelHeader {
    Q_OBJECT
public:
    QWidget* widget() override { return this; }
    QMetaObject::Connection onCloseRequested(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) override;
    PanelHeader(const QString& title, const QString& closeName, QWidget* parent = nullptr);
    QLabel* title() const { return title_; }
    void setIcon(const QIcon& icon);
    QLabel* iconLabel() const { return icon_; }
    QToolButton* closeButton() const { return close_; }
    void addButton(QWidget* w);

    using CommandButtons = PanelHeaderCommandButtons;
    PanelHeader(const QString& title, const CommandButtons& names, QWidget* parent = nullptr);
    QPushButton* okButton() const { return ok_; }
    QPushButton* cancelButton() const { return cancel_; }
    void acceptOnEnter(QWidget* panel, std::function<bool()> canAccept = {});
    static constexpr const char* PANEL_OWN_ENTER = "construeOwnEnter";

signals:
    void closeRequested();
    void accepted();
    void cancelled();

private:
    QHBoxLayout* row_ = nullptr;
    QLabel* title_ = nullptr;
    QLabel* icon_ = nullptr;
    QToolButton* close_ = nullptr;
    QPushButton* ok_ = nullptr;
    QPushButton* cancel_ = nullptr;
    void makeRow(const QString& title);
};

}
