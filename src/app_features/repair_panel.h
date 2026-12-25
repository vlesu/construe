// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/repair_panel_api.h"
#include "app_features/command_panel.h"
#include "app_features/slot_tree.h"
#include "api/features_types.h"

#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QWidget>

#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

class RepairPanel : public CommandPanel {
    Q_OBJECT
public:
    std::vector<PickTarget::Kind> fieldKinds() const override;
    QString prompt() const override { return slots_->places().hint(); }
    bool showsPicks() const override { return true; }
    std::vector<std::string> selectedRefs() const override;
    explicit RepairPanel(QWidget* parent = nullptr);
    void show(const std::string& feature, const QString& name, int index, int total, const std::vector<api::LostReference>& lost);
    void clear();
    void retranslate();
    const std::string& feature() const { return feature_; }
    const std::vector<api::LostReference>& lost() const { return lost_; }
    SlotTree* slotTree() const { return slots_; }
    SlotSet::Outcome picked(const std::string& ref, const std::set<std::string>& types, const SelectionItem& item);
    const std::vector<RepairPlace>& places() const { return places_; }
    std::vector<api::Rebind> replacements() const;
    bool complete() const { return slots_->places().complete(); }
    bool canAccept() const override { return complete(); }

signals:
    void applyRequested();
    void skipRequested();
    void doneRequested();
    void revertRequested();

private:
    void sync();
    std::string feature_;
    std::vector<api::LostReference> lost_;
    std::vector<RepairPlace> places_;
    QLabel* step_ = nullptr;
    SlotTree* slots_ = nullptr;
    QPushButton *apply_ = nullptr, *skip_ = nullptr;
};

}
