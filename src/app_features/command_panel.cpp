// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/command_panel.h"

#include "app_features/widgets.h"
#include "app_widgets/messages.h"

namespace construe::app {

CommandPanel::PickOutcome CommandPanel::pickView(const PickTarget& t, const std::optional<QVector3D>& at) {
    return picker_ ? picker_(t, at) : PickOutcome::NotTaken;
}

void CommandPanel::setAcceptButton(QPushButton* ok, std::optional<QString> availableTip) {
    ok_ = ok;
    availableTip_ = std::move(availableTip);
    why_ = ok ? app_widgets::createConfirmWhy(ok) : nullptr;
    whyObject_ = why_ ? why_->object() : nullptr;
}

std::vector<ConfirmBlocker> CommandPanel::acceptBlockers() const {
    if (canAccept()) return {};
    std::vector<ConfirmBlocker> b = blockers();
    if (confirmReasons(b).isEmpty()) b.push_back({nullptr, whyNotAccept()});
    return b;
}

void CommandPanel::refreshAccept() {
    if (!ok_ || !confirmWhy()) return;
    why_->update(acceptBlockers(), {}, availableTip_ ? *availableTip_ : text("ui.confirm.okTip"), canAccept());
}

CommandPanel::~CommandPanel() = default;

void CommandPanel::setPicker(Picker p) { picker_ = std::move(p); }

QPushButton* CommandPanel::acceptButton() const { return ok_; }

QString CommandPanel::notAcceptTip() const { return confirmWhyTooltip({}, confirmReasons(acceptBlockers())); }

void CommandPanel::touchAllFields() {
    if (auto* w = confirmWhy()) w->touchAll();
}

void CommandPanel::untouchFields() {
    if (auto* w = confirmWhy()) w->untouch();
}

app_widgets::ConfirmWhy* CommandPanel::confirmWhy() const { return whyObject_ ? why_ : nullptr; }

void CommandPanel::rememberTarget(const std::string& ref, const PickTarget& t) { targets_[ref] = t; }

void CommandPanel::left() { targets_.clear(); }

std::optional<PickTarget> CommandPanel::rememberedTarget(const std::string& ref) const {
    const auto it = targets_.find(ref);
    if (it == targets_.end()) return std::nullopt;
    return it->second;
}

}
