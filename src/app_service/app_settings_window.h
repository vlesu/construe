// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include "app_widgets/app_settings_api.h"
#include "app_widgets/path_list_edit_api.h"
#include "app_service/settings_pages.h"

#include <QCheckBox>
#include <QComboBox>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>
#include <map>

namespace construe::app {

class KeyBindingsEditor;

class BasicSettingsFields;

class CONSTRUE_APP_SERVICE_API AppSettingsWindow : public QWidget {
    Q_OBJECT
public:
    enum Section { SectionBasic = 0, SectionGeneral = 1, SectionFiles = 2, SectionDrawings = 3, SectionLibrary = 4, SectionAgents = 5 };
    AppSettingsWindow(app_widgets::AppSettings& settings, bool testMode, QWidget* parent);
    void showSection(int section);
    bool showSetting(const QString& key);
    SettingsPages* pages() const { return pages_; }
    BasicSettingsFields* basicFields() const { return basic_; }
    void setAgentsPage(QWidget* page, std::function<void()> refresh);
    void resetView();
    void sync();
    QString message() const { return message_->text(); }
    KeyBindingsEditor* keyEditor() const { return keyEditor_; }

signals:
    void resetLayoutRequested();

private:
    void fillFontCombo(QComboBox* c, const QString& autoFont, const QString& current);
    void exportSettings();
    void importSettings();
    void chooseUserLibraryDir();

    app_widgets::AppSettings& settings_;
    bool testMode_;
    bool syncing_ = false;
    SettingsPages* pages_ = nullptr;
    QComboBox* mouse_ = nullptr;
    QCheckBox* invert_ = nullptr;
    QCheckBox* autoPanels_ = nullptr;
    QCheckBox* pdfCompress_ = nullptr;
    QCheckBox* embedGeometry_ = nullptr;
    QCheckBox* textLayer_ = nullptr;
    QCheckBox* dxfPaperSpace_ = nullptr;
    QCheckBox* dxfBinary_ = nullptr;
    QComboBox* style_ = nullptr;
    QComboBox* textFont_ = nullptr;
    app_widgets::PathListEdit* dirs_ = nullptr;
    QComboBox* gost_ = nullptr;
    QComboBox* iso_ = nullptr;
    QComboBox* heal_ = nullptr;
    QComboBox* round_ = nullptr;
    QComboBox* recBody_ = nullptr;
    QComboBox* recProduct_ = nullptr;
    QLineEdit* libUser_ = nullptr;
    app_widgets::PathListEdit* libDirs_ = nullptr;
    QVBoxLayout* agentsBox_ = nullptr;
    std::function<void()> agentsRefresh_;
    QComboBox* printClearance_ = nullptr;
    QComboBox* connectionCut_ = nullptr;
    BasicSettingsFields* basic_ = nullptr;
    std::map<QString, QWidget*> basicRows_;
    QComboBox* theme_ = nullptr;
    QComboBox* computeThreads_ = nullptr;
    QComboBox* autosaveVersions_ = nullptr;
    QComboBox* autosaveInterval_ = nullptr;
    std::map<QString, QLineEdit*> titleBlock_;
    std::map<QString, QKeySequenceEdit*> keys_;
    KeyBindingsEditor* keyEditor_ = nullptr;
    QLabel* message_ = nullptr;
};

}
