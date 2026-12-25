// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/agent_host.h"
#include "app_agent/human_log.h"

#include <QObject>

#include <functional>

class QTimer;

namespace construe::app {

class View;

class WindowAgentDocument : public QObject, public AgentDocument {
    Q_OBJECT
public:
    WindowAgentDocument(QWidget* window, View* view, std::function<api::Session&()> session);
    ~WindowAgentDocument() override;
    void newDocument();

    std::string agentDocumentId() const override { return id_; }
    uint64_t agentGeneration() const override { return generation_; }
    api::Session& agentSession() override { return session_(); }
    std::string agentTitle() const override;
    Json agentSelection() const override;
    Json agentHumanLog(std::optional<double> seconds, size_t limit) const override;
    QWidget* agentWindow() override { return window_; }
    void agentClose() override;
    void agentSaved() override {
        if (onSaved) onSaved();
    }
    HumanLog& humanLog() { return log_; }
    std::function<void()> onClose, onSaved;

private:
    void clicked(const QPoint& pos, Qt::MouseButton button);
    void selectionChanged();
    void cameraSettled();

    QWidget* window_;
    View* view_;
    std::function<api::Session&()> session_;
    std::string id_;
    uint64_t generation_ = 1;
    HumanLog log_;
    QTimer* settle_ = nullptr;
};

HumanLog::Target agentTarget(int kind, const std::string& body, const std::string& name);

}
