// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QString>
#include <QStringList>

namespace construe::app {

enum class Harness { ClaudeDesktop, ClaudeCode, Codex };

QString harnessName(Harness h);
QString harnessConfigPath(Harness h);

inline constexpr const char* CLAUDE_CODE_TOOLS_RULE = "mcp__construe";

QString harnessPermissionPath(Harness h);

struct ConfigWrite {
    bool ok = false;
    QString path;
    QString detail;
    QString permissionPath;
    QString deniedRule;
};
ConfigWrite writeHarnessConfig(Harness h, const QString& program);

struct ConfigRefresh {
    QStringList rewritten;
    QStringList failed;
};
ConfigRefresh refreshHarnessConfigs(const QString& program, const QStringList& ownCommands);
QString connectionSettingsText(const QString& program, const QString& commandLabel, const QString& serverLabel);

}
