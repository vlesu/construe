// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/choice_box.h"

#include <QSignalBlocker>

namespace construe::app {

ChoiceBox::ChoiceBox(const std::vector<Option>& options, QWidget* parent) : QComboBox(parent) {
    setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    setMinimumContentsLength(6);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    for (const auto& o : options) {
        addItem(o.label, o.id);
        const int i = count() - 1;
        setItemData(i, o.name, ITEM_NAME_ROLE);
        if (!o.tip.isEmpty()) setItemData(i, o.tip, Qt::ToolTipRole);
    }
    if (count()) setCurrentIndex(0);
    connect(this, &QComboBox::activated, this, [this](int i) { emit chosen(itemData(i).toString()); });
}

void ChoiceBox::setCurrent(const QString& id) {
    const int i = findData(id);
    if (i < 0) return;
    const QSignalBlocker block(this);
    setCurrentIndex(i);
}

int ChoiceBox::indexOfName(const QString& itemName) const {
    for (int i = 0; i < count(); ++i)
        if (this->itemName(i) == itemName) return i;
    return -1;
}

bool ChoiceBox::chooseItem(const QString& itemName) {
    const int i = indexOfName(itemName);
    if (i < 0) return false;
    setCurrentIndex(i);
    emit activated(i);
    return true;
}

ChoiceBox* ChoiceBox::withItem(const QWidget* root, const QString& itemName) {
    if (!root) return nullptr;
    for (auto* b : root->findChildren<ChoiceBox*>())
        if (b->indexOfName(itemName) >= 0) return b;
    return nullptr;
}

QString ChoiceBox::current() const { return currentData().toString(); }

QString ChoiceBox::itemName(int index) const { return itemData(index, ITEM_NAME_ROLE).toString(); }

}
