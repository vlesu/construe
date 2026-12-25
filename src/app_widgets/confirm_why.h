// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/confirm_why_api.h"
#include "app_widgets/panel_message.h"
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace construe::app {

class ConfirmWhy : public QObject, public app_widgets::ConfirmWhy {
    Q_OBJECT
public:
    QObject* object() override { return this; }
    explicit ConfirmWhy(QAbstractButton* button);

    void setLine(QWidget* field, PanelMessage* line);
    void setLine(QWidget* field, app_widgets::PanelMessage* line) override;
    void addTrigger(QAbstractButton* button);

    void setNote(QWidget* field, const QString& note);

    void update(const std::vector<ConfirmBlocker>& blockers, const QString& head = {}, const QString& availableTip = {},
                std::optional<bool> available = std::nullopt);
    void touchAll();
    void untouch();
    void untouch(QWidget* field);
    bool touched(const QWidget* field) const;
    const QStringList& reasons() const { return reasons_; }
    PanelMessage* line(const QWidget* field) const;

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void watch(QWidget* field);
    PanelMessage* lineFor(QWidget* field);
    void show(QWidget* field, const QString& why);
    void reapply();

    QPointer<QAbstractButton> button_;
    std::vector<ConfirmBlocker> blockers_;
    QString head_, availableTip_;
    std::optional<bool> available_;
    QStringList reasons_;
    bool all_ = false;
    std::set<const QWidget*> touched_;
    std::map<const QWidget*, QString> notes_;
    std::set<QObject*> triggers_;
    std::set<QWidget*> watched_;
    std::map<QWidget*, QWidget*> parts_;
    std::set<QWidget*> marked_;
    std::map<const QWidget*, QPointer<PanelMessage>> lines_;
    std::set<const QWidget*> madeLine_;
};

}
