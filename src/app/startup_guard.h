// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QString>
#include <QStringList>

namespace construe::app {

inline constexpr int STARTUP_FAILURE_EXIT = 3;

void installStartupGuard(const QString& dataDir, const QStringList& args);
void reportStartupFailure(const QString& text);
void endStartupGuard();
QString startDataDir(int argc, char** argv, bool profile);
QStringList startArgs(int argc, char** argv);

}
