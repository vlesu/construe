// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/portable.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace construe::app {

bool portableMarkerPresent(const QString& appDir) {
    return !appDir.isEmpty() && QFileInfo(QDir(appDir).filePath(PORTABLE_MARKER_FILE)).isFile();
}

bool writableDir(const QString& dir) {
    if (dir.isEmpty() || !QDir().mkpath(dir)) return false;
    QFile probe(QDir(dir).filePath(".write-test"));
    if (!probe.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    const bool written = probe.write("construe", 8) == 8;
    probe.close();
    return probe.remove() && written;
}

StorageLayout storageLayout(const QString& appDir, const QString& profileDataDir, const QString& profileCacheDir) {
    StorageLayout l;
    l.dataDir = profileDataDir;
    l.cacheDir = profileCacheDir;
    l.portable = portableMarkerPresent(appDir);
    if (!l.portable) return l;
    const QString beside = QDir(appDir).filePath(PORTABLE_DATA_DIR);
    if (writableDir(beside)) {
        l.beside = true;
        l.dataDir = beside;
        l.cacheDir = QDir(beside).filePath("cache");
    }
    l.settingsFile = QDir(l.dataDir).filePath(PORTABLE_SETTINGS_FILE);
    return l;
}

StorageLayout storageLayout() {
    static const StorageLayout layout = storageLayout(QCoreApplication::applicationDirPath(), QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation),
                                                      QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
    return layout;
}

std::unique_ptr<QSettings> openSettings(const StorageLayout& layout) {
    if (layout.settingsFile.isEmpty()) return std::make_unique<QSettings>("construe", "construe");
    QDir().mkpath(QFileInfo(layout.settingsFile).absolutePath());
    return std::make_unique<QSettings>(layout.settingsFile, QSettings::IniFormat);
}

}
