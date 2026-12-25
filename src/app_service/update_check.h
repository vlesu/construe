// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QUrl>

#include <compare>
#include <functional>
#include <map>
#include <optional>

namespace construe::app {

inline constexpr const char* UPDATE_BASE_URL = "https://construe.vlesu.com/updates/";
inline constexpr const char* UPDATE_URL_ENV = "CONSTRUE_UPDATE_URL";
inline constexpr const char* UPDATE_PAGE_URL = "https://construe.vlesu.com/";
inline constexpr const char* FLATPAK_APP_ID = "com.vlesu.construe";
inline constexpr const char* APPIMAGE_ENV = "APPIMAGE";
inline constexpr qint64 UPDATE_CHECK_INTERVAL_S = 7LL * 24 * 3600;
inline constexpr int UPDATE_START_DELAY_MS = 5000;
inline constexpr int UPDATE_CHECK_TIMEOUT_MS = 15000;
inline constexpr qint64 UPDATE_INFO_MAX_BYTES = 65536;
inline constexpr qsizetype UPDATE_URL_MAX_CHARS = 2048;
inline constexpr int UPDATE_DOWNLOAD_STALL_MS = 60000;
inline constexpr qint64 UPDATE_MAX_INSTALLER_BYTES = 1024LL * 1024 * 1024;
inline constexpr int UPDATE_NOTES_MAX_CHARS = 4000;
CONSTRUE_APP_SERVICE_API int updateFormatVersion();
inline constexpr const char* UPDATE_LAST_CHECK_KEY = "update/lastCheck";

inline constexpr qint64 BUILD_NUMBER_MAX = 999999999999LL;
inline constexpr int PRERELEASE_MAX_CHARS = 32;
struct CONSTRUE_APP_SERVICE_API AppVersion {
    int major = 0, minor = 0, patch = 0;
    qint64 build = 0;
    QString prerelease;
    bool operator==(const AppVersion&) const = default;
    std::strong_ordering operator<=>(const AppVersion& other) const;
};

CONSTRUE_APP_SERVICE_API std::strong_ordering comparePrerelease(const QString& a, const QString& b);
CONSTRUE_APP_SERVICE_API bool validPrerelease(const QString& label);

CONSTRUE_APP_SERVICE_API AppVersion currentVersion();
CONSTRUE_APP_SERVICE_API QString currentCommit();
CONSTRUE_APP_SERVICE_API std::optional<AppVersion> parseVersion(const QString& text);
CONSTRUE_APP_SERVICE_API QString versionString(const AppVersion& v);
CONSTRUE_APP_SERVICE_API QDateTime buildDateTime(qint64 build);
CONSTRUE_APP_SERVICE_API QString buildTag(qint64 build);
CONSTRUE_APP_SERVICE_API QString versionText(const AppVersion& v);
CONSTRUE_APP_SERVICE_API QString packageVersion(const AppVersion& v, const QString& commit);
CONSTRUE_APP_SERVICE_API QString packageVersion();

enum class PackageFormat { Setup, AppImage, Flatpak, Dmg, None, Zip };
CONSTRUE_APP_SERVICE_API QString updateOs();
CONSTRUE_APP_SERVICE_API PackageFormat packageFormat();
CONSTRUE_APP_SERVICE_API void setPortableMode(bool portable);
CONSTRUE_APP_SERVICE_API std::optional<PackageFormat> parsePackageFormat(const QString& name);
CONSTRUE_APP_SERVICE_API QString packageFormatName(PackageFormat f);
CONSTRUE_APP_SERVICE_API bool formatFitsOs(PackageFormat f, const QString& os);
CONSTRUE_APP_SERVICE_API void setUpdateTargetForTest(const QString& os, PackageFormat format);
CONSTRUE_APP_SERVICE_API bool formatDownloads(PackageFormat f);
CONSTRUE_APP_SERVICE_API QString flatpakUpdateCommand();

CONSTRUE_APP_SERVICE_API QString updateBaseUrl();
CONSTRUE_APP_SERVICE_API QString updateUrl(const QString& folder);
CONSTRUE_APP_SERVICE_API QString updateUrl();
CONSTRUE_APP_SERVICE_API QString updateFolder(const QString& os, const QString& arch);
CONSTRUE_APP_SERVICE_API QString buildArch();
CONSTRUE_APP_SERVICE_API bool updateUrlOverridden();

struct PackageRef {
    QUrl url;
    QByteArray sha256;
    qint64 size = 0;
};
struct UpdateInfo {
    AppVersion version;
    QUrl url;
    QByteArray sha256;
    qint64 size = 0;
    QString notes;
    std::map<QString, QString> notesByLanguage;
    std::optional<PackageRef> zip;
};
CONSTRUE_APP_SERVICE_API std::optional<UpdateInfo> parseUpdateInfo(const QByteArray& body, const QUrl& base);
CONSTRUE_APP_SERVICE_API std::optional<UpdateInfo> offerFor(const UpdateInfo& info, PackageFormat format);
CONSTRUE_APP_SERVICE_API QString displayNotes(const QString& notes);
CONSTRUE_APP_SERVICE_API QString notesFor(const UpdateInfo& info, const QString& lang);

CONSTRUE_APP_SERVICE_API bool updateCheckDue(const QString& lastCheck, const QDateTime& now);
CONSTRUE_APP_SERVICE_API QString updateCheckStamp(const QDateTime& now);

CONSTRUE_APP_SERVICE_API QString packageFileName(const UpdateInfo& info, PackageFormat format);
CONSTRUE_APP_SERVICE_API QString defaultUpdateDownloadDir();
CONSTRUE_APP_SERVICE_API bool openExternally(const QUrl& url);
CONSTRUE_APP_SERVICE_API QString defaultUpdateSaveDir();
CONSTRUE_APP_SERVICE_API QString replaceableAppImage();
CONSTRUE_APP_SERVICE_API bool makeExecutable(const QString& path);
CONSTRUE_APP_SERVICE_API bool replaceAppImage(const QString& downloaded, const QString& target);

enum class UpdateAction { RunInstaller, OpenDiskImage, RestartAppImage, OpenPage };
enum class LaunchResult { Launched, Failed, Unsupported };
CONSTRUE_APP_SERVICE_API LaunchResult runUpdateAction(UpdateAction action, const QString& arg);
CONSTRUE_APP_SERVICE_API std::optional<UpdateAction> installAction(PackageFormat format);
CONSTRUE_APP_SERVICE_API void setUpdateActionForTest(std::function<bool(UpdateAction, const QString&)> action);

}
