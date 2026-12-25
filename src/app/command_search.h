// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QFrame>
#include <QIcon>
#include <QString>
#include <QStringList>

#include <vector>

class QLineEdit;
class QListWidget;

namespace construe::app {

struct SearchEntry {
    QString object;
    QString title;
    QStringList words;
    QString key;
    QIcon icon;
    bool available = true;
    QString why;
};

std::vector<int> rankCommands(const std::vector<SearchEntry>& entries, const QString& query);

class CommandSearch : public QFrame {
    Q_OBJECT
public:
    explicit CommandSearch(QWidget* parent);
    void open(const std::vector<SearchEntry>& entries, const QStringList& recent, QPoint at);
    QStringList shownObjects() const;
    QLineEdit* field() const { return field_; }
    QListWidget* list() const { return list_; }
signals:
    void chosen(const QString& object);
protected:
    bool eventFilter(QObject* o, QEvent* e) override;
private:
    void refill();
    void runCurrent();
    QLineEdit* field_;
    QListWidget* list_;
    std::vector<SearchEntry> entries_;
    QStringList recent_;
};

}
