// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/initial_setup.h"
#include "app_widgets/initial_setup_version.h"

#include <algorithm>
#include <initializer_list>
#include <iterator>

namespace construe::app {

namespace {

enum Sys { Gost, Iso, Din, Ansi, Jis, Gb, Bs };

std::vector<bool> systems(std::initializer_list<Sys> on) {
    std::vector<bool> v(size_t(LIBRARY_STANDARD_KEYS.size()), false);
    for (Sys s : on) v[size_t(s)] = true;
    return v;
}

struct CountryRow {
    std::initializer_list<QLocale::Territory> territories;
    const char* language;
    const char* separator;
    const char* standard;
    const char* projection;
    const char* unit;
    std::initializer_list<Sys> systems;
};

const CountryRow INITIAL_SETUP_COUNTRIES[] = {
    {{QLocale::Russia, QLocale::Belarus, QLocale::Kazakhstan, QLocale::Kyrgyzstan, QLocale::Tajikistan, QLocale::Uzbekistan, QLocale::Armenia},
     "ru", "comma", "gost", "first", "mm", {Gost, Iso}},
    {{QLocale::UnitedStates}, "en", "point", "ansi", "third", "in", {Iso, Ansi}},
    {{QLocale::China}, "en", "point", "gb", "first", "mm", {Iso, Gb}},
    {{QLocale::Germany, QLocale::Austria, QLocale::Switzerland}, "en", "comma", "iso", "first", "mm", {Iso, Din}},
    {{QLocale::Japan}, "en", "point", "iso", "third", "mm", {Iso, Jis}},
    {{QLocale::UnitedKingdom}, "en", "point", "iso", "first", "mm", {Iso, Bs}},
    {{QLocale::France, QLocale::Italy, QLocale::Spain, QLocale::Portugal, QLocale::Netherlands, QLocale::Belgium, QLocale::Poland,
      QLocale::Czechia, QLocale::Slovakia, QLocale::Hungary, QLocale::Romania, QLocale::Bulgaria, QLocale::Greece, QLocale::Sweden,
      QLocale::Finland, QLocale::Norway, QLocale::Denmark, QLocale::Ukraine, QLocale::Turkey, QLocale::Brazil},
     "en", "comma", "iso", "first", "mm", {Iso}},
    {{}, "en", "point", "iso", "first", "mm", {Iso}},
};

}

InitialSetupValues initialSetupDefaults(QLocale::Territory territory) {
    const CountryRow* row = &INITIAL_SETUP_COUNTRIES[std::size(INITIAL_SETUP_COUNTRIES) - 1];
    for (const auto& r : INITIAL_SETUP_COUNTRIES)
        if (std::find(r.territories.begin(), r.territories.end(), territory) != r.territories.end()) {
            row = &r;
            break;
        }
    return {row->language, row->separator, row->standard, row->projection, row->unit, systems(row->systems)};
}

bool standardAllowsProjectionChoice(const QString& standard) { return standard == "iso" || standard == "ansi" || standard == "gb"; }
bool standardAllowsUnitChoice(const QString& standard) { return standard == "ansi"; }
QString standardDefaultProjection(const QString& standard) { return standard == "ansi" ? "third" : "first"; }
QString standardDefaultLengthUnit(const QString& standard) { return standard == "ansi" ? "in" : "mm"; }

QString effectiveProjection(const app_widgets::AppSettings& s) {
    const QString st = s.value("drawing/standard").toString();
    return standardAllowsProjectionChoice(st) ? s.value("drawing/projection").toString() : QString("first");
}

QString effectiveLengthUnit(const app_widgets::AppSettings& s) {
    const QString st = s.value("drawing/standard").toString();
    return standardAllowsUnitChoice(st) ? s.value("document/lengthUnit").toString() : QString("mm");
}

NewDrawingFields newDrawingDefinition(const QString& standard, const QString& projection) {
    NewDrawingFields f;
    if (standard == "iso" || standard == "ansi" || standard == "gb") f.standard = standard.toStdString();
    if (standard == "ansi" && projection == "first") f.projection = "first";
    else if (standard != "ansi" && standardAllowsProjectionChoice(standard) && projection == "third") f.projection = "third";
    return f;
}

int initialSetupRecordedVersion(const app_widgets::AppSettings& s) {
    bool ok = false;
    const int v = s.record(INITIAL_SETUP_RECORD).toInt(&ok);
    return ok ? v : 0;
}

bool initialSetupNeeded(const app_widgets::AppSettings& s, int contentVersion) { return initialSetupRecordedVersion(s) < contentVersion; }

InitialSetupValues initialSetupValues(const app_widgets::AppSettings& s, QLocale::Territory territory) {
    InitialSetupValues v = initialSetupDefaults(territory);
    auto take = [&](QString& field, const char* key) {
        if (s.isStored(key)) field = s.value(key).toString();
    };
    take(v.language, "ui/language");
    take(v.decimalSeparator, "ui/decimalSeparator");
    take(v.drawingStandard, "drawing/standard");
    take(v.projection, "drawing/projection");
    take(v.lengthUnit, "document/lengthUnit");
    if (std::any_of(LIBRARY_STANDARD_KEYS.begin(), LIBRARY_STANDARD_KEYS.end(), [&](const QString& k) { return s.isStored(k); }))
        v.systems = s.libraryStandards();
    return v;
}

void applyInitialSetupValues(app_widgets::AppSettings& s, const InitialSetupValues& v) {
    s.set("ui/language", v.language);
    s.set("ui/decimalSeparator", v.decimalSeparator);
    s.set("drawing/standard", v.drawingStandard);
    s.set("drawing/projection", v.projection);
    s.set("document/lengthUnit", v.lengthUnit);
    for (bool on : {true, false})
        for (int i = 0; i < LIBRARY_STANDARD_KEYS.size() && size_t(i) < v.systems.size(); ++i)
            if (v.systems[size_t(i)] == on) s.set(LIBRARY_STANDARD_KEYS[i], on);
}

void recordInitialSetupDone(app_widgets::AppSettings& s, int contentVersion) { s.setRecord(INITIAL_SETUP_RECORD, QString::number(contentVersion)); }

int initialSetupContentVersion() { return INITIAL_SETUP_VERSION; }

}
