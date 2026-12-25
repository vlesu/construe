// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/name_completer_api.h"
#include "api_variables/variables_types.h"
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

namespace construe::app {

class NameCompleter : public QObject, public app_widgets::NameCompleter {
    Q_OBJECT
public:
    QObject* object() override { return this; }
    using Source = NameCompleterSource;
    NameCompleter(QLineEdit* edit, Source source);
    QStringList shownRows() const;
    bool popupVisible() const;
    QWidget* popup() const;
    static NameCompleter* of(const QLineEdit* edit);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void update();
    void insert(int row);

    void hide();

    QLineEdit* edit_;
    Source source_;
    QListWidget* list_;
    NameCompletion shown_;
};

}
