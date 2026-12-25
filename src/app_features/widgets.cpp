// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/widgets.h"

#include <QWidget>

#include <unordered_map>

namespace construe::app {

namespace {

template <class I>
std::unordered_map<const QWidget*, I*>& registry() {
    static std::unordered_map<const QWidget*, I*> map;
    return map;
}

template <class I>
I* remember(I* field) {
    QWidget* w = field->widget();
    registry<I>()[w] = field;
    QObject::connect(w, &QObject::destroyed, [w] { registry<I>().erase(w); });
    return field;
}

template <class I>
I* lookup(const QWidget* w) {
    const auto it = registry<I>().find(w);
    return it == registry<I>().end() ? nullptr : it->second;
}

}

ExprField* makeExprField(QWidget* parent) { return remember(app_widgets::createExprField(parent)); }

SelectionFieldWidget* makeSelectionFieldWidget(const QString& name, const QString& prompt, QWidget* parent) {
    return remember(app_widgets::createSelectionFieldWidget(name, prompt, parent));
}

ExprField* exprFieldOf(const QWidget* w) { return lookup<ExprField>(w); }

SelectionFieldWidget* selectionFieldWidgetOf(const QWidget* w) { return lookup<SelectionFieldWidget>(w); }

}
