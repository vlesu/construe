// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QSettings>
#include <QString>

#include <memory>

namespace construe::app {

inline constexpr const char* PORTABLE_MARKER_FILE = "construe-portable.txt";
inline constexpr const char* PORTABLE_DATA_DIR = "construe-data";
inline constexpr const char* PORTABLE_SETTINGS_FILE = "settings.ini";

struct StorageLayout {
    bool portable = false;
    bool beside = false;
    QString dataDir;
    QString cacheDir;
    QString settingsFile;
};

CONSTRUE_APP_WIDGETS_API bool portableMarkerPresent(const QString& appDir);
CONSTRUE_APP_WIDGETS_API bool writableDir(const QString& dir);
CONSTRUE_APP_WIDGETS_API StorageLayout storageLayout(const QString& appDir, const QString& profileDataDir, const QString& profileCacheDir);
CONSTRUE_APP_WIDGETS_API StorageLayout storageLayout();
CONSTRUE_APP_WIDGETS_API std::unique_ptr<QSettings> openSettings(const StorageLayout& layout);

}
