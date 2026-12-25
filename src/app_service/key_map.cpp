// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/key_map.h"

#include "app_widgets/command_registry.h"
#include "app_service/constraint_commands.h"
#include "app_widgets/messages.h"
#include "app_widgets/retranslate.h"
#include "app_view/selection_filter.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>

#include <algorithm>
#include <set>

namespace construe::app {

namespace {

constexpr bool MAC_SYSTEM =
#ifdef Q_OS_MACOS
    true;
#else
    false;
#endif

constexpr const char* FILE_TAG = "construeKeys";
constexpr int FILE_VERSION = 1;

KeyContext contextOfPlace(const CommandSpec& c, int depth = 0) {
    const QString place = QString::fromUtf8(c.place);
    if (place == QString::fromUtf8("Эскиз")) return KeyContext::Sketch;
    if (place == QString::fromUtf8("Деталь")) return KeyContext::Part;
    const QString parent = commandParent(c);
    if (!parent.isEmpty() && depth < 3)
        if (const CommandSpec* p = commandSpec(parent.toStdString())) return contextOfPlace(*p, depth + 1);
    return KeyContext::All;
}

QStringList normalizedKeys(const QString& cell) {
    QStringList out;
    for (const QString& k : cell.split(", ", Qt::SkipEmptyParts))
        if (const QString n = normalizedKey(k.trimmed()); !n.isEmpty() && !out.contains(n)) out << n;
    return out;
}

bool intersects(const QStringList& a, const QStringList& b) {
    return std::any_of(a.begin(), a.end(), [&](const QString& k) { return b.contains(k); });
}

std::vector<KeyRow> buildRows() {
    std::vector<KeyRow> rows;
    const QStringList fixedKeys = {normalizedKey("Esc"), normalizedKey("Del"), normalizedKey("Ctrl+Enter"), normalizedKey("Ctrl+Return")};
    for (const CommandSpec& c : commandTable()) {
        const QString object = QString::fromUtf8(c.object);
        if (object.endsWith('*')) continue;
        const QStringList keys = normalizedKeys(commandSystemKey(c, MAC_SYSTEM));
        if (keys.isEmpty()) continue;
        const KeyContext ctx = contextOfPlace(c);
        auto same = std::find_if(rows.begin(), rows.end(), [&](const KeyRow& r) {
            return keyContextsOverlap(r.context, ctx) && intersects(r.defaults, keys);
        });
        if (same != rows.end()) {
            same->records << object;
            for (const QString& k : keys)
                if (!same->defaults.contains(k)) same->defaults << k;
            if (same->context != ctx) same->context = KeyContext::All;
            continue;
        }
        KeyRow r;
        r.id = object;
        r.records = {object};
        r.context = ctx;
        r.defaults = keys;
        rows.push_back(r);
    }
    for (const ConstraintCommand& cc : sketchConstraintCommands(false)) {
        if (cc.key.isEmpty()) continue;
        KeyRow r;
        r.id = "actionConstraint_" + cc.type;
        r.records = {r.id};
        r.context = KeyContext::Sketch;
        r.defaults = normalizedKeys(cc.key);
        r.constraintType = cc.type;
        rows.push_back(r);
    }
    for (SelectionFilter f : allSelectionFilters()) {
        KeyRow r;
        r.id = QString("actionSelFilter") + selectionFilterName(f);
        r.records = {r.id};
        r.filter = true;
        r.filterSetting = selectionFilterKeySetting(f);
        rows.push_back(r);
    }
    for (KeyRow& r : rows) r.fixed = intersects(r.defaults, fixedKeys);
    return rows;
}

void dropDefaults(KeyMap::Overrides& o) {
    for (auto it = o.begin(); it != o.end();) {
        const KeyRow* r = keyRow(it->first);
        if (!r || it->second == r->defaults) it = o.erase(it);
        else ++it;
    }
}

}

bool keyContextsOverlap(KeyContext a, KeyContext b) { return a == b || a == KeyContext::All || b == KeyContext::All; }

const std::vector<KeyRow>& keyRows() {
    static const std::vector<KeyRow> rows = buildRows();
    return rows;
}

const KeyRow* keyRow(const QString& id) {
    for (const KeyRow& r : keyRows())
        if (r.id == id) return &r;
    return nullptr;
}

QString keyRowTitle(const KeyRow& r, const QString& lang) {
    if (r.filter) {
        for (SelectionFilter f : allSelectionFilters())
            if (r.id == QString("actionSelFilter") + selectionFilterName(f))
                return lang.isEmpty() ? text(selectionFilterLabel(f)) : textIn(lang, selectionFilterLabel(f));
        return r.id;
    }
    if (!r.constraintType.isEmpty()) {
        for (const ConstraintCommand& cc : sketchConstraintCommands(false))
            if (cc.type == r.constraintType)
                return lang.isEmpty() || lang == language() ? cc.label : retranslatedText(cc.label, language(), lang);
        return r.id;
    }
    const CommandSpec* c = commandSpec(r.id.toStdString());
    return c ? commandFullTitle(*c, lang) : r.id;
}

QString normalizedKey(const QString& key) {
    const QKeySequence s = QKeySequence::fromString(key, QKeySequence::PortableText);
    if (s.count() != 1 || s[0].key() == Qt::Key_unknown) return QString();
    return s.toString(QKeySequence::PortableText);
}

bool keyForbidden(const QString& key) {
    const QKeySequence s = QKeySequence::fromString(key, QKeySequence::PortableText);
    if (s.count() != 1) return true;
    const Qt::Key k = s[0].key();
    const Qt::KeyboardModifiers m = s[0].keyboardModifiers();
    switch (k) {
        case Qt::Key_Escape: case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Tab: case Qt::Key_Backtab:
        case Qt::Key_Backspace: case Qt::Key_Delete: case Qt::Key_Space: case Qt::Key_Left: case Qt::Key_Right:
        case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_Shift: case Qt::Key_Control: case Qt::Key_Alt:
        case Qt::Key_Meta: case Qt::Key_AltGr: case Qt::Key_unknown:
            return true;
        default: break;
    }
    const bool commandMod = m & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    const bool sizeInputChar = (k >= Qt::Key_0 && k <= Qt::Key_9) || k == Qt::Key_Period || k == Qt::Key_Comma || k == Qt::Key_Minus;
    return sizeInputChar && !commandMod;
}

KeyMap::KeyMap(Overrides o) { setOverrides(std::move(o)); }

void KeyMap::setOverrides(Overrides o) {
    overrides_.clear();
    for (auto& [id, keys] : o) {
        const KeyRow* r = keyRow(id);
        if (!r || r->fixed) continue;
        QStringList clean;
        for (const QString& k : keys)
            if (const QString n = normalizedKey(k); !n.isEmpty() && !keyForbidden(n) && !clean.contains(n)) clean << n;
        overrides_[id] = clean;
    }
    dropDefaults(overrides_);
}

QStringList KeyMap::keys(const QString& id) const {
    if (const auto it = overrides_.find(id); it != overrides_.end()) return it->second;
    const KeyRow* r = keyRow(id);
    return r ? r->defaults : QStringList();
}

QStringList KeyMap::conflicts(const QString& id, const QString& key) const {
    QStringList out;
    const KeyRow* own = keyRow(id);
    const QString k = normalizedKey(key);
    if (!own || k.isEmpty()) return out;
    for (const KeyRow& r : keyRows())
        if (r.id != id && keyContextsOverlap(r.context, own->context) && keys(r.id).contains(k)) out << r.id;
    return out;
}

bool KeyMap::assign(const QString& id, const QString& key) {
    const KeyRow* r = keyRow(id);
    if (!r || r->fixed) return false;
    if (key.isEmpty()) {
        overrides_[id] = {};
        dropDefaults(overrides_);
        return true;
    }
    const QString k = normalizedKey(key);
    if (k.isEmpty() || keyForbidden(k)) return false;
    for (const QString& other : conflicts(id, k)) {
        QStringList rest = keys(other);
        rest.removeAll(k);
        overrides_[other] = rest;
    }
    overrides_[id] = {k};
    dropDefaults(overrides_);
    return true;
}

void KeyMap::reset(const QString& id) {
    const KeyRow* r = keyRow(id);
    if (!r) return;
    overrides_.erase(id);
    for (const QString& d : r->defaults)
        for (const QString& other : conflicts(id, d)) {
            QStringList rest = keys(other);
            rest.removeAll(d);
            overrides_[other] = rest;
        }
    dropDefaults(overrides_);
}

KeyMap::Profile KeyMap::profile() const {
    Overrides commands;
    for (const auto& [id, keys] : overrides_)
        if (const KeyRow* r = keyRow(id); r && !r->filter) commands[id] = keys;
    if (commands.empty()) return Profile::Default;
    if (commands == industryKeyProfile()) return Profile::Industry;
    return Profile::Custom;
}

void KeyMap::applyProfile(Profile p) {
    for (auto it = overrides_.begin(); it != overrides_.end();) {
        const KeyRow* r = keyRow(it->first);
        if (r && r->filter) ++it;
        else it = overrides_.erase(it);
    }
    if (p != Profile::Industry) return;
    for (const auto& [id, keys] : industryKeyProfile()) assign(id, keys.value(0));
}

QByteArray KeyMap::toFile() const {
    QJsonObject keysObj;
    for (const auto& [id, keys] : overrides_) keysObj.insert(id, QJsonArray::fromStringList(keys));
    QJsonObject root;
    root.insert(FILE_TAG, FILE_VERSION);
    root.insert("keys", keysObj);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

std::optional<KeyMap> KeyMap::fromFile(const QByteArray& data, QString* error, int* skipped) {
    auto fail = [&](const QString& why) -> std::optional<KeyMap> {
        if (error) *error = why;
        return std::nullopt;
    };
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return fail("format");
    const QJsonObject root = doc.object();
    if (!root.contains(FILE_TAG)) return fail("format");
    if (root.value(FILE_TAG).toInt(-1) != FILE_VERSION) return fail("version");
    if (!root.value("keys").isObject()) return fail("format");
    int dropped = 0;
    Overrides o;
    const QJsonObject keysObj = root.value("keys").toObject();
    for (auto it = keysObj.begin(); it != keysObj.end(); ++it) {
        const KeyRow* r = keyRow(it.key());
        if (!r || r->fixed || !it.value().isArray()) {
            ++dropped;
            continue;
        }
        QStringList keys;
        for (const QJsonValue& v : it.value().toArray()) {
            const QString n = normalizedKey(v.toString());
            if (n.isEmpty() || keyForbidden(n)) ++dropped;
            else if (!keys.contains(n)) keys << n;
        }
        o[it.key()] = keys;
    }
    KeyMap m;
    m.overrides_ = o;
    dropDefaults(m.overrides_);
    const auto& rows = keyRows();
    for (size_t i = 0; i < rows.size(); ++i)
        for (size_t j = i + 1; j < rows.size(); ++j)
            if (keyContextsOverlap(rows[i].context, rows[j].context) && intersects(m.keys(rows[i].id), m.keys(rows[j].id)))
                return fail("conflict");
    if (skipped) *skipped = dropped;
    return m;
}

QString KeyMap::settingText() const {
    QJsonObject o;
    for (const auto& [id, keys] : overrides_)
        if (const KeyRow* r = keyRow(id); r && !r->filter) o.insert(id, QJsonArray::fromStringList(keys));
    return o.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

KeyMap KeyMap::fromSettings(const QString& commands, const std::map<QString, QString>& filterKeys) {
    Overrides o;
    const QJsonDocument doc = QJsonDocument::fromJson(commands.toUtf8());
    if (doc.isObject()) {
        const QJsonObject obj = doc.object();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            const KeyRow* r = keyRow(it.key());
            if (!r || r->filter || !it.value().isArray()) continue;
            QStringList keys;
            for (const QJsonValue& v : it.value().toArray()) keys << v.toString();
            o[it.key()] = keys;
        }
    }
    for (const KeyRow& r : keyRows())
        if (r.filter)
            if (const auto f = filterKeys.find(r.filterSetting); f != filterKeys.end() && !f->second.isEmpty()) o[r.id] = {f->second};
    return KeyMap(o);
}

std::map<QString, QString> KeyMap::filterKeys() const {
    std::map<QString, QString> out;
    for (const KeyRow& r : keyRows())
        if (r.filter) out[r.filterSetting] = keys(r.id).value(0);
    return out;
}

std::map<std::string, QString, std::less<>> KeyMap::recordKeys() const {
    std::map<std::string, QString, std::less<>> out;
    for (const auto& [id, keys] : overrides_) {
        const KeyRow* r = keyRow(id);
        if (!r || r->filter) continue;
        for (const QString& rec : r->records) out[rec.toStdString()] = keys.join(", ");
    }
    return out;
}

QString KeyMap::deliveryKey(const KeyRow& r) {
    for (const QString& k : r.defaults) {
        const QKeySequence s = QKeySequence::fromString(k, QKeySequence::PortableText);
        if (s.count() == 1 && !(s[0].keyboardModifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) return k;
    }
    return r.defaults.value(0);
}

KeyMap::Route KeyMap::route(KeyContext current, const QString& pressed) const {
    Route out;
    if (overrides_.empty()) return out;
    const QString p = normalizedKey(pressed);
    if (p.isEmpty()) return out;
    auto active = [current](const KeyRow& r) { return r.context == KeyContext::All || r.context == current; };
    for (const KeyRow& r : keyRows()) {
        if (!active(r) || !keys(r.id).contains(p)) continue;
        if (r.defaults.contains(p) || r.defaults.isEmpty()) return out;
        out.kind = Route::Kind::Deliver;
        out.row = r.id;
        out.key = deliveryKey(r);
        return out;
    }
    for (const KeyRow& r : keyRows())
        if (active(r) && r.defaults.contains(p) && assigned(r.id)) {
            out.kind = Route::Kind::Swallow;
            out.row = r.id;
            return out;
        }
    return out;
}

QList<QKeySequence> windowKeys(const QList<QKeySequence>& keys) {
    QList<QKeySequence> out;
    for (const QKeySequence& s : keys) {
        if (s.isEmpty()) continue;
        const Qt::Key k = s[0].key();
        if ((s[0].keyboardModifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) || (k >= Qt::Key_F1 && k <= Qt::Key_F35))
            out << s;
    }
    return out;
}

const KeyMap::Overrides& industryKeyProfile() {
    static const KeyMap::Overrides p = {{"ribbon_rebuild", {"Ctrl+B"}},  {"ribbon_trim", {"T"}},
                                        {"tool_tangentArc", {"Shift+N"}}, {"ribbon_construction", {"X"}},
                                        {"actionConstraint_fix", {"Shift+X"}}};
    return p;
}

}
