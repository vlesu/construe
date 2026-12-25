// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/confirm_why_api.h"
#include "app_widgets/delete_source_api.h"
#include "app_widgets/dimension_field_api.h"
#include "app_widgets/expr_field_api.h"
#include "app_widgets/in_place_value_edit_api.h"
#include "app_widgets/name_completer_api.h"
#include "app_widgets/panel_header_api.h"
#include "app_widgets/panel_message_api.h"
#include "app_widgets/selection_field_api.h"
#include "app_widgets/selection_field_widget_api.h"
#include "app_widgets/selection_items_api.h"
#include "app_widgets/tolerance_edit_api.h"
#include "app_widgets/tolerance_editor_api.h"

#include <QObject>
#include <QString>

class QWidget;

#include <memory>
#include <string>
#include <utility>

namespace construe::app {

using app_widgets::ConfirmWhy;
using app_widgets::DeleteActions;
using app_widgets::DimensionField;
using app_widgets::ExprField;
using app_widgets::InPlaceValueEdit;
using app_widgets::NameCompleter;
using app_widgets::PanelHeader;
using app_widgets::PanelMessage;
using app_widgets::SelectionField;
using app_widgets::SelectionFieldGroup;
using app_widgets::SelectionFieldWidget;
using app_widgets::SelectionItems;
using app_widgets::ToleranceEdit;
using app_widgets::ToleranceEditor;
using app_widgets::ToleranceField;

ExprField* makeExprField(QWidget* parent = nullptr);
SelectionFieldWidget* makeSelectionFieldWidget(const QString& name, const QString& prompt, QWidget* parent = nullptr);
ExprField* exprFieldOf(const QWidget* w);
SelectionFieldWidget* selectionFieldWidgetOf(const QWidget* w);

class SelectionFieldValue {
public:
    using Outcome = SelectionField::Outcome;
    SelectionFieldValue(api::Session& s, std::string input) : f_(app_widgets::createSelectionField(s, std::move(input))) {}
    operator SelectionField&() { return *f_; }
    operator const SelectionField&() const { return *f_; }
    SelectionField* get() const { return f_.get(); }
    const std::string& input() const { return f_->input(); }
    void setInput(std::string input) { f_->setInput(input); }
    void setAlwaysConfirm(bool on) { f_->setAlwaysConfirm(on); }
    SelectionField::Outcome click(const std::string& ref, const api::StateRef& state, const api::SelectionFilter& filter = {}) { return f_->click(ref, state, filter); }
    std::optional<api::SelectionCandidate> probe(const std::string& ref, const api::StateRef& state) const { return f_->probe(ref, state); }
    bool pending() const { return f_->pending(); }
    const api::SelectionCandidate* current() const { return f_->current(); }
    int variantCount() const { return f_->variantCount(); }
    int variantIndex() const { return f_->variantIndex(); }
    void confirm() { f_->confirm(); }
    void nextVariant(int step) { f_->nextVariant(step); }
    void reset() { f_->reset(); }
    void clear() { f_->clear(); }
    bool hasSet() const { return f_->hasSet(); }
    bool extensible() const { return f_->extensible(); }
    bool hasValue() const { return f_->hasValue(); }
    const Json& value() const { return f_->value(); }
    const std::vector<Json>& aux() const { return f_->aux(); }
    const QString& label() const { return f_->label(); }
    const std::optional<api::SelectionPreview>& valuePreview() const { return f_->valuePreview(); }
    void setValue(const Json& value, const QString& label) { f_->setValue(value, label); }
    const std::vector<std::string>& picks() const { return f_->picks(); }
    QString hint() const { return f_->hint(); }

private:
    std::unique_ptr<SelectionField> f_;
};

class SelectionFieldGroupValue {
public:
    SelectionFieldGroupValue() : g_(app_widgets::createSelectionFieldGroup()), object_(g_->object()) {}
    SelectionFieldGroup* get() const { return g_; }
    QObject* object() { return g_->object(); }
    void add(SelectionFieldWidget* f) { g_->add(f); }
    void setActive(SelectionFieldWidget* f) { g_->setActive(f); }
    SelectionFieldWidget* active() const { return g_->active(); }
    int activeIndex() const { return g_->activeIndex(); }
    std::vector<SelectionFieldWidget*> fields() const { return g_->fields(); }
    void activateNextEmpty() { g_->activateNextEmpty(); }
    QMetaObject::Connection onActiveChanged(QObject* receiver, std::function<void(SelectionFieldWidget*)> slot) { return g_->onActiveChanged(receiver, slot); }

private:
    SelectionFieldGroup* g_;
    std::unique_ptr<QObject> object_;
};

}
