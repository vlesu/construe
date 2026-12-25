// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/agent_settings_widget.h"

#include "app_agent/agent_host.h"
#include "app_widgets/app_settings_api.h"
#include "app_widgets/messages.h"
#include "app_service/problem_report.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

namespace construe::app {

AgentSettingsWidget::AgentSettingsWidget(bool testMode, std::optional<api_net::ClientInfo> client, QWidget* parent)
    : QWidget(parent), testMode_(testMode), client_(std::move(client)) {
    setObjectName("agentSettings");
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    if (client_) {
        auto* who = new QLabel(text("ui.agent.setupClient", {{"client", QString::fromStdString(client_->client)},
                                                             {"key", QString::fromStdString(client_->clientId.empty() ? client_->session : client_->clientId)}}));
        who->setObjectName("agentSetupClient");
        who->setTextInteractionFlags(Qt::TextSelectableByMouse);
        v->addWidget(who);
        auto* hint = new QLabel(txt("ui.agent.setupHint"));
        hint->setWordWrap(true);
        v->addWidget(hint);
    }
    permissions_ = new QListWidget;
    permissions_->setObjectName("agentPermissions");
    v->addWidget(permissions_);
    auto* row = new QHBoxLayout;
    auto* add = new QPushButton(txt("ui.agent.addFolder"));
    add->setObjectName("agentAddFolder");
    auto* revoke = new QPushButton(txt("ui.agent.revoke"));
    revoke->setObjectName("agentRevoke");
    row->addWidget(add);
    row->addWidget(revoke);
    row->addStretch(1);
    v->addLayout(row);
    auto* tokenRow = new QHBoxLayout;
    token_ = new QLabel;
    token_->setObjectName("agentReportToken");
    auto* get = new QPushButton(txt("ui.agent.getToken"));
    get->setObjectName("agentGetToken");
    tokenRow->addWidget(token_, 1);
    tokenRow->addWidget(get);
    v->addLayout(tokenRow);
    auto* inputRow = new QHBoxLayout;
    tokenInput_ = new QLineEdit;
    tokenInput_->setObjectName("agentTokenInput");
    tokenInput_->setPlaceholderText(txt("ui.agent.tokenInput"));
    auto* set = new QPushButton(txt("ui.agent.setToken"));
    set->setObjectName("agentSetToken");
    inputRow->addWidget(tokenInput_, 1);
    inputRow->addWidget(set);
    v->addLayout(inputRow);
    connect(set, &QPushButton::clicked, this, [this] {
        if (!setReportTrustToken(app_widgets::AppSettings::shared(testMode_), tokenInput_->text())) {
            token_->setText(txt("ui.agent.tokenBad"));
            return;
        }
        tokenInput_->clear();
        refresh();
    });
    connect(add, &QPushButton::clicked, this, [this] {
        const QFileDialog::Options opt = QFileDialog::ShowDirsOnly | (testMode_ ? QFileDialog::DontUseNativeDialog : QFileDialog::Options());
        const QString dir = QFileDialog::getExistingDirectory(this, txt("ui.agent.chooseFolder"), {}, opt);
        if (!dir.isEmpty()) addFolder(dir);
    });
    connect(revoke, &QPushButton::clicked, this, [this] {
        const int row = permissions_->currentRow();
        AgentPermissions p = AgentAccess::shared().permissions();
        if (row < 0 || size_t(row) >= p.list().size()) return;
        p.revoke(size_t(row));
        AgentAccess::shared().setPermissions(p);
        refresh();
    });
    connect(get, &QPushButton::clicked, this, [] { AgentAccess::shared().openReport(); });
    refresh();
}

void AgentSettingsWidget::addFolder(const QString& folder) {
    if (client_) AgentAccess::shared().grantFolder(folder.toStdString(), client_->clientId, client_->client);
    else AgentAccess::shared().grantFolder(folder.toStdString());
    refresh();
}

void AgentSettingsWidget::refresh() {
    permissions_->clear();
    const AgentPermissions p = AgentAccess::shared().permissions();
    for (const auto& e : p.list())
        permissions_->addItem(QString("%1 — %2 (%3)").arg(QString::fromStdString(e.client.empty() ? e.clientId : e.client), QString::fromStdString(e.path),
                                                         txt(e.folder ? "ui.agent.folderScope" : "ui.agent.fileScope")));
    if (p.list().empty()) {
        permissions_->addItem(txt("ui.agent.noPermissions"));
        permissions_->item(0)->setFlags(Qt::NoItemFlags);
    }
    const ReportTrust t = loadReportTrust(app_widgets::AppSettings::shared(testMode_));
    if (!trustValid(t, QDateTime::currentDateTimeUtc())) token_->setText(txt("ui.agent.tokenNo"));
    else if (!t.expires.isValid()) token_->setText(txt("ui.agent.tokenForever"));
    else token_->setText(text("ui.agent.tokenYes", {{"date", QLocale().toString(t.expires.toLocalTime(), QLocale::ShortFormat)}}));
}

AgentSetupDialog::AgentSetupDialog(bool testMode, const api_net::ClientInfo& client, QWidget* parent) : QDialog(parent, Qt::Dialog) {
    setObjectName("agentSetupDialog");
    setWindowTitle(txt("ui.agent.setupTitle"));
    setModal(false);
    auto* v = new QVBoxLayout(this);
    settings_ = new AgentSettingsWidget(testMode, client);
    v->addWidget(settings_);
    auto* buttons = new QDialogButtonBox;
    auto* close = buttons->addButton(txt("ui.common.close"), QDialogButtonBox::AcceptRole);
    close->setObjectName("agentSetupClose");
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    v->addWidget(buttons);
    resize(560, 360);
}

}
