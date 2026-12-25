// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include "app_widgets/app_settings_api.h"
#include "app_service/key_map.h"

#include <QKeySequenceEdit>
#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace construe::app {

class CONSTRUE_APP_SERVICE_API PhysicalKeyEdit : public QKeySequenceEdit {
    Q_OBJECT
public:
    explicit PhysicalKeyEdit(QWidget* parent = nullptr);

protected:
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
};

class CONSTRUE_APP_SERVICE_API KeyBindingsEditor : public QWidget {
    Q_OBJECT
public:
    KeyBindingsEditor(app_widgets::AppSettings& settings, bool testMode, QWidget* parent = nullptr);
    void sync();
    bool requestAssign(const QString& rowId, const QString& key);
    QString currentRow() const;
    void selectRow(const QString& rowId);
    void resetView();

signals:
    void reverted();

private:
    void rebuild();
    QString builtLanguage_;
    void applyFilter();
    void showCurrent();
    void exportKeys();
    void importKeys();
    void showConflict(const QString& rowId, const QString& key, const QStringList& holders);
    void hideConflict();
    void say(const QString& t);

    app_widgets::AppSettings& settings_;
    bool testMode_;
    bool syncing_ = false;
    QComboBox* profile_ = nullptr;
    QLineEdit* search_ = nullptr;
    QTableWidget* table_ = nullptr;
    PhysicalKeyEdit* edit_ = nullptr;
    QWidget* conflict_ = nullptr;
    QLabel* conflictText_ = nullptr;
    QLabel* message_ = nullptr;
    QPushButton* resetOne_ = nullptr;
    QString pendingRow_, pendingKey_;
};

}
