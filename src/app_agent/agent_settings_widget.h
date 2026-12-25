// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/app_agent_export.h"

#include "api_net/server.h"

#include <QDialog>
#include <QWidget>

#include <optional>

class QLabel;
class QLineEdit;
class QListWidget;

namespace construe::app {

class CONSTRUE_APP_AGENT_API AgentSettingsWidget : public QWidget {
    Q_OBJECT
public:
    AgentSettingsWidget(bool testMode, std::optional<api_net::ClientInfo> client, QWidget* parent = nullptr);
    void refresh();
    void addFolder(const QString& folder);

private:
    bool testMode_;
    std::optional<api_net::ClientInfo> client_;
    QListWidget* permissions_ = nullptr;
    QLabel* token_ = nullptr;
    QLineEdit* tokenInput_ = nullptr;
};

class CONSTRUE_APP_AGENT_API AgentSetupDialog : public QDialog {
    Q_OBJECT
public:
    AgentSetupDialog(bool testMode, const api_net::ClientInfo& client, QWidget* parent = nullptr);
    AgentSettingsWidget* settings() const { return settings_; }

private:
    AgentSettingsWidget* settings_ = nullptr;
};

}
