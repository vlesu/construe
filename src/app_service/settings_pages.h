// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include "app_widgets/setting_links.h"

#include <QString>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <vector>

class QLabel;
class QLayout;
class QLineEdit;
class QListWidget;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;

namespace construe::app {

CONSTRUE_APP_SERVICE_API QString settingsSearchKey(const QString& s);
CONSTRUE_APP_SERVICE_API bool settingsTextMatches(const QString& query, const QStringList& texts);

class CONSTRUE_APP_SERVICE_API SettingsPages : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPages(const QString& prefix, QWidget* parent = nullptr);

    int addSection(const QString& id, const QString& title);
    void addGroup(int section, const QString& id, const QString& title);
    QWidget* addRow(int section, const QString& id, const QString& label, QWidget* field, const QStringList& keys = {});
    QWidget* addRow(int section, const QString& id, const QString& label, QLayout* field, const QStringList& keys = {});
    void finish();

    int sectionCount() const { return int(sections_.size()); }
    int currentSection() const { return current_; }
    void setCurrentSection(int section);
    QString sectionTitle(int section) const;
    bool sectionVisible(int section) const;
    QString filter() const;
    void setFilter(const QString& query);
    bool showKey(const QString& key);
    QWidget* rowOfKey(const QString& key) const;
    QWidget* target() const { return target_; }
    std::vector<QWidget*> matchedRows() const;
    QScrollArea* page(int section) const;
    QListWidget* sectionList() const { return list_; }
    QLineEdit* searchField() const { return search_; }

signals:
    void sectionChanged(int section);

private:
    struct Row {
        QWidget* widget;
        QLabel* label;
        QWidget* field;
        QLabel* group;
        QStringList keys;
    };
    struct Section {
        QString id;
        QScrollArea* scroll;
        QWidget* body;
        QVBoxLayout* layout;
        QLabel* group = nullptr;
        std::vector<Row> rows;
    };
    QWidget* insertRow(int section, const QString& id, const QString& label, QWidget* field, const QStringList& keys);
    QStringList rowTexts(int section, const Row& r) const;
    void applyFilter();
    static void mark(QWidget* row, const char* property, bool on);
    void clearTarget();

    QString prefix_;
    QLineEdit* search_ = nullptr;
    QListWidget* list_ = nullptr;
    QLabel* noMatch_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    std::vector<Section> sections_;
    int current_ = -1;
    QWidget* target_ = nullptr;
};

}
