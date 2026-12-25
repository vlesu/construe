// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include <QByteArray>
#include <QKeySequence>
#include <QList>
#include <QString>
#include <QStringList>

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::app_widgets {
class AppSettings;
}

namespace construe::app {

enum class KeyContext { All, Part, Sketch };

CONSTRUE_APP_SERVICE_API bool keyContextsOverlap(KeyContext a, KeyContext b);

struct KeyRow {
    QString id;
    QStringList records;
    KeyContext context = KeyContext::All;
    QStringList defaults;
    bool fixed = false;
    bool filter = false;
    QString constraintType;
    QString filterSetting;
};

CONSTRUE_APP_SERVICE_API const std::vector<KeyRow>& keyRows();
CONSTRUE_APP_SERVICE_API const KeyRow* keyRow(const QString& id);
CONSTRUE_APP_SERVICE_API QString keyRowTitle(const KeyRow& r, const QString& lang = QString());

CONSTRUE_APP_SERVICE_API QString normalizedKey(const QString& key);
CONSTRUE_APP_SERVICE_API bool keyForbidden(const QString& key);

class CONSTRUE_APP_SERVICE_API KeyMap {
public:
    using Overrides = std::map<QString, QStringList>;
    enum class Profile { Default, Industry, Custom };

    KeyMap() = default;
    explicit KeyMap(Overrides o);

    const Overrides& overrides() const { return overrides_; }
    void setOverrides(Overrides o);
    QStringList keys(const QString& id) const;
    bool assigned(const QString& id) const { return overrides_.count(id) > 0; }

    QStringList conflicts(const QString& id, const QString& key) const;
    bool assign(const QString& id, const QString& key);
    void reset(const QString& id);
    void resetAll() { overrides_.clear(); }

    Profile profile() const;
    void applyProfile(Profile p);

    QByteArray toFile() const;
    static std::optional<KeyMap> fromFile(const QByteArray& data, QString* error = nullptr, int* skipped = nullptr);

    QString settingText() const;
    static KeyMap fromSettings(const QString& commands, const std::map<QString, QString>& filterKeys);
    std::map<QString, QString> filterKeys() const;

    std::map<std::string, QString, std::less<>> recordKeys() const;

    struct Route {
        enum class Kind { None, Swallow, Deliver } kind = Kind::None;
        QString row;
        QString key;
    };
    Route route(KeyContext current, const QString& pressed) const;
    static QString deliveryKey(const KeyRow& r);

private:
    Overrides overrides_;
};

CONSTRUE_APP_SERVICE_API QList<QKeySequence> windowKeys(const QList<QKeySequence>& keys);

CONSTRUE_APP_SERVICE_API const KeyMap::Overrides& industryKeyProfile();

CONSTRUE_APP_SERVICE_API KeyMap keyMapOf(const app_widgets::AppSettings& s);
CONSTRUE_APP_SERVICE_API void storeKeyMap(app_widgets::AppSettings& s, const KeyMap& m);

}
