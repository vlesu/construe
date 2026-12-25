// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/messages.h"

#include <cctype>

#include "app_widgets/decimal_input.h"
#include "app_widgets/messages_table.h"
#include "app_widgets/theme.h"
#include "base_error/log.h"
#include "base_util/number_format.h"
#include "sketch/data.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"

#include <cctype>

#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace construe::app {

QString displayExpr(const std::string& stored, const std::string& docUnit) {
    static const QRegularExpression num("^\\s*([+-]?(\\d+\\.?\\d*|\\.\\d+)([eE][+-]?\\d+)?)\\s*([a-z]+)\\s*$");
    const auto m = num.match(QString::fromStdString(stored));
    if (m.hasMatch() && m.captured(4).toStdString() == docUnit) return m.captured(1);
    return QString::fromStdString(stored);
}

QString plainNumber(double v) { return QString::fromStdString(fixedTrimmed(v, UI_DECIMALS)); }
QString formatNumber(double v) { return withUiSeparator(plainNumber(v)); }

namespace {

std::string g_language = "ru";

const std::string* lookup(const std::string& lang, const std::string& key) {
    if (const auto* t = messageTableOf(lang))
        if (auto it = t->find(key); it != t->end()) return &it->second;
    const auto& ru = messageTable();
    auto it = ru.find(key);
    return it != ru.end() ? &it->second : nullptr;
}

QString substitute(const std::string& key, const QString& s, const std::map<std::string, QString>& subst) {
    static const QRegularExpression re("\\{([A-Za-z]+)\\}");
    QString out;
    qsizetype last = 0;
    auto m = re.globalMatch(s);
    while (m.hasNext()) {
        auto mm = m.next();
        out += s.mid(last, mm.capturedStart() - last);
        const std::string k = mm.captured(1).toStdString();
        auto v = subst.find(k);
        if (v != subst.end()) {
            out += v->second;
        } else {
            out += QStringLiteral("?");
            log::warn("message parameter missing: key " + key + ", parameter " + k);
        }
        last = mm.capturedEnd();
    }
    out += s.mid(last);
    return out;
}

}

QStringList interfaceLanguages() {
    QStringList out;
    for (const char* l : MESSAGE_LANGUAGES) out << l;
    return out;
}

QString language() { return QString::fromStdString(g_language); }

bool setLanguage(const QString& lang) {
    if (!messageTableOf(lang.toStdString())) return false;
    g_language = lang.toStdString();
    return true;
}

QString resolveLanguage(const QString& setting, const QStringList& systemUiLanguages) {
    if (setting != "system" && interfaceLanguages().contains(setting)) return setting;
    const QString first = systemUiLanguages.isEmpty() ? QString() : systemUiLanguages.first().toLower();
    const QString code = first.section('-', 0, 0).section('_', 0, 0);
    return interfaceLanguages().contains(code) ? code : QString("en");
}

QString text(const std::string& key, const std::map<std::string, QString>& subst) {
    const std::string* t = lookup(g_language, key);
    return substitute(key, t ? QString::fromUtf8(t->c_str()) : QString::fromStdString(key), subst);
}

QString textIn(const QString& lang, const std::string& key, const std::map<std::string, QString>& subst) {
    const std::string* t = lookup(lang.toStdString(), key);
    return substitute(key, t ? QString::fromUtf8(t->c_str()) : QString::fromStdString(key), subst);
}

const char* txt(const char* key) {
    const std::string* t = lookup(g_language, key);
    return t ? t->c_str() : key;
}

QString translatedText(const QString& s, const QString& from, const QString& to, const std::function<QString(const QString&)>& value) {
    static std::map<std::string, std::map<QString, std::string>> index;
    const std::string f = from.toStdString();
    auto [it, fresh] = index.try_emplace(f);
    if (fresh) {
        for (const char* prefix : {"ui.", "action.", "undo.", "error.", ""})
            for (const auto& [k, v] : messageTable())
                if (k.rfind(prefix, 0) == 0) it->second.try_emplace(QString::fromUtf8(lookup(f, k)->c_str()), k);
    }
    auto k = it->second.find(s);
    if (k != it->second.end()) return textIn(to, k->second);
    struct Template {
        QString head, tail;
        QRegularExpression re;
        std::vector<std::string> names;
        std::string key;
        int literal = 0;
    };
    static std::map<std::string, std::vector<Template>> templates;
    auto [tt, freshT] = templates.try_emplace(f);
    if (freshT) {
        static const QRegularExpression ph("\\{(\\w+)\\}|%(\\d)");
        for (const char* prefix : {"ui.", "action.", "undo.", "error."})
            for (const auto& [key, v] : messageTable()) {
                if (key.rfind(prefix, 0) != 0) continue;
                const QString t = QString::fromUtf8(lookup(f, key)->c_str());
                if (!t.contains('{') && !t.contains('%')) continue;
                Template tp;
                QString pattern = "^";
                qsizetype last = 0;
                for (auto m = ph.globalMatch(t); m.hasNext();) {
                    const auto x = m.next();
                    pattern += QRegularExpression::escape(t.mid(last, x.capturedStart() - last)) + "(.*?)";
                    tp.names.push_back(x.captured(1).isEmpty() ? "%" + x.captured(2).toStdString() : x.captured(1).toStdString());
                    last = x.capturedEnd();
                }
                if (tp.names.empty()) continue;
                QString literalText = t;
                literalText.remove(ph);
                if (std::none_of(literalText.begin(), literalText.end(), [](QChar c) { return c.isLetter(); })) continue;
                pattern += QRegularExpression::escape(t.mid(last)) + "$";
                tp.head = t.left(ph.match(t).capturedStart());
                tp.tail = t.mid(last);
                tp.re = QRegularExpression(pattern);
                tp.key = key;
                tp.literal = int(t.size());
                for (const auto& n : tp.names) tp.literal -= int(n.size()) + (n[0] == '%' ? 0 : 2);
                tt->second.push_back(std::move(tp));
            }
        std::stable_sort(tt->second.begin(), tt->second.end(), [](const Template& a, const Template& b) { return a.literal > b.literal; });
    }
    for (const Template& tp : tt->second) {
        if ((tp.head.isEmpty() && tp.tail.isEmpty()) || !s.startsWith(tp.head) || !s.endsWith(tp.tail)) continue;
        const auto m = tp.re.match(s);
        if (!m.hasMatch()) continue;
        std::map<std::string, QString> values;
        for (size_t i = 0; i < tp.names.size(); ++i) {
            const QString v = m.captured(int(i) + 1);
            const QString tv = v.contains('{') ? QString() : value ? value(v) : translatedText(v, from, to);
            values[tp.names[i]] = tv.isEmpty() ? v : tv;
        }
        if (tp.names.front()[0] != '%') return textIn(to, tp.key, values);
        QString out = textIn(to, tp.key);
        for (const auto& [n, v] : values) out.replace(QString::fromStdString(n), v);
        return out;
    }
    return {};
}

QString undoActionText(const std::string& key, const std::map<std::string, std::string>& params) {
    std::map<std::string, QString> s;
    for (const auto& [k, v] : params) s[k] = QString::fromStdString(v);
    return text(key, s);
}

std::string featureUndoGroup(const Json& definition) {
    const auto t = definition.is_object() && definition.contains("type") && definition["type"].is_string()
                       ? doc::featureTypeFromName(definition["type"].get<std::string>())
                       : std::nullopt;
    const std::string key = t ? doc::defaultFeatureBaseKey(*t, doc::definitionNameOperation(definition)) : std::string();
    return key.empty() ? "undo.group.feature" : "undo.group." + key.substr(key.find('.') + 1);
}

QString entityDisplayName(sketch::EntityType t) {
    switch (t) {
        case sketch::EntityType::Point: return txt("ui.common.point2");
        case sketch::EntityType::Line: return txt("ui.common.line2");
        case sketch::EntityType::Circle: return txt("ui.common.circle2");
        case sketch::EntityType::Arc: return txt("ui.common.arc");
        case sketch::EntityType::Projected: return txt("ui.common.project");
        case sketch::EntityType::Text: return txt("ui.common.text");
        case sketch::EntityType::Ellipse: return txt("ui.common.ellipse");
        case sketch::EntityType::EllipseArc: return txt("ui.msg.ellipticalArc");
        case sketch::EntityType::Bezier: return txt("ui.msg.bezierCurve");
        case sketch::EntityType::BSpline: return txt("ui.common.spline");
    }
    return txt("ui.msg.element");
}

QString objectName(const doc::Document* d, const std::string& id) {
    if (!d) return QString::fromStdString(id);
    for (const auto& el : d->elements())
        for (const auto& f : el.features()) {
            if (f->id() == id) return QString::fromStdString(f->name());
            if (const auto* s = f->sketchData()) {
                if (const auto* e = s->findEntity(id)) return entityDisplayName(e->type) + " " + QString::fromStdString(id);
                if (const auto* c = s->findConstraint(id)) {
                    if (sketch::isDimensionType(c->type)) return "D" + QString::fromStdString(id.substr(1));
                    const std::map<std::string, const char*> titles = {
                        {"coincident", txt("ui.common.coincident")},     {"horizontal", txt("ui.msg.horizontal")},
                        {"vertical", txt("ui.msg.vertical")},   {"parallel", txt("ui.common.parallel")},
                        {"perpendicular", txt("ui.common.perpendicular")}, {"tangent", txt("ui.msg.tangent")},
                        {"equal", txt("ui.common.equal")},           {"concentric", txt("ui.common.concentric")},
                        {"pointOnObject", txt("ui.msg.onObject")},  {"midpoint", txt("ui.common.midpoint")},
                        {"symmetric", txt("ui.msg.symmetric")},       {"fix", txt("ui.msg.fix")},
                        {"collinear", txt("ui.msg.collinear")},  {"curvature", txt("ui.common.equalCurvature")},
                        {"offsetCurve", txt("ui.common.offsetCurve")}, {"carrierJoint", txt("ui.common.carrierJoint")}};
                    auto t = titles.find(c->type);
                    QStringList refs;
                    for (const auto& r : c->refs) refs << (r == "origin" ? QString(txt("ui.common.origin")) : objectName(d, r));
                    return QString::fromUtf8(t != titles.end() ? t->second : c->type.c_str()) + " (" + refs.join(", ") + ")";
                }
            }
        }
    for (const auto& v : d->variables())
        if (v.id == id) return QString::fromStdString(v.name);
    return QString::fromStdString(id);
}

QString cornerProblemText(const std::string& problem, int lines) {
    static const std::map<std::string, std::string> keys = {
        {"not a point", "ui.corner.notPoint"}, {"no lines", "ui.corner.noLines"},   {"one line", "ui.corner.oneLine"},
        {"many lines", "ui.corner.manyLines"}, {"not lines", "ui.corner.notLines"}, {"parallel", "ui.corner.parallel"},
        {"degenerate", "ui.corner.degenerate"}, {"spline angle", "ui.corner.splineAngle"}};
    const auto it = keys.find(problem);
    return text(it != keys.end() ? it->second : "ui.corner.notPoint", {{"count", QString::number(lines)}});
}

QString cornerErrorText(const Error& e, const doc::Document* d) {
    const auto* name = e.stringParam("name");
    const auto* detail = e.stringParam("detail");
    if (e.code != "API_INVALID_ARGUMENT" || !name) return errorText(e, d);
    if (*name == "point") return cornerProblemText(detail ? *detail : "", int(e.numberParam("count").value_or(0)));
    if (detail && *detail == "too large") return text("ui.corner.tooLarge");
    return errorText(e, d);
}

QString dimensionDisplay(const std::string& dim) {
    if (dim == "1") return txt("ui.msg.number");
    if (dim == "L^1") return txt("ui.msg.dimLength");
    if (dim == "A^1") return txt("ui.msg.dimAngle");
    if (dim == "L^2") return txt("ui.msg.dimArea");
    if (dim == "integer") return txt("ui.msg.dimInteger");
    if (dim == "even") return txt("ui.msg.dimEven");
    static const QRegularExpression rec("^(?:L\\^(-?\\d+))?(?:\\*?A\\^(-?\\d+))?$");
    const auto m = rec.match(QString::fromStdString(dim));
    if (dim.empty() || !m.hasMatch()) return QString::fromStdString(dim);
    QStringList parts;
    if (!m.captured(1).isEmpty()) parts << "L^" + m.captured(1);
    if (!m.captured(2).isEmpty()) parts << "A^" + m.captured(2);
    return text("ui.msg.dimOther", {{"dim", parts.join(QString::fromUtf8("\u00B7"))}});
}

QString topologyDisplay(const std::string& name) {
    static const QRegularExpression re("^(?:i\\d+/)*(f\\d+\\.|merge\\(|E\\{|V\\{)");
    const auto m = re.match(QString::fromStdString(name));
    if (!m.hasMatch()) return {};
    const QString k = m.captured(1);
    return k.startsWith('E') ? txt("ui.msg.edge") : k.startsWith('V') ? txt("ui.msg.vertex") : txt("ui.msg.face");
}

QString fieldLabel(const std::string& field) {
    static const std::map<std::string, const char*> labels = {
        {"depth", "ui.feature.depth"},       {"end.depth", "ui.feature.depth"},   {"angle", "ui.common.angle"},
        {"angle.value", "ui.common.angle"},  {"radius", "ui.common.radius"},      {"distance", "ui.common.distance"},
        {"pitch", "ui.common.pitch"},        {"height", "ui.common.height"},      {"turns", "ui.feature.numberOfTurns"},
        {"thickness", "ui.feature.thickness"}, {"width", "ui.feature.width"},    {"length", "ui.feature.length"},
        {"diameter", "ui.common.diameter"},  {"count", "ui.common.count"},        {"spacing", "ui.common.spacing"}};
    const auto it = labels.find(field);
    return it == labels.end() ? QString() : QString(txt(it->second));
}

bool isSilentErrorCode(const std::string& code) {
    for (const auto& p : silentErrorCodes())
        if (code == p || (!p.empty() && p.back() == '*' && code.compare(0, p.size() - 1, p, 0, p.size() - 1) == 0)) return true;
    return false;
}

QString errorText(const Error& e, const doc::Document* d, const QString& file, bool fullNames) {
    auto shown = [&](const std::string& x) {
        if (!fullNames)
            if (const QString t = topologyDisplay(x); !t.isEmpty()) return t;
        return objectName(d, x);
    };
    std::map<std::string, QString> s;
    for (const auto& [k, v] : e.params) {
        if (const auto* str = std::get_if<std::string>(&v)) {
            s[k] = (k == "id") ? objectName(d, *str) : QString::fromStdString(*str);
        } else if (const auto* num = std::get_if<double>(&v)) {
            s[k] = formatNumber(*num);
        } else if (const auto* list = std::get_if<std::vector<std::string>>(&v)) {
            QStringList parts;
            for (const auto& x : *list) parts << shown(x);
            s[k] = parts.join(", ");
        }
    }
    static const char* const valueCodes[] = {"REGEN_BAD_VALUE", "API_INVALID_ARGUMENT", "ASM_PATTERN_BAD_VALUE", "WELD_BAD_VALUE",
                                             "GEAR_BAD_VALUE", "KERNEL_INVALID_DIMENSION"};
    for (const char* c : valueCodes)
        if (e.code == c)
            if (const auto* n = e.stringParam("name"))
                if (const QString l = fieldLabel(*n); !l.isEmpty()) s["name"] = l;
    if (e.code == "EXPR_DIMENSION" || e.code == "EXPR_TYPE")
        for (const char* k : {"expected", "actual"})
            if (const auto* v = e.stringParam(k))
                if (*v != "int" && *v != "number" && *v != "float" && *v != "string") s[k] = dimensionDisplay(*v);
    s["code"] = QString::fromStdString(e.code);
    if (e.path) s["path"] = QString::fromStdString(*e.path);
    QString f = file;
    if (f.isEmpty())
        if (const auto* p = e.stringParam("file")) f = QString::fromStdString(*p);
    if (!f.isEmpty()) s["file"] = QFileInfo(f).fileName();
    if (const auto* id = e.stringParam("id")) {
        const QString n = objectName(d, *id);
        for (const char* k : {"object", "feature", "sketch", "constraint", "body"}) s[k] = n;
    }
    if (const auto* it = std::get_if<std::vector<std::string>>(e.params.count("ids") ? &e.params.at("ids") : nullptr)) {
        QStringList parts;
        for (const auto& x : *it) parts << shown(x);
        s["entities"] = parts.join(", ");
    }
    if (e.code == "KERNEL_TOLERANCE_GROWTH")
        if (const auto* v = std::get_if<double>(e.params.count("actual") ? &e.params.at("actual") : nullptr)) s["actual"] = formatNumber(*v * 1000);
    if (e.code == "EXPR_TYPE")
        for (const char* k : {"expected", "actual"})
            if (const auto* v = e.stringParam(k)) {
                const std::map<std::string, QString> words = {
                    {"int", txt("ui.msg.integer")}, {"number", txt("ui.msg.number")}, {"float", txt("ui.msg.decimalNumber")}, {"string", txt("ui.msg.string")}};
                if (auto it = words.find(*v); it != words.end()) s[k] = it->second;
            }
    if (e.code == "SHEET_RECOGNIZE")
        if (const auto* r = e.stringParam("detail")) s["detail"] = text("ui.sheetRecognize." + *r);
    if (e.code == "SHEET_SPLIT")
        if (const auto* r = e.stringParam("detail")) s["detail"] = text("ui.shellSplit." + *r);
    if (e.code == "SHEET_PLATES")
        if (const auto* r = e.stringParam("detail")) s["detail"] = text("ui.platesSplit." + *r);
    if (e.code == "SHEET_DEVELOP")
        if (const auto* r = e.stringParam("detail")) s["detail"] = text("ui.developSplit." + *r);
    if (e.code == "SHEET_LOFT")
        if (const auto* r = e.stringParam("detail")) s["detail"] = text("ui.sheetLoft." + *r);
    if (e.code == "SHEET_CUT_STATE")
        if (const auto* r = e.stringParam("detail")) s["detail"] = text("ui.cutState." + *r);
    if (e.code == "REGEN_REF_LOST")
        for (const char* k : {"expected", "actual"})
            if (const auto* v = e.stringParam(k)) s[k] = *v == "edge" ? txt("ui.msg.edge") : *v == "vertex" ? txt("ui.msg.vertex") : txt("ui.msg.face");
    if (e.code == "REGEN_SWEEP_PATH_CURVE")
        if (const auto* r = e.stringParam("kind")) s["kind"] = text("ui.sweepPathKind." + *r);
    if (e.code == "API_TABLE_TEXT" || e.code == "LIB_SIZES_TEXT")
        if (const auto* r = e.stringParam("reason")) s["reason"] = text("ui.tableText." + *r);
    std::string key = "error." + e.code;
    if (!messageTable().count(key)) return text(isSilentErrorCode(e.code) ? "error.INTERNAL" : "error.UNKNOWN", s);
    if (const auto* dt = e.stringParam("detail"); dt && !dt->empty()) {
        std::vector<std::string> words;
        for (size_t i = 0; i < dt->size();) {
            const size_t j = dt->find(' ', i);
            const std::string w = dt->substr(i, j == std::string::npos ? std::string::npos : j - i);
            if (!w.empty()) words.push_back(w);
            if (j == std::string::npos) break;
            i = j + 1;
        }
        auto camel = [](const std::vector<std::string>& ws, size_t n) {
            std::string out;
            bool up = false;
            for (size_t k = 0; k < n; ++k) {
                up = !out.empty();
                for (char ch : ws[k]) {
                    if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '_') {
                        up = !out.empty();
                        continue;
                    }
                    out += up ? char(std::toupper(static_cast<unsigned char>(ch))) : ch;
                    up = false;
                }
            }
            return out;
        };
        auto isNumber = [](const std::string& w) {
            return !w.empty() && std::all_of(w.begin(), w.end(), [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)) != 0; });
        };
        std::vector<std::string> numbered = words;
        std::string number;
        for (auto& w : numbered)
            if (isNumber(w)) {
                if (number.empty()) number = w;
                w = "N";
            }
        if (const std::string k = key + "." + camel(words, words.size()); messageTable().count(k)) {
            key = k;
        } else if (const std::string kn = key + "." + camel(numbered, numbered.size()); !number.empty() && messageTable().count(kn)) {
            key = kn;
            s["n"] = QString::fromStdString(number);
        } else {
            for (size_t n = words.size(); n-- > 1;) {
                const auto it = messageTable().find(key + "." + camel(words, n));
                if (it == messageTable().end() || it->second.find("{rest}") == std::string::npos) continue;
                std::string rest;
                for (size_t k = n; k < words.size(); ++k) rest += (rest.empty() ? "" : " ") + words[k];
                key = it->first;
                s["rest"] = QString::fromStdString(rest);
                break;
            }
        }
    }
    if (e.code == "EXPR_UNKNOWN_NAME")
        if (const auto* sim = std::get_if<std::vector<std::string>>(e.params.count("similar") ? &e.params.at("similar") : nullptr); sim && !sim->empty()) {
            QStringList names;
            for (const auto& n : *sim) names << QString::fromStdString(n);
            return text(key, s) + " " + text("ui.expr.similar", {{"names", names.join(", ")}});
        }
    return text(key, s);
}

}
