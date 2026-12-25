// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "font/font.h"

#include <QLocale>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace construe::app {

inline const QStringList LIBRARY_STANDARD_KEYS = {"library/standardGost", "library/standardIso", "library/standardDin",
                                                  "library/standardAnsi", "library/standardJis", "library/standardGb",
                                                  "library/standardBs"};

struct RibbonTabName {
    const char* id;
    const char* label;
};
inline constexpr RibbonTabName RIBBON_TABS[] = {
    {"part", "ui.common.part"}, {"sketch", "ui.common.sketch"}, {"assembly", "ui.common.assembly"}, {"drawing", "ui.ribbon.drawing"}};
inline bool ribbonTabLastShown(const QStringList& hidden, const QString& id) {
    int shown = 0;
    bool self = false;
    for (const auto& t : RIBBON_TABS)
        if (!hidden.contains(QLatin1String(t.id))) ++shown, self = self || id == QLatin1String(t.id);
    return self && shown == 1;
}
inline QStringList ribbonTabsHidden(const QStringList& hidden, const QString& id, bool hide) {
    if (hide && ribbonTabLastShown(hidden, id)) return hidden;
    QStringList out;
    for (const auto& t : RIBBON_TABS) {
        const QString k = QLatin1String(t.id);
        if (k == id ? hide : hidden.contains(k)) out << k;
    }
    return out;
}

inline const QStringList HEAL_TOLERANCES = {"0", "0.01", "0.05", "0.1", "0.5"};
inline constexpr const char* HEAL_TOLERANCE_DEFAULT = "0.05";
inline const QStringList ROUND_TOLERANCES = {"0", "0.0001", "0.001", "0.01", "0.1"};
inline constexpr const char* ROUND_TOLERANCE_DEFAULT = "0.001";
inline const QStringList RECOGNIZE_MINUTES = {"0", "1", "2", "5", "10", "30", "60"};
inline constexpr const char* RECOGNIZE_BODY_MINUTES_DEFAULT = "5";
inline constexpr const char* RECOGNIZE_PRODUCT_MINUTES_DEFAULT = "5";
inline const QStringList PRINT_CLEARANCES = {"0", "0.05", "0.1", "0.15", "0.2", "0.25", "0.3", "0.4", "0.5"};
inline constexpr const char* PRINT_CLEARANCE_DEFAULT = "0.2";
inline const QStringList COMPUTE_THREAD_VALUES = {"auto", "1", "2", "3", "4"};
inline const QStringList AUTOSAVE_VERSION_COUNTS = {"1", "5", "10", "20", "30", "50", "100"};
inline constexpr const char* AUTOSAVE_VERSIONS_DEFAULT = "30";
inline const QStringList AUTOSAVE_INTERVALS = {"1", "2", "3", "5", "10", "15", "30"};
inline constexpr const char* AUTOSAVE_INTERVAL_DEFAULT = "1";

inline const QStringList TITLE_BLOCK_DEFAULT_KEYS = {
    "organization", "developer",  "developerDate",   "checker",  "checkerDate", "techControl", "techControlDate", "extraRole", "extraName",
    "extraDate",    "normControl", "normControlDate", "approver", "approverDate", "department", "issueDate",       "language"};

inline const QStringList REPORT_RECORD_KEYS = {"report/installation", "report/trust", "report/trustExpires"};

CONSTRUE_APP_WIDGETS_API std::vector<std::string> fontLibraryDirectories(const QString& dataDir, const QStringList& userDirs, const QStringList& systemDirs);
CONSTRUE_APP_WIDGETS_API QStringList systemFontDirectories();

enum class AppSettingsType { String, Bool, StringList };

struct AppSettingsDef {
    QString key;
    AppSettingsType type;
    QVariant defaultValue;
    QStringList allowed;
};

struct AppSettingsImportResult {
    bool isSettings = false;
    int applied = 0;
    struct Skip {
        QString key;
        bool unknown = false;
    };
    std::vector<Skip> skipped;
};

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API AppSettings {
public:
    using Type = app::AppSettingsType;
    using Def = app::AppSettingsDef;
    using ImportResult = app::AppSettingsImportResult;
    virtual ~AppSettings();
    virtual QObject* object() = 0;
    static const std::vector<Def>& definitions();
    static const Def* find(const QString& key);
    static std::optional<QVariant> validate(const Def& d, const QVariant& v);
    static QVariant migrateLegacy(const Def& d, const QVariant& v);
    virtual QVariant defaultValue(const Def& d) const = 0;
    static AppSettings& shared(bool testMode);
    virtual QVariant value(const QString& key) const = 0;
    virtual bool set(const QString& key, const QVariant& v) = 0;
    virtual bool lastStandard(const QString& key, const QVariant& v) const = 0;
    virtual void resetToDefaults() = 0;
    virtual bool isStored(const QString& key) const = 0;
    virtual QString windowGeometry(const QString& name) const = 0;
    virtual void setWindowGeometry(const QString& name, const QString& text) = 0;
    virtual QString record(const QString& key) const = 0;
    virtual void setRecord(const QString& key, const QString& text) = 0;
    virtual QString mouseProfile() const = 0;
    virtual bool invertWheel() const = 0;
    virtual bool autoSwitchPanels() const = 0;
    virtual QString displayStyle() const = 0;
    virtual QString textFont() const = 0;
    virtual QStringList fontDirectories() const = 0;
    virtual double healTolerance() const = 0;
    virtual double roundTolerance() const = 0;
    virtual double recognizeBodySeconds() const = 0;
    virtual double recognizeProductSeconds() const = 0;
    virtual double printClearance() const = 0;
    virtual int computeThreads() const = 0;
    virtual int autosaveVersions() const = 0;
    virtual int autosaveIntervalMs() const = 0;
    virtual bool libraryGost() const = 0;
    virtual bool libraryIso() const = 0;
    virtual std::vector<bool> libraryStandards() const = 0;
    virtual std::string connectionCut() const = 0;
    virtual std::map<std::string, std::string> titleBlockDefaults() const = 0;
    virtual std::string drawingFont(font::DrawingStandard s) const = 0;
    virtual QByteArray exportJson() const = 0;
    virtual ImportResult importJson(const QByteArray& data) = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void(const QString&)> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API AppSettings* createAppSettings(std::unique_ptr<QSettings> store, QObject* parent = nullptr, std::optional<QLocale::Territory> territory = std::nullopt);

}
