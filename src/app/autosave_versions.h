// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app/app_export.h"

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>

#include <optional>

namespace construe::app {

CONSTRUE_APP_API QString versionsFolderForPath(const QString& documentPath);
CONSTRUE_APP_API QString versionsFolderForNew(const QString& versionsDir, const QDateTime& at);
CONSTRUE_APP_API QStringList listVersions(const QString& folderPath);
CONSTRUE_APP_API QString writeVersion(const QString& versionsDir, const QString& folder, const QString& base,
                                      const QByteArray& documentText, const std::optional<QString>& original,
                                      const QDateTime& at, int keep);
CONSTRUE_APP_API void touchVersions(const QString& versionsDir, const QString& folder, const std::optional<QString>& original,
                                    const QDateTime& at);
CONSTRUE_APP_API std::optional<QString> versionOriginal(const QString& versionsDir, const QString& path);
CONSTRUE_APP_API QStringList removeStaleVersions(const QString& versionsDir, const QDateTime& now, int days);

}
