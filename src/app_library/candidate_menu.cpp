// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_library/candidates_api.h"

#include "app_widgets/command_menu.h"

#include <QAction>
#include <QMenu>

namespace construe::app_library {

using app::addCommandItem;

bool execPickOtherItem(QWidget* parent, const QPoint& global) {
    QMenu menu(parent);
    menu.setObjectName("viewPickMenu");
    QAction* other = addCommandItem(menu, "actionPickOther");
    return menu.exec(global) == other;
}

std::optional<int> execCandidateMenu(QWidget* parent, const QStringList& rows, const std::function<void(int)>& preview, const QPoint& global) {
    if (rows.isEmpty()) return std::nullopt;
    QMenu list(parent);
    list.setObjectName("pickOtherMenu");
    for (const QString& r : rows) list.addAction(r);
    const QList<QAction*> actions = list.actions();
    QObject::connect(&list, &QMenu::hovered, &list, [&](QAction* a) {
        if (preview) preview(int(actions.indexOf(a)));
    });
    QAction* chosen = list.exec(global);
    if (preview) preview(-1);
    const int i = chosen ? int(actions.indexOf(chosen)) : -1;
    if (i < 0) return std::nullopt;
    return i;
}

}
