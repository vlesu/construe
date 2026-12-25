// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"

#include "app_widgets/command_registry.h"
#include "app_service/constraint_commands.h"
#include "app_service/key_map.h"
#include "app_widgets/keys.h"
#include "app_widgets/session_log_api.h"

#include <QAction>
#include <QApplication>
#include <QKeyEvent>

#include <functional>
#include <map>

namespace construe::app {

namespace {

class FunctionFilter : public QObject {
public:
    FunctionFilter(QObject* owner, std::function<bool(QObject*, QEvent*)> f) : QObject(owner), f_(std::move(f)) {}

protected:
    bool eventFilter(QObject* o, QEvent* e) override { return f_(o, e); }

private:
    std::function<bool(QObject*, QEvent*)> f_;
};

KeyMap keyMapOfSettings(const app_widgets::AppSettings& s) {
    std::map<QString, QString> filters;
    for (const KeyRow& r : keyRows())
        if (r.filter) filters[r.filterSetting] = s.value(r.filterSetting).toString();
    return KeyMap::fromSettings(s.value("keys/commands").toString(), filters);
}

bool isModifierKey(int k) {
    return k == Qt::Key_Shift || k == Qt::Key_Control || k == Qt::Key_Alt || k == Qt::Key_Meta || k == Qt::Key_AltGr;
}

}

void MainWindow::installKeyRouter() {
    qApp->installEventFilter(new FunctionFilter(this, [this](QObject* o, QEvent* e) {
        return e->type() == QEvent::KeyPress && routeKey(o, static_cast<QKeyEvent*>(e));
    }));
}

void MainWindow::applyKeyMap() {
    keyMap_ = keyMapOfSettings(*appSettings_);
    setCommandKeyOverrides(keyMap_.recordKeys());
    for (QAction* a : findChildren<QAction*>()) {
        if (!a->property("keyAction").toBool()) continue;
        const CommandSpec* c = commandSpec(a->objectName().toStdString());
        if (!c) continue;
        const QList<QKeySequence> keys = a->objectName() == "actionCommandSearch" ? windowKeys(commandShortcuts(*c)) : commandShortcuts(*c);
        if (a->shortcuts() != keys) a->setShortcuts(keys);
        if (a->objectName() == "actionContextHelp")
            for (QAction* sa : findChildren<QAction*>("actionContextHelpSettings")) sa->setShortcuts(keys);
    }
    const bool assigned = !keyMap_.recordKeys().empty();
    if (!assigned && !keyTextsAssigned_) return;
    keyTextsAssigned_ = assigned;
    for (const ConstraintCommand& cc : sketchConstraintCommands())
        if (QAction* a = findChild<QAction*>("actionConstraint_" + cc.type)) a->setText(cc.menuText());
    refreshCommandTexts();
    updateAvailability();
}

bool MainWindow::routeKey(QObject* o, QKeyEvent* k) {
    if (routingKey_ || keyMap_.overrides().empty() || !o->isWidgetType()) return false;
    auto* target = static_cast<QWidget*>(o);
    if (target->window() != this || QApplication::activeModalWidget() || QApplication::activePopupWidget()) return false;
    if (isTextField(target) || isTextField(QApplication::focusWidget())) return false;
    static const QKeyEvent* seen = nullptr;
    static quint64 seenStamp = 0;
    static int seenKey = 0;
    const bool same = seen == k && seenStamp == k->timestamp() && seenKey == k->key();
    seen = k, seenStamp = k->timestamp(), seenKey = k->key();
    if (same) return false;
    const int pk = physicalKey(k);
    if (isModifierKey(pk)) return false;
    const Qt::KeyboardModifiers m = k->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    const QString pressed = QKeySequence(QKeyCombination(m, Qt::Key(pk))).toString(QKeySequence::PortableText);
    const KeyContext ctx = mode_ == Mode::Sketch ? KeyContext::Sketch : mode_ == Mode::Part ? KeyContext::Part : KeyContext::All;
    const KeyMap::Route r = keyMap_.route(ctx, pressed);
    if (r.kind == KeyMap::Route::Kind::None) return false;
    if (r.kind == KeyMap::Route::Kind::Swallow) {
        traceAction("key " + pressed + " freed");
        return true;
    }
    const QKeySequence s = QKeySequence::fromString(r.key, QKeySequence::PortableText);
    if (s.isEmpty()) return false;
    const int key = s[0].key();
    const Qt::KeyboardModifiers dm = s[0].keyboardModifiers();
    QString t;
    if (key >= Qt::Key_A && key <= Qt::Key_Z) t = QChar((dm & Qt::ShiftModifier) ? key : key - Qt::Key_A + 'a');
    else if (key >= 0x20 && key < 0x7f) t = QChar(key);
    traceAction("key " + pressed + " -> " + r.key);
    routingKey_ = true;
    QKeyEvent press(QEvent::KeyPress, key, dm, t);
    QCoreApplication::sendEvent(o, &press);
    QKeyEvent release(QEvent::KeyRelease, key, dm, t);
    QCoreApplication::sendEvent(o, &release);
    routingKey_ = false;
    return true;
}

}
