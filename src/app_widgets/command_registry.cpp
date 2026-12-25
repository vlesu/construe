// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/command_registry.h"

#include "app_widgets/messages.h"

#include <QRegularExpression>

#include <map>
#include <string>

namespace construe::app {

namespace {

const std::map<std::string, const CommandSpec*, std::less<>>& exactIndex() {
    static const auto idx = [] {
        std::map<std::string, const CommandSpec*, std::less<>> m;
        for (const CommandSpec& c : commandTable()) m.emplace(c.object, &c);
        return m;
    }();
    return idx;
}

QString langText(const QString& lang, const char* key) {
    return lang.isEmpty() ? text(key) : textIn(lang, key);
}

}

const CommandSpec* commandSpec(std::string_view objectName) {
    const auto& idx = exactIndex();
    if (const auto it = idx.find(objectName); it != idx.end()) return it->second;
    for (const CommandSpec& c : commandTable()) {
        const std::string_view o = c.object;
        if (!o.empty() && o.back() == '*' && objectName.substr(0, o.size() - 1) == o.substr(0, o.size() - 1)) return &c;
    }
    return nullptr;
}

QString commandTitle(const CommandSpec& c, const QString& lang) { return commandVariantTitle(c, 0, lang); }

int commandVariantCount(const CommandSpec& c) {
    if (!*c.title) return 0;
    return c.literal ? 1 : int(QString::fromUtf8(c.title).split(QStringLiteral(" / ")).size());
}

QString commandVariantTitle(const CommandSpec& c, int variant, const QString& lang) {
    if (!*c.title) return QString();
    if (c.literal) return QString::fromUtf8(c.title);
    const QStringList keys = QString::fromUtf8(c.title).split(QStringLiteral(" / "));
    const QString key = keys.value(variant < 0 || variant >= keys.size() ? 0 : variant);
    return langText(lang, key.toUtf8().constData());
}

QString commandParent(const CommandSpec& c) {
    const QString place = QString::fromUtf8(c.place);
    const QString prefix = QString::fromUtf8("меню ");
    return place.startsWith(prefix) ? place.mid(prefix.size()) : QString();
}

QString commandFullTitle(const CommandSpec& c, const QString& lang) {
    const QString own = commandTitle(c, lang);
    const QString parent = commandParent(c);
    if (!parent.startsWith("ribbon_") || !parent.endsWith("Group")) return own;
    const CommandSpec* p = commandSpec(parent.toStdString());
    if (!p) return own;
    const QString group = commandTitle(*p, lang);
    return group == own ? own : group + ": " + own;
}

QString commandKey(const CommandSpec& c) { return QString::fromUtf8(c.key); }

namespace {
#ifdef Q_OS_MACOS
bool macLabels = true;
#else
bool macLabels = false;
#endif
constexpr bool MAC_SYSTEM =
#ifdef Q_OS_MACOS
    true;
#else
    false;
#endif
}

bool macKeyLabels() { return macLabels; }
void setMacKeyLabelsForTest(bool on) { macLabels = on; }

QString keyLabel(const QString& key, bool mac) {
    if (!mac) return key;
    static const QRegularExpression combo("((?:(?:Ctrl|Alt|Shift|Meta)\\+)+)([^\\s,/+]+)");
    QString out;
    qsizetype last = 0;
    auto it = combo.globalMatch(key);
    while (it.hasNext()) {
        const auto m = it.next();
        out += key.mid(last, m.capturedStart() - last);
        const QString mods = m.captured(1);
        QString sym;
        if (mods.contains("Meta+")) sym += QChar(0x2303);
        if (mods.contains("Alt+")) sym += QChar(0x2325);
        if (mods.contains("Shift+")) sym += QChar(0x21E7);
        if (mods.contains("Ctrl+")) sym += QChar(0x2318);
        out += sym + m.captured(2);
        last = m.capturedEnd();
    }
    return out + key.mid(last);
}

QString macKeyText(const QString& text) {
    QString t = text;
    for (const auto& [object, key] : commandMacKeys())
        if (const CommandSpec* c = commandSpec(object); c && *c->key) {
            static const QRegularExpression edge("[A-Za-z0-9+]");
            const QString from = QString::fromUtf8(c->key), to = QString::fromUtf8(key);
            for (qsizetype i = t.indexOf(from); i >= 0; i = t.indexOf(from, i + to.size())) {
                const bool before = i > 0 && edge.match(t.mid(i - 1, 1)).hasMatch();
                const bool after = i + from.size() < t.size() && edge.match(t.mid(i + from.size(), 1)).hasMatch();
                if (before || after) {
                    i += from.size() - to.size();
                    continue;
                }
                t.replace(i, from.size(), to);
            }
        }
    return keyLabel(t, true);
}

QString commandSystemKey(const CommandSpec& c, bool mac) {
    if (mac)
        for (const auto& [object, key] : commandMacKeys())
            if (std::string_view(object) == c.object) return QString::fromUtf8(key);
    return QString::fromUtf8(c.key);
}

namespace {
std::map<std::string, QString, std::less<>>& keyOverrides() {
    static std::map<std::string, QString, std::less<>> m;
    return m;
}
const QString* overrideOf(std::string_view object) {
    const auto& m = keyOverrides();
    const auto it = m.find(object);
    return it == m.end() ? nullptr : &it->second;
}
}

void setCommandKeyOverrides(std::map<std::string, QString, std::less<>> keys) { keyOverrides() = std::move(keys); }

QString commandEffectiveKey(const CommandSpec& c) {
    if (const QString* o = overrideOf(c.object)) return *o;
    return commandSystemKey(c, MAC_SYSTEM);
}

QString commandEffectiveKeyOf(std::string_view object, const QString& fallback) {
    const QString* o = overrideOf(object);
    return o ? *o : fallback;
}

QList<QKeySequence> commandShortcuts(const CommandSpec& c) {
    QList<QKeySequence> out;
    for (const QString& k : commandEffectiveKey(c).split(", ", Qt::SkipEmptyParts))
        out << QKeySequence::fromString(k.trimmed(), QKeySequence::PortableText);
    return out;
}

QString commandMenuText(const CommandSpec& c, const QString& lang) {
    const QString t = commandTitle(c, lang);
    const QString* o = overrideOf(c.object);
    return (o ? !o->isEmpty() : *c.key != 0) ? t + " (" + commandKeyLabel(c) + ")" : t;
}

QString commandKeyLabel(const CommandSpec& c) {
    const bool mac = macKeyLabels();
    if (const QString* o = overrideOf(c.object)) return keyLabel(*o, mac);
    return keyLabel(commandSystemKey(c, mac), mac);
}

QString commandTooltip(const CommandSpec& c, const QString& lang) {
    if (*c.tip) return langText(lang, c.tip);
    return commandMenuText(c, lang);
}

QString commandHelpSection(const CommandSpec& c, const QString& lang) { return guideSectionIn(QString::fromUtf8(c.help), lang); }

QString guideSectionIn(const QString& s, const QString& lang) {
    if (lang == "ru" || lang.isEmpty()) return s;
    static const QString ru = QString::fromUtf8("абвгдежзиклмнопрстуфхцчшщэюя");
    QString out;
    for (const QChar ch : s) {
        const qsizetype i = ru.indexOf(ch);
        out += i < 0 ? ch : QChar(char16_t(u'a' + i));
    }
    return out;
}

QStringList commandSearchWords(const CommandSpec& c) {
    QStringList out;
    for (const QString& lang : interfaceLanguages()) {
        const QString t = commandFullTitle(c, lang).toLower();
        if (!t.isEmpty() && !out.contains(t)) out << t;
    }
    QString base = QString::fromUtf8(c.object);
    for (const char* p : {"ribbon_", "tool_", "action"})
        if (base.startsWith(p)) base = base.mid(int(std::char_traits<char>::length(p)));
    base = base.toLower();
    if (!base.isEmpty() && !out.contains(base)) out << base;
    return out;
}

}
