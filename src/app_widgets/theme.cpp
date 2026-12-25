// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/theme.h"

#include <QHash>

#include <cmath>
#include <mutex>
#include <utility>

namespace construe::app {

namespace {

struct Registered {
    ColorToken* token;
    QColor light;
};

QList<Registered>& registry() {
    static QList<Registered> r;
    return r;
}

const QHash<QString, QColor>& darkValues() {
    static const QHash<QString, QColor> d = {
        {"COLOR_BG_TOP", QColor("#2E343B")},          {"COLOR_BG_BOTTOM", QColor("#1A1D21")},
        {"COLOR_BODY", QColor("#8F9AA6")},            {"COLOR_EDGE", QColor("#101317")},
        {"COLOR_SK_UNDER", QColor("#5B9BFF")},        {"COLOR_SK_FULL", QColor("#E8EAED")},
        {"COLOR_SK_GRID", QColor("#3A414A")},         {"COLOR_SK_POINT_OUTLINE", QColor("#1A1D21")},
        {"COLOR_ERROR_TEXT", QColor("#FF8A80")},      {"COLOR_INFO", QColor("#6CA6E8")},
        {"COLOR_DISABLED_TEXT", QColor("#7D848C")},   {"COLOR_ERROR_BANNER_BG", QColor("#4A2523")},
        {"COLOR_WARNING_BANNER_BG", QColor("#4A3F1A")}, {"COLOR_DIM", QColor("#E8EAED")},
        {"COLOR_DIM_DRIVEN", QColor("#A0A7B1")},      {"COLOR_DIM_WEAK", QColor("#5F6874")},
        {"COLOR_GLYPH_BG", QColor("#3A3F47")},        {"COLOR_GLYPH_FG", QColor("#E8EAED")},
        {"COLOR_ICON", QColor("#D5DAE0")},            {"COLOR_ICON_ACCENT", QColor("#4C9AFF")},
        {"COLOR_ICON_SOLID", QColor("#6E7884")},      {"COLOR_MANIP", QColor("#5B9BFF")},
        {"COLOR_ROLLBACK", QColor("#5B9BFF")},        {"COLOR_PLANE_BORDER", QColor("#6FA8DC")},
        {"COLOR_AXIS_REF", QColor("#A884D8")},        {"COLOR_HLR_FACE", QColor("#23272C")},
        {"COLOR_CONTEXT", QColor("#6B7581")},         {"COLOR_THREAD", QColor("#D9A44A")},
        {"COLOR_PMI", QColor("#7FB2F0")},             {"COLOR_FIELD_ACTIVE_BG", QColor("#1E3550")},
        {"COLOR_FIELD_ACTIVE_BORDER", QColor("#4C9AFF")}, {"COLOR_SEARCH_MATCH_BG", QColor("#5A4E14")},
        {"COLOR_TREE_SEARCH_DIM", QColor("#6B7178")}, {"COLOR_TREE_SEARCH_FRAME", QColor("#3A3F46")}, {"COLOR_SETTINGS_TARGET_BG", QColor("#1E3550")},
        {"COLOR_DRAWING_LOCAL", QColor("#C38AE0")},   {"COLOR_SHEET_PAPER", QColor("#23272C")},
        {"COLOR_SHEET_MARGIN", QColor("#15171A")},    {"COLOR_SHEET_INK", QColor("#E8EAED")},
    };
    return d;
}

Theme g_theme = Theme::Light;

double channel(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }

double luminance(const QColor& c) {
    return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF()) + 0.0722 * channel(c.blueF());
}

}

bool registerColorToken(ColorToken* t) {
    registry().push_back({t, t->color});
    return true;
}

#define CONSTRUE_COLOR(NAME, HEX)  \
    ColorToken NAME{#NAME, QColor(HEX)}; \
    const bool NAME##_registered = registerColorToken(&NAME);
#include "app_widgets/theme_colors.inc"
#undef CONSTRUE_COLOR

const QList<ColorToken*>& colorTokens() {
    static QList<ColorToken*> out;
    if (out.size() != registry().size()) {
        out.clear();
        for (const Registered& r : registry()) out.push_back(r.token);
    }
    return out;
}

ColorToken* colorToken(const QString& name) {
    for (const Registered& r : registry())
        if (QLatin1String(r.token->name) == name) return r.token;
    return nullptr;
}

QColor tokenColor(const QString& name, Theme t) {
    for (const Registered& r : registry())
        if (QLatin1String(r.token->name) == name) {
            if (t == Theme::Dark)
                if (const auto it = darkValues().find(name); it != darkValues().end()) return *it;
            return r.light;
        }
    return {};
}

namespace {
std::shared_mutex& themeMutex() {
    static std::shared_mutex m;
    return m;
}
}

std::shared_lock<std::shared_mutex> themeReading() { return std::shared_lock(themeMutex()); }

void applyTheme(Theme t) {
    const std::unique_lock lk(themeMutex());
    g_theme = t;
    for (const Registered& r : registry()) r.token->color = tokenColor(QLatin1String(r.token->name), t);
}

Theme currentTheme() { return g_theme; }

QPalette themePalette(Theme t, const QPalette& standard) {
    if (t == Theme::Light) return standard;
    const QColor window("#2B2E33"), base("#1F2226"), text("#E8EAED"), button("#353A40"), disabled("#7D848C");
    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, window);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, QColor("#FFFFFF"));
    p.setColor(QPalette::Highlight, QColor("#2F6FD0"));
    p.setColor(QPalette::HighlightedText, QColor("#FFFFFF"));
    p.setColor(QPalette::ToolTipBase, QColor("#3A3F47"));
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, QColor("#8A929B"));
    p.setColor(QPalette::Link, QColor("#6CA6E8"));
    p.setColor(QPalette::LinkVisited, QColor("#A884D8"));
    p.setColor(QPalette::Light, QColor("#4A5058"));
    p.setColor(QPalette::Midlight, QColor("#3E434A"));
    p.setColor(QPalette::Mid, QColor("#4A5058"));
    p.setColor(QPalette::Dark, QColor("#1A1C1F"));
    p.setColor(QPalette::Shadow, QColor("#000000"));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::HighlightedText})
        p.setColor(QPalette::Disabled, role, disabled);
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor("#3E434A"));
    return p;
}

Theme themeForSetting(const QString& value, bool systemDark) {
    if (value == QLatin1String("dark")) return Theme::Dark;
    if (value == QLatin1String("system")) return systemDark ? Theme::Dark : Theme::Light;
    return Theme::Light;
}

double contrastRatio(const QColor& a, const QColor& b) {
    double la = luminance(a), lb = luminance(b);
    if (la < lb) std::swap(la, lb);
    return (la + 0.05) / (lb + 0.05);
}

QColor screenSheetInk(const QColor& c) {
    if (g_theme == Theme::Light) return c;
    return luminance(c) < 0.2 && std::abs(c.redF() - c.greenF()) < 0.15 && std::abs(c.greenF() - c.blueF()) < 0.15
               ? COLOR_SHEET_INK.color
               : c;
}

}
