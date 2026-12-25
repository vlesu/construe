// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/app_settings.h"

#include "app_widgets/display_style.h"
#include "app_widgets/initial_setup.h"
#include "app_widgets/portable.h"
#include "api_drawing/presentation.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QStandardPaths>

#include <algorithm>

namespace construe::app {

const std::vector<AppSettings::Def>& AppSettings::definitions() {
    static const std::vector<Def> defs = [] {
        QStringList styles;
        for (DisplayStyle s : allDisplayStyles()) styles << styleName(s);
        return std::vector<Def>{
            {"view/mouseProfile", Type::String, QString("middleButton"), {"middleButton", "rightButton"}},
            {"view/invertWheel", Type::Bool, false, {}},
            {"view/displayStyle", Type::String, QString("shadedEdges"), styles},
            {"view/autoSwitchPanels", Type::Bool, true, {}},
            {"view/hiddenRibbonTabs", Type::StringList, QStringList(), {}},
            {"keys/selFilterAll", Type::String, QString(), {}},
            {"keys/selFilterFaces", Type::String, QString(), {}},
            {"keys/selFilterEdges", Type::String, QString(), {}},
            {"keys/selFilterVertices", Type::String, QString(), {}},
            {"keys/selFilterSketchesPlanes", Type::String, QString(), {}},
            {"keys/commands", Type::String, QString(), {}},
            {"fonts/textFont", Type::String, QString(), {}},
            {"fonts/directories", Type::StringList, QStringList(), {}},
            {"drawing/fontGost", Type::String, QString(), {}},
            {"drawing/fontIso", Type::String, QString(), {}},
            {"drawing/standard", Type::String, QString("gost"), {"gost", "iso", "ansi", "gb"}},
            {"drawing/projection", Type::String, QString("first"), {"first", "third"}},
            {"document/lengthUnit", Type::String, QString("mm"), {"mm", "in"}},
            {"import/healTolerance", Type::String, QString(HEAL_TOLERANCE_DEFAULT), HEAL_TOLERANCES},
            {"import/roundTolerance", Type::String, QString(ROUND_TOLERANCE_DEFAULT), ROUND_TOLERANCES},
            {"import/recognizeBodyMinutes", Type::String, QString(RECOGNIZE_BODY_MINUTES_DEFAULT), RECOGNIZE_MINUTES},
            {"import/recognizeProductMinutes", Type::String, QString(RECOGNIZE_PRODUCT_MINUTES_DEFAULT), RECOGNIZE_MINUTES},
            {"export/pdfCompress", Type::Bool, true, {}},
            {"export/dxfBinary", Type::Bool, false, {}},
            {"export/dxfPaperSpace", Type::Bool, false, {}},
            {"export/textLayer", Type::Bool, true, {}},
            {"save/embedGeometry", Type::Bool, true, {}},
            {"print/clearance", Type::String, QString(PRINT_CLEARANCE_DEFAULT), PRINT_CLEARANCES},
            {"report/email", Type::String, QString(), {}},
            {"update/lastCheck", Type::String, QString(), {}},
            {"library/userDirectory", Type::String, QString(), {}},
            {"library/directories", Type::StringList, QStringList(), {}},
            {"library/standardGost", Type::Bool, true, {}},
            {"library/standardIso", Type::Bool, true, {}},
            {"library/standardDin", Type::Bool, false, {}},
            {"library/standardAnsi", Type::Bool, false, {}},
            {"library/standardJis", Type::Bool, false, {}},
            {"library/standardGb", Type::Bool, false, {}},
            {"library/standardBs", Type::Bool, false, {}},
            {"solutions/cut", Type::String, QString("parts"), {"assembly", "parts"}},
            {"autosave/versions", Type::String, QString(AUTOSAVE_VERSIONS_DEFAULT), AUTOSAVE_VERSION_COUNTS},
            {"autosave/intervalMinutes", Type::String, QString(AUTOSAVE_INTERVAL_DEFAULT), AUTOSAVE_INTERVALS},
            {"ui/language", Type::String, QString("system"), {"system", "ru", "en"}},
            {"ui/decimalSeparator", Type::String, QString("language"), {"language", "comma", "point"}},
            {"ui/theme", Type::String, QString("light"), {"light", "dark", "system"}},
            {"compute/threads", Type::String, QString("auto"), COMPUTE_THREAD_VALUES},
        };
    }();
    static const std::vector<Def> all = [] {
        std::vector<Def> v = defs;
        for (const QString& k : TITLE_BLOCK_DEFAULT_KEYS) v.push_back({"titleBlock/" + k, Type::String, QString(), {}});
        return v;
    }();
    return all;
}

const AppSettings::Def* AppSettings::find(const QString& key) {
    for (const auto& d : definitions())
        if (d.key == key) return &d;
    return nullptr;
}

std::optional<QVariant> AppSettings::validate(const Def& d, const QVariant& v) {
    switch (d.type) {
    case Type::Bool:
        if (v.typeId() != QMetaType::Bool) return std::nullopt;
        return v;
    case Type::String: {
        if (v.typeId() != QMetaType::QString) return std::nullopt;
        const QString s = v.toString();
        if (!d.allowed.isEmpty() && !d.allowed.contains(s)) return std::nullopt;
        return QVariant(s);
    }
    case Type::StringList: {
        if (v.typeId() == QMetaType::QStringList) return v;
        if (v.typeId() != QMetaType::QVariantList) return std::nullopt;
        QStringList out;
        for (const QVariant& x : v.toList()) {
            if (x.typeId() != QMetaType::QString) return std::nullopt;
            out << x.toString();
        }
        return QVariant(out);
    }
    }
    return std::nullopt;
}

namespace {
struct LegacyValue {
    const char* key;
    const char* legacy;
    const char* current;
};
const LegacyValue LEGACY_VALUES[] = {
    {"view/mouseProfile", "solidworks", "middleButton"},
    {"view/mouseProfile", "onshape", "rightButton"},
};
}

QVariant AppSettings::migrateLegacy(const Def& d, const QVariant& v) {
    if (v.typeId() != QMetaType::QString) return v;
    for (const auto& l : LEGACY_VALUES)
        if (d.key == QLatin1String(l.key) && v.toString() == QLatin1String(l.legacy)) return QString(l.current);
    return v;
}

namespace {
QVariant fromStore(const AppSettings::Def& d, const QVariant& v) {
    if (d.type == AppSettings::Type::Bool && v.typeId() == QMetaType::QString) {
        if (v.toString() == "true") return true;
        if (v.toString() == "false") return false;
    }
    if (d.type == AppSettings::Type::StringList && v.typeId() == QMetaType::QString) return QStringList{v.toString()};
    return v;
}
}

AppSettings::AppSettings(std::unique_ptr<QSettings> store, QObject* parent, std::optional<QLocale::Territory> territory)
    : QObject(parent), store_(std::move(store)), territory_(territory) {
    for (const auto& d : definitions()) {
        values_[d.key] = defaultValue(d);
        if (!store_ || !store_->contains(d.key)) continue;
        stored_.insert(d.key);
        const QVariant stored = fromStore(d, store_->value(d.key));
        const QVariant current = migrateLegacy(d, stored);
        if (auto v = validate(d, current)) {
            values_[d.key] = *v;
            if (current != stored) store_->setValue(d.key, *v);
        }
    }
    if (std::none_of(LIBRARY_STANDARD_KEYS.begin(), LIBRARY_STANDARD_KEYS.end(), [&](const QString& k) { return values_[k].toBool(); })) {
        for (const char* k : {"library/standardGost", "library/standardIso"}) {
            values_[k] = true;
            if (store_) store_->setValue(k, true);
        }
    }
}

AppSettings& AppSettings::shared(bool testMode) {
    static QPointer<AppSettings> instance;
    if (!instance) {
        if (testMode) instance = new AppSettings(nullptr, QCoreApplication::instance());
        else instance = new AppSettings(openSettings(storageLayout()), QCoreApplication::instance(), QLocale::system().territory());
    }
    return *instance;
}

QVariant AppSettings::defaultValue(const Def& d) const {
    if (!territory_) return d.defaultValue;
    if (d.key == "drawing/standard") return initialSetupDefaults(*territory_).drawingStandard;
    if (d.key == "drawing/projection") return initialSetupDefaults(*territory_).projection;
    if (d.key == "document/lengthUnit") return initialSetupDefaults(*territory_).lengthUnit;
    return d.defaultValue;
}

bool AppSettings::lastStandard(const QString& key, const QVariant& v) const {
    if (!LIBRARY_STANDARD_KEYS.contains(key) || v.toBool()) return false;
    for (const auto& k : LIBRARY_STANDARD_KEYS)
        if (k != key && value(k).toBool()) return false;
    return true;
}

QVariant AppSettings::value(const QString& key) const {
    auto it = values_.find(key);
    return it != values_.end() ? it->second : QVariant();
}

bool AppSettings::set(const QString& key, const QVariant& v0) {
    const Def* d = find(key);
    if (!d) return false;
    const auto v = validate(*d, v0);
    if (!v || lastStandard(key, *v)) return false;
    if (store_) store_->setValue(key, *v);
    stored_.insert(key);
    if (values_[key] == *v) return true;
    values_[key] = *v;
    emit changed(key);
    return true;
}

void AppSettings::resetToDefaults() {
    for (const auto& d : definitions()) set(d.key, defaultValue(d));
    windows_.clear();
    if (store_) store_->remove("windows");
    for (const QString& k : REPORT_RECORD_KEYS) setRecord(k, QString());
    setRecord("initialSetup/version", QString());
    stored_.clear();
}

QString AppSettings::record(const QString& key) const {
    if (auto it = records_.find(key); it != records_.end()) return it->second;
    return store_ ? store_->value(key).toString() : QString();
}

void AppSettings::setRecord(const QString& key, const QString& text) {
    records_[key] = text;
    if (!store_) return;
    if (text.isEmpty()) store_->remove(key);
    else store_->setValue(key, text);
}

QString AppSettings::windowGeometry(const QString& name) const {
    if (auto it = windows_.find(name); it != windows_.end()) return it->second;
    return store_ ? store_->value("windows/" + name).toString() : QString();
}

void AppSettings::setWindowGeometry(const QString& name, const QString& text) {
    windows_[name] = text;
    if (store_) store_->setValue("windows/" + name, text);
}

std::map<std::string, std::string> AppSettings::titleBlockDefaults() const {
    std::map<std::string, std::string> out;
    for (const QString& k : TITLE_BLOCK_DEFAULT_KEYS) {
        const QString v = value("titleBlock/" + k).toString().trimmed();
        if (!v.isEmpty()) out[k.toStdString()] = v.toStdString();
    }
    return out;
}

std::string AppSettings::drawingFont(font::DrawingStandard s) const {
    const QString v = value(s == font::DrawingStandard::Iso ? "drawing/fontIso" : "drawing/fontGost").toString();
    if (!v.isEmpty()) {
        const auto names = api_drawing::Presentation::fonts();
        for (const auto& n : names)
            if (QString::fromStdString(n).compare(v, Qt::CaseInsensitive) == 0) return n;
    }
    return api_drawing::Presentation::defaultDrawingFont(s);
}

namespace {
QByteArray jsonText(const QJsonValue& v) {
    const QByteArray s = QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact);
    return s.mid(1, s.size() - 2);
}
}

QByteArray AppSettings::exportJson() const {
    QByteArray body = "{\n  \"construe-settings\": 1,\n  \"settings\": {\n";
    const auto& defs = definitions();
    for (size_t i = 0; i < defs.size(); ++i) {
        const auto& d = defs[i];
        QJsonValue jv;
        if (d.type == Type::Bool) jv = value(d.key).toBool();
        else if (d.type == Type::String) jv = value(d.key).toString();
        else jv = QJsonArray::fromStringList(value(d.key).toStringList());
        body += "    " + jsonText(d.key) + ": " + jsonText(jv) + (i + 1 < defs.size() ? ",\n" : "\n");
    }
    body += "  }\n}\n";
    return body;
}

AppSettings::ImportResult AppSettings::importJson(const QByteArray& data) {
    ImportResult r;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return r;
    const QJsonObject root = doc.object();
    if (!root.value("construe-settings").isDouble() || root.value("construe-settings").toDouble() != 1 || !root.value("settings").isObject())
        return r;
    r.isSettings = true;
    const QJsonObject settings = root.value("settings").toObject();
    QStringList keys = settings.keys();
    std::stable_sort(keys.begin(), keys.end(), [&](const QString& a, const QString& b) {
        return data.indexOf(jsonText(a)) < data.indexOf(jsonText(b));
    });
    for (const QString& k : keys) {
        const Def* d = find(k);
        if (!d) {
            r.skipped.push_back({k, true});
            continue;
        }
        const QVariant v = migrateLegacy(*d, settings.value(k).toVariant());
        if (!validate(*d, v) || !set(k, v)) {
            r.skipped.push_back({k, false});
            continue;
        }
        ++r.applied;
    }
    return r;
}

std::vector<std::string> fontLibraryDirectories(const QString& dataDir, const QStringList& userDirs, const QStringList& systemDirs) {
#ifdef Q_OS_WIN
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    QStringList system;
    for (const QString& d : systemDirs) system << QDir::cleanPath(QDir::fromNativeSeparators(d));
    std::vector<std::string> dirs;
    if (!dataDir.isEmpty()) {
        const QString own = QDir::cleanPath(dataDir + "/fonts");
        QDir().mkpath(own);
        dirs.push_back(own.toStdString());
    }
    for (const QString& d : userDirs) {
        const QString c = QDir::cleanPath(QDir::fromNativeSeparators(d));
        if (!c.isEmpty() && !system.contains(c, cs)) dirs.push_back(c.toStdString());
    }
    for (auto& d : api_drawing::Presentation::defaultFontDirectories()) dirs.push_back(d);
    return dirs;
}

QStringList systemFontDirectories() { return QStandardPaths::standardLocations(QStandardPaths::FontsLocation); }

}
