// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"
#include "app_widgets/panel_message_api.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <map>
#include <optional>
#include <set>
#include <vector>

class QAbstractButton;
class QWidget;

namespace construe::app {

struct ConfirmBlocker {
    QWidget* field = nullptr;
    QString why;
};

CONSTRUE_APP_WIDGETS_API QStringList confirmReasons(const std::vector<ConfirmBlocker>& blockers);
CONSTRUE_APP_WIDGETS_API QString confirmWhyTooltip(const QString& head, const QStringList& reasons);
CONSTRUE_APP_WIDGETS_API QString fieldCaption(const QWidget* field);
CONSTRUE_APP_WIDGETS_API QString inputFieldReason(const QWidget* field);
CONSTRUE_APP_WIDGETS_API QString invalidFieldReason(const QWidget* field);
CONSTRUE_APP_WIDGETS_API QString checkOneReason(const QWidget* list);

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API ConfirmWhy {
public:
    virtual ~ConfirmWhy();
    virtual QObject* object() = 0;
    virtual void setLine(QWidget* field, PanelMessage* line) = 0;
    virtual void addTrigger(QAbstractButton* button) = 0;
    virtual void setNote(QWidget* field, const QString& note) = 0;
    virtual void update(const std::vector<app::ConfirmBlocker>& blockers, const QString& head = {}, const QString& availableTip = {}, std::optional<bool> available = std::nullopt) = 0;
    virtual void touchAll() = 0;
    virtual void untouch() = 0;
    virtual void untouch(QWidget* field) = 0;
    virtual bool touched(const QWidget* field) const = 0;
    virtual const QStringList& reasons() const = 0;
    virtual PanelMessage* line(const QWidget* field) const = 0;
    static ConfirmWhy* of(const QAbstractButton* button);
};
CONSTRUE_APP_WIDGETS_API ConfirmWhy* createConfirmWhy(QAbstractButton* button);

}
