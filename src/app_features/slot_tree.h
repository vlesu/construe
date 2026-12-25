// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/widgets.h"
#include "app_features/slot_tree_api.h"
#include "base_json/json.h"
#include "kernel/queries.h"

#include <QLabel>
#include <QString>
#include <QToolButton>
#include <QWidget>

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::app {

class SlotSet {
public:
    using Outcome = SlotOutcome;
    SlotSet() = default;
    explicit SlotSet(std::vector<SlotSpec> specs);
    const std::vector<SlotSpec>& specs() const { return specs_; }
    int count() const { return int(specs_.size()); }
    int current() const { return current_; }
    void setCurrent(int slot);
    void choose(int slot);
    const std::vector<SlotObject>& objects(int slot) const { return objects_.at(size_t(slot)); }
    int slotOf(const std::string& ref) const;
    int indexOf(const std::string& id) const;

    bool fits(int slot, const SlotObject& obj) const;
    int target(const SlotObject& obj) const;

    Outcome click(const SlotObject& obj);
    void remove(int slot, int index);
    void setObjects(int slot, std::vector<SlotObject> objs);
    void retitle(const std::vector<SlotSpec>& specs);
    void clear();
    bool complete() const;
    bool missing(int slot) const;
    QString hint() const;

private:
    bool full(int slot) const;
    void advance();

    std::vector<SlotSpec> specs_;
    std::vector<std::vector<SlotObject>> objects_;
    int current_ = 0;
    bool chosen_ = false;
    bool rejected_ = false;
};

class SlotTree : public QWidget {
    Q_OBJECT
public:
    explicit SlotTree(const QString& name, QWidget* parent = nullptr);
    void setSpecs(std::vector<SlotSpec> specs);
    void retitle(const std::vector<SlotSpec>& specs);
    SlotSet& places() { return set_; }
    const SlotSet& places() const { return set_; }
    SlotSet::Outcome click(const SlotObject& obj);
    void setCurrent(int slot);
    void choose(int slot);
    void clear();
    void refresh();
    QToolButton* node(int slot) const { return nodes_.at(size_t(slot)); }
    SelectionItems* items(int slot) const { return lists_.at(size_t(slot)); }

signals:
    void changed();
    void objectRemoved(int slot, const QString& ref);
    void currentChanged();

private:
    QString name_;
    SlotSet set_;
    std::vector<QToolButton*> nodes_;
    std::vector<SelectionItems*> lists_;
};

}
