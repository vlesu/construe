// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/app_agent_export.h"

class QWidget;

namespace construe::app_agent {

class CONSTRUE_APP_AGENT_API AgentSettings {
public:
    virtual ~AgentSettings();
    virtual QWidget* widget() const = 0;
    virtual void refresh() = 0;
};
CONSTRUE_APP_AGENT_API AgentSettings* createAgentSettings(bool testMode, QWidget* parent = nullptr);

}
