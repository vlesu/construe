// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/command_menu.h"

#include "app_widgets/command_registry.h"
#include "app_widgets/messages.h"

namespace construe::app {

QAction* addCommandItem(QMenu& menu, const char* object, int variant) {
    const CommandSpec* c = commandSpec(object);
    QAction* a = menu.addAction(c ? commandVariantTitle(*c, variant) : QString::fromLatin1(object));
    a->setObjectName(QString::fromLatin1(object));
    return a;
}

void setFromFileHint(QAction* a, bool hasPath) { a->setToolTip(hasPath ? a->text() : text("ui.fromFile.needPath")); }

QAction* addReplaceFromFileItem(QMenu& menu, bool hasPath) {
    QAction* a = addCommandItem(menu, "replaceFromFile");
    a->setEnabled(hasPath);
    setFromFileHint(a, hasPath);
    menu.setToolTipsVisible(true);
    return a;
}

}
