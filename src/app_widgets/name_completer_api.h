// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.
#pragma once

#include "app_widgets/app_widgets_export.h"

#include "api_variables/variables_types.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

namespace construe::api {
class Session;
}

class QLineEdit;
class QListWidget;

namespace construe::app {

struct NameCompletion {
    int start = 0, length = 0;
    struct Item {
        QString insert;
        QString display;
    };
    std::vector<Item> items;
};

CONSTRUE_APP_WIDGETS_API NameCompletion completeName(const QString& text, int cursor, const std::vector<api::ExpressionName>& names);

using NameCompleterSource = std::function<std::vector<api::ExpressionName>()>;

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API NameCompleter {
public:
    using Source = app::NameCompleterSource;
    virtual ~NameCompleter();
    virtual QObject* object() = 0;
    virtual QStringList shownRows() const = 0;
    virtual bool popupVisible() const = 0;
    virtual QWidget* popup() const = 0;
    static NameCompleter* of(const QLineEdit* edit);
};
CONSTRUE_APP_WIDGETS_API NameCompleter* createNameCompleter(QLineEdit* edit, NameCompleter::Source source);

}
