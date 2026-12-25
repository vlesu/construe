// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/app_settings.h"
#include "app_widgets/busy_indicator.h"
#include "app_widgets/button_tips.h"
#include "app_widgets/confirm_why.h"
#include "app_widgets/delete_source.h"
#include "app_widgets/dialog_buttons.h"
#include "app_widgets/dimension_field.h"
#include "app_widgets/expr_field.h"
#include "app_widgets/in_place_value_edit.h"
#include "app_widgets/name_completer.h"
#include "app_widgets/panel_float.h"
#include "app_widgets/panel_header.h"
#include "app_widgets/panel_message.h"
#include "app_widgets/path_list_edit.h"
#include "app_widgets/pattern_box.h"
#include "app_widgets/primitive_box.h"
#include "app_widgets/rich_text_field.h"
#include "app_widgets/selection_field.h"
#include "app_widgets/selection_field_widget.h"
#include "app_widgets/selection_items.h"
#include "app_widgets/session_log.h"
#include "app_widgets/symbol_field.h"
#include "app_widgets/text_box.h"
#include "app_widgets/tolerance_edit.h"
#include "app_widgets/tolerance_editor.h"

#include <QAbstractButton>
#include <QObject>

#include <memory>
#include <utility>

namespace construe::app_widgets {

namespace {

class HookedValueEdit final : public app::InPlaceValueEdit {
public:
    HookedValueEdit(api::Session& session, QWidget& host, InPlaceValueHooks hooks, QObject* parent)
        : app::InPlaceValueEdit(session, host, parent), hooks_(std::move(hooks)) {}

protected:
    bool accept(const Entry& e) override { return !hooks_.accept || hooks_.accept(e); }
    void commit(const Entry& e) override {
        if (hooks_.commit) hooks_.commit(e);
    }
    void escaped() override {
        if (hooks_.escaped) hooks_.escaped();
    }

private:
    InPlaceValueHooks hooks_;
};

}

AppSettings::~AppSettings() = default;
AppSettings* createAppSettings(std::unique_ptr<QSettings> store, QObject* parent, std::optional<QLocale::Territory> territory) { return new app::AppSettings(std::move(store), parent, territory); }
const std::vector<AppSettings::Def>& AppSettings::definitions() { return app::AppSettings::definitions(); }
const AppSettings::Def* AppSettings::find(const QString& key) { return app::AppSettings::find(key); }
std::optional<QVariant> AppSettings::validate(const Def& d, const QVariant& v) { return app::AppSettings::validate(d, v); }
QVariant AppSettings::migrateLegacy(const Def& d, const QVariant& v) { return app::AppSettings::migrateLegacy(d, v); }
AppSettings& AppSettings::shared(bool testMode) { return *&app::AppSettings::shared(testMode); }
BusyDelay::~BusyDelay() = default;
std::unique_ptr<BusyDelay> createBusyDelay(qint64 delayMs) { return std::make_unique<app::BusyDelay>(delayMs); }
BusyBar::~BusyBar() = default;
BusyBar* createBusyBar(QWidget* parent) { return new app::BusyBar(parent); }
double BusyBar::segmentStart(qint64 elapsedMs) { return app::BusyBar::segmentStart(elapsedMs); }
BusyIndicator::~BusyIndicator() = default;
BusyIndicator* createBusyIndicator(QWidget* host, std::function<bool()> busy) { return new app::BusyIndicator(host, std::move(busy)); }
void BusyIndicator::tick() { return app::BusyIndicator::tick(); }
void BusyIndicator::run(const std::function<void()>& fn, const char* what) { return app::BusyIndicator::run(fn, what); }
void BusyIndicator::setRunDelayForTest(int ms) { return app::BusyIndicator::setRunDelayForTest(ms); }
int BusyIndicator::runShownCount() { return app::BusyIndicator::runShownCount(); }
std::vector<std::string> BusyIndicator::shownRunsForTest() { return app::BusyIndicator::shownRunsForTest(); }
void BusyIndicator::clearShownRunsForTest() { return app::BusyIndicator::clearShownRunsForTest(); }
BusyTask::~BusyTask() = default;
std::unique_ptr<BusyTask> createBusyTask(std::function<void()> fn, const char* what, int limitMs, QObject* context, std::function<void()> finished) { return std::make_unique<app::BusyTask>(std::move(fn), what, limitMs, context, std::move(finished)); }
ButtonTips::~ButtonTips() = default;
void ButtonTips::install() { return app::ButtonTips::install(); }
ConfirmWhy::~ConfirmWhy() = default;
ConfirmWhy* createConfirmWhy(QAbstractButton* button) { return new app::ConfirmWhy(button); }
ConfirmWhy* ConfirmWhy::of(const QAbstractButton* button) {
    return button ? button->findChild<app::ConfirmWhy*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
}
DeleteActions::~DeleteActions() = default;
std::unique_ptr<DeleteActions> createDeleteActions(std::function<bool()> can, std::function<void()> del, std::function<QString()> why) { return std::make_unique<app::DeleteActions>(std::move(can), std::move(del), std::move(why)); }
DialogButtons::~DialogButtons() = default;
DialogButtons* createDialogButtons(const QString& okName, const QString& cancelName, QWidget* parent) { return new app::DialogButtons(okName, cancelName, parent); }
DimensionField::~DimensionField() = default;
DimensionField* createDimensionField(const std::string& param, QWidget* value, DimensionField::Tolerance tolerance, QWidget* parent) { return new app::DimensionField(param, value, tolerance, parent); }
DimensionField* DimensionField::of(const QWidget* value) { return app::DimensionField::of(value); }
ExprField::~ExprField() = default;
ExprField* createExprField(QWidget* parent) { return new app::ExprField(parent); }
bool ExprField::anyCheckPending() { return app::ExprField::anyCheckPending(); }
std::vector<QTimer*> ExprField::pendingCheckTimersForTest() { return app::ExprField::pendingCheckTimersForTest(); }
ExprField* ExprField::of(const QWidget* w) { return qobject_cast<app::ExprField*>(const_cast<QWidget*>(w)); }
InPlaceValueEdit::~InPlaceValueEdit() = default;
InPlaceValueEdit* createInPlaceValueEdit(api::Session& session, QWidget& host, InPlaceValueHooks hooks, QObject* parent) {
    return new HookedValueEdit(session, host, std::move(hooks), parent);
}
NameCompleter::~NameCompleter() = default;
NameCompleter* createNameCompleter(QLineEdit* edit, NameCompleter::Source source) { return new app::NameCompleter(edit, source); }
NameCompleter* NameCompleter::of(const QLineEdit* edit) { return app::NameCompleter::of(edit); }
PanelFloatWindow::~PanelFloatWindow() = default;
PanelFloatWindow* createPanelFloatWindow(const QString& title, const QString& objectName, QWidget* owner) { return new app::PanelFloatWindow(title, objectName, owner); }
PanelFloat::~PanelFloat() = default;
PanelFloat* createPanelFloat(QWidget* panel, QSplitter* host, const QString& name, const QString& title, QWidget* owner) { return new app::PanelFloat(panel, host, name, title, owner); }
PanelHeader::~PanelHeader() = default;
PanelHeader* createPanelHeader(const QString& title, const QString& closeName, QWidget* parent) { return new app::PanelHeader(title, closeName, parent); }
PanelHeader* createPanelHeader(const QString& title, const PanelHeader::CommandButtons& names, QWidget* parent) { return new app::PanelHeader(title, names, parent); }
PanelMessage::~PanelMessage() = default;
PanelMessage* createPanelMessage(const QString& objectName, QWidget* parent) { return new app::PanelMessage(objectName, parent); }
PathListEdit::~PathListEdit() = default;
PathListEdit* createPathListEdit(const PathListEdit::Names& names, const QString& addText, const QString& removeText, QWidget* parent) { return new app::PathListEdit(names, addText, removeText, parent); }
PatternBox::~PatternBox() = default;
PatternBox* createPatternBox(QWidget* parent) { return new app::PatternBox(parent); }
PrimitiveBox::~PrimitiveBox() = default;
PrimitiveBox* createPrimitiveBox(QWidget* parent) { return new app::PrimitiveBox(parent); }
RichTextField::~RichTextField() = default;
RichTextField* createRichTextField(const QString& textName, const QString& prefix, QWidget* parent) { return new app::RichTextField(textName, prefix, parent); }
SelectionField::~SelectionField() = default;
std::unique_ptr<SelectionField> createSelectionField(api::Session& s, std::string input) { return std::make_unique<app::SelectionField>(s, input); }
SelectionFieldWidget::~SelectionFieldWidget() = default;
SelectionFieldWidget* createSelectionFieldWidget(const QString& name, const QString& prompt, QWidget* parent) { return new app::SelectionFieldWidget(name, prompt, parent); }
QString SelectionFieldWidget::headerCaption(const std::vector<app::SelectionItem>& items, const QString& prompt, const QString& manyFormat) { return app::SelectionFieldWidget::headerCaption(items, prompt, manyFormat); }
SelectionFieldWidget* SelectionFieldWidget::of(const QWidget* w) { return qobject_cast<app::SelectionFieldWidget*>(const_cast<QWidget*>(w)); }
SelectionFieldGroup::~SelectionFieldGroup() = default;
SelectionFieldGroup* createSelectionFieldGroup(QObject* parent) { return new app::SelectionFieldGroup(parent); }
SelectionItems::~SelectionItems() = default;
SelectionItems* createSelectionItems(const QString& name, QWidget* parent) { return new app::SelectionItems(name, parent); }
void SelectionItems::setView(app::SelectionView* v) { return app::SelectionItems::setView(v); }
app::SelectionView* SelectionItems::view() { return app::SelectionItems::view(); }
SelectionItems* SelectionItems::of(const QWidget* w) { return qobject_cast<app::SelectionItems*>(const_cast<QWidget*>(w)); }
ActionTrace::~ActionTrace() = default;
ActionTrace& actionTrace() { return app::actionTrace(); }
std::unique_ptr<ActionTrace> createActionTrace() { return std::make_unique<app::ActionTrace>(); }
SymbolLineEdit::~SymbolLineEdit() = default;
SymbolLineEdit* createSymbolLineEdit(QWidget* parent) { return new app::SymbolLineEdit(parent); }
TextBox::~TextBox() = default;
TextBox* createTextBox(api::Session& session, QWidget* parent) { return new app::TextBox(session, parent); }
ToleranceEdit::~ToleranceEdit() = default;
ToleranceEdit* createToleranceEdit(QWidget* parent) { return new app::ToleranceEdit(parent); }
ToleranceField::~ToleranceField() = default;
ToleranceField* createToleranceField(QWidget* parent) { return new app::ToleranceField(parent); }
QString ToleranceField::record(const Json& tolerance, bool angular) { return app::ToleranceField::record(tolerance, angular); }
ToleranceField* ToleranceField::of(const QWidget* w) { return qobject_cast<app::ToleranceField*>(const_cast<QWidget*>(w)); }
ToleranceEditor::~ToleranceEditor() = default;
ToleranceEditor* createToleranceEditor(QWidget* parent) { return new app::ToleranceEditor(parent); }
ToleranceBox::~ToleranceBox() = default;
ToleranceBox* createToleranceBox(QWidget* parent) { return new app::ToleranceBox(parent); }

}

namespace construe::app {

QMetaObject::Connection AppSettings::onChanged(QObject* receiver, std::function<void(const QString&)> slot) {
    return QObject::connect(this, &app::AppSettings::changed, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection DialogButtons::onAccepted(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::DialogButtons::accepted, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection DialogButtons::onCancelled(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::DialogButtons::cancelled, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection DimensionField::onToleranceEdited(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::DimensionField::toleranceEdited, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection DimensionField::onAcceptRequested(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::DimensionField::acceptRequested, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection ExprField::onChecked(QObject* receiver, std::function<void(bool)> slot) {
    return QObject::connect(this, &app::ExprField::checked, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection ExprField::onEnterRejected(QObject* receiver, std::function<void(const QString&)> slot) {
    return QObject::connect(this, &app::ExprField::enterRejected, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection InPlaceValueEdit::onHint(QObject* receiver, std::function<void(const QString&)> slot) {
    return QObject::connect(this, &app::InPlaceValueEdit::hint, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection InPlaceValueEdit::onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) {
    return QObject::connect(this, &app::InPlaceValueEdit::commandFailed, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PanelFloatWindow::onDockRequested(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PanelFloatWindow::dockRequested, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PanelFloat::onFloatingChanged(QObject* receiver, std::function<void(bool)> slot) {
    return QObject::connect(this, &app::PanelFloat::floatingChanged, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PanelHeader::onCloseRequested(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PanelHeader::closeRequested, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PanelHeader::onAccepted(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PanelHeader::accepted, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PanelHeader::onCancelled(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PanelHeader::cancelled, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PathListEdit::onAddRequested(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PathListEdit::addRequested, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PathListEdit::onRemoveRequested(QObject* receiver, std::function<void(int)> slot) {
    return QObject::connect(this, &app::PathListEdit::removeRequested, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PathListEdit::onPathsEdited(QObject* receiver, std::function<void(const QStringList&)> slot) {
    return QObject::connect(this, &app::PathListEdit::pathsEdited, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PatternBox::onChanged(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PatternBox::changed, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PatternBox::onAccepted(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PatternBox::accepted, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PatternBox::onCancelled(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PatternBox::cancelled, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PatternBox::onUnlinkRequested(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PatternBox::unlinkRequested, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PatternBox::onLinePickRequested(QObject* receiver, std::function<void(bool)> slot) {
    return QObject::connect(this, &app::PatternBox::linePickRequested, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PrimitiveBox::onAccepted(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PrimitiveBox::accepted, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PrimitiveBox::onCancelled(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PrimitiveBox::cancelled, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection PrimitiveBox::onUnlinkRequested(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::PrimitiveBox::unlinkRequested, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection RichTextField::onHeightChanged(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::RichTextField::heightChanged, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection SelectionFieldWidget::onActivated(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::SelectionFieldWidget::activated, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection SelectionFieldWidget::onRemoved(QObject* receiver, std::function<void(int)> slot) {
    return QObject::connect(this, &app::SelectionFieldWidget::removed, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection SelectionFieldGroup::onActiveChanged(QObject* receiver, std::function<void(app_widgets::SelectionFieldWidget*)> slot) {
    return QObject::connect(this, &app::SelectionFieldGroup::activeChanged, receiver ? receiver : this, [slot = std::move(slot)](app::SelectionFieldWidget* f) { slot(f); });
}

QMetaObject::Connection SelectionItems::onRemoved(QObject* receiver, std::function<void(int)> slot) {
    return QObject::connect(this, &app::SelectionItems::removed, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection SelectionItems::onHoveredChanged(QObject* receiver, std::function<void(int)> slot) {
    return QObject::connect(this, &app::SelectionItems::hoveredChanged, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection SelectionItems::onActivated(QObject* receiver, std::function<void(int)> slot) {
    return QObject::connect(this, &app::SelectionItems::activated, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection TextBox::onAccepted(QObject* receiver, std::function<void(const TextBox::Values&)> slot) {
    return QObject::connect(this, &app::TextBox::accepted, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection ToleranceField::onToleranceEdited(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::ToleranceField::toleranceEdited, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection ToleranceField::onAcceptRequested(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::ToleranceField::acceptRequested, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection ToleranceField::onEnterRejected(QObject* receiver, std::function<void(const QString&)> slot) {
    return QObject::connect(this, &app::ToleranceField::enterRejected, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection ToleranceEditor::onChanged(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::ToleranceEditor::changed, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection ToleranceBox::onAccepted(QObject* receiver, std::function<void(const Json&)> slot) {
    return QObject::connect(this, &app::ToleranceBox::accepted, receiver ? receiver : this, std::move(slot));
}

QMetaObject::Connection ToleranceBox::onRemoved(QObject* receiver, std::function<void()> slot) {
    return QObject::connect(this, &app::ToleranceBox::removed, receiver ? receiver : this, std::move(slot));
}

void SelectionFieldGroup::add(app_widgets::SelectionFieldWidget* f) { add(static_cast<SelectionFieldWidget*>(f)); }

void SelectionFieldGroup::setActive(app_widgets::SelectionFieldWidget* f) { setActive(static_cast<SelectionFieldWidget*>(f)); }

void ConfirmWhy::setLine(QWidget* field, app_widgets::PanelMessage* line) { setLine(field, static_cast<PanelMessage*>(line)); }

}
