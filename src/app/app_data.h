// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

#include "app/autosave_versions.h"

#include <optional>
#include <vector>

namespace construe::app {

inline constexpr int RECENT_FILES_MAX = 10;
inline constexpr const char* VERSIONS_DIR = "versions";
inline constexpr int VERSIONS_KEEP_DAYS = 90;

QStringList addRecent(QStringList list, const QString& path);
QStringList removeRecent(QStringList list, const QString& path);
QStringList loadRecent(const QString& dir);
bool saveRecent(const QString& dir, const QStringList& list);

struct Recovery {
    QString copyPath;
    std::optional<QString> original;
    QDateTime savedAt;
    qint64 pid = 0;
    int window = 0;
};

QString commandLineDocument(const QStringList& arguments);

enum class OpenKind { Document, Fcstd, ImportSolid, ImportMesh, Unknown };
OpenKind openKindOf(const QString& path);
bool isAutosaveVersion(const QString& versionsDir, const QString& path);

bool writeRecovery(const QString& dir, qint64 pid, int window, const QByteArray& documentText, const std::optional<QString>& original,
                   const QDateTime& savedAt);
std::vector<Recovery> findRecoveries(const QString& dir, qint64 ownPid);
QString newestRecoveryCopy(const QString& dir, qint64 pid);
std::optional<QString> recoveryOriginal(const QString& copyPath);
void removeRecovery(const QString& dir, qint64 pid, int window);

}
