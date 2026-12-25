// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/selection_field_api.h"
#include "app_widgets/pick_target.h"
#include "api/geometry_types.h"
#include <QString>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

class SelectionField : public app_widgets::SelectionField {
public:
    SelectionField(api::Session& s, std::string input) : s_(&s), input_(std::move(input)) {}
    const std::string& input() const { return input_; }
    void setInput(std::string input);
    void setAlwaysConfirm(bool on) { alwaysConfirm_ = on; }

    using Outcome = SelectionFieldOutcome;
    Outcome click(const std::string& ref, const api::StateRef& state, const api::SelectionFilter& filter = {});

    std::optional<api::SelectionCandidate> probe(const std::string& ref, const api::StateRef& state) const;

    bool pending() const { return pending_; }
    const api::SelectionCandidate* current() const;
    int variantCount() const { return int(result_.candidates.size()); }
    int variantIndex() const { return index_; }
    void confirm();
    void nextVariant(int step);
    void reset();
    void clear();
    bool hasSet() const { return !picks_.empty(); }
    bool extensible() const { return result_.extensible || pending_ || result_.status == "prefix"; }

    bool hasValue() const { return value_.has_value(); }
    const Json& value() const { return *value_; }
    const std::vector<Json>& aux() const { return aux_; }
    const QString& label() const { return label_; }
    const std::optional<api::SelectionPreview>& valuePreview() const { return valuePreview_; }
    void setValue(const Json& value, const QString& label);

    const std::vector<std::string>& picks() const { return picks_; }
    QString hint() const { return hint_; }

private:
    void evaluate(const api::StateRef& state, const api::SelectionFilter& filter);
    void acceptCurrent();

    api::Session* s_;
    std::string input_;
    std::vector<std::string> picks_;
    api::SelectionResult result_;
    api::StateRef state_ = api::StateRef::final();
    api::SelectionFilter filter_;
    int index_ = 0;
    bool pending_ = false;
    bool alwaysConfirm_ = false;
    std::optional<api::SelectionPreview> valuePreview_;
    std::optional<Json> value_;
    std::vector<Json> aux_;
    QString label_;
    QString hint_;
};

}
