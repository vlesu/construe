// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_settings_api.h"
#include "app_widgets/initial_setup.h"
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

class AppSettings : public QObject, public app_widgets::AppSettings {
    Q_OBJECT
public:
    QObject* object() override { return this; }
    QMetaObject::Connection onChanged(QObject* receiver, std::function<void(const QString&)> slot) override;
    using Type = AppSettingsType;
    using Def = AppSettingsDef;
    static const std::vector<Def>& definitions();
    static const Def* find(const QString& key);
    static std::optional<QVariant> validate(const Def& d, const QVariant& v);
    static QVariant migrateLegacy(const Def& d, const QVariant& v);

    explicit AppSettings(std::unique_ptr<QSettings> store, QObject* parent = nullptr,
                         std::optional<QLocale::Territory> territory = std::nullopt);
    QVariant defaultValue(const Def& d) const;
    static AppSettings& shared(bool testMode);

    QVariant value(const QString& key) const;
    bool set(const QString& key, const QVariant& v);
    bool lastStandard(const QString& key, const QVariant& v) const;
    void resetToDefaults();
    bool isStored(const QString& key) const { return stored_.count(key) > 0; }

    QString windowGeometry(const QString& name) const;
    void setWindowGeometry(const QString& name, const QString& text);
    QString record(const QString& key) const;
    void setRecord(const QString& key, const QString& text);

    QString mouseProfile() const { return value("view/mouseProfile").toString(); }
    bool invertWheel() const { return value("view/invertWheel").toBool(); }
    bool autoSwitchPanels() const { return value("view/autoSwitchPanels").toBool(); }
    QString displayStyle() const { return value("view/displayStyle").toString(); }
    QString textFont() const { return value("fonts/textFont").toString(); }
    QStringList fontDirectories() const { return value("fonts/directories").toStringList(); }
    double healTolerance() const { return value("import/healTolerance").toString().toDouble(); }
    double roundTolerance() const { return value("import/roundTolerance").toString().toDouble(); }
    double recognizeBodySeconds() const { return value("import/recognizeBodyMinutes").toString().toDouble() * 60; }
    double recognizeProductSeconds() const {
        const double m = value("import/recognizeProductMinutes").toString().toDouble();
        return m > 0 ? m * 60 : 1e12;
    }
    double printClearance() const { return value("print/clearance").toString().toDouble(); }
    int computeThreads() const { return value("compute/threads").toString().toInt(); }
    int autosaveVersions() const { return value("autosave/versions").toString().toInt(); }
    int autosaveIntervalMs() const { return value("autosave/intervalMinutes").toString().toInt() * 60000; }
    bool libraryGost() const { return value("library/standardGost").toBool(); }
    bool libraryIso() const { return value("library/standardIso").toBool(); }
    std::vector<bool> libraryStandards() const {
        std::vector<bool> out;
        for (const auto& k : LIBRARY_STANDARD_KEYS) out.push_back(value(k).toBool());
        return out;
    }
    std::string connectionCut() const { return value("solutions/cut").toString().toStdString(); }
    std::map<std::string, std::string> titleBlockDefaults() const;
    std::string drawingFont(font::DrawingStandard s) const;

    QByteArray exportJson() const;
    using ImportResult = AppSettingsImportResult;
    ImportResult importJson(const QByteArray& data);

signals:
    void changed(const QString& key);

private:
    std::unique_ptr<QSettings> store_;
    std::map<QString, QVariant> values_;
    std::map<QString, QString> windows_;
    std::set<QString> stored_;
    std::optional<QLocale::Territory> territory_;
    std::map<QString, QString> records_;
};

}
