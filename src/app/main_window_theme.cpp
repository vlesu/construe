// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"

#include "app_widgets/app_settings_api.h"
#include "app_features/feature_tree_api.h"
#include "app_widgets/theme.h"

#include <QApplication>
#include <QGuiApplication>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>

namespace construe::app {

namespace {

QString& startStyle() {
    static QString s = QApplication::style() ? QApplication::style()->name() : QString();
    return s;
}

const QPalette& startPalette() {
    static const QPalette p = QApplication::palette();
    return p;
}

}

void MainWindow::applyThemeSetting(bool refresh) {
    startStyle();
    startPalette();
    const bool systemDark = !testMode_ && QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    const Theme t = themeForSetting(appSettings_->value("ui/theme").toString(), systemDark);
    const bool changed = t != currentTheme();
    if (changed) {
        applyTheme(t);
        const QString want = t == Theme::Dark ? QStringLiteral("fusion") : startStyle();
        if (QApplication::style()->name().compare(want, Qt::CaseInsensitive) != 0)
            if (QStyle* st = QStyleFactory::create(want)) QApplication::setStyle(st);
        QApplication::setPalette(themePalette(t, startPalette()));
    }
    if (!refresh) return;
    if (tree_) tree_->rebuild();
    if (center_ && model_ && drawingActive()) refreshDrawing();
    else rebuildScene();
    for (QWidget* wd : findChildren<QWidget*>()) wd->update();
    update();
}

}
