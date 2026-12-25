// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/confirm_why.h"

#include "app_widgets/expr_field.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_message.h"
#include "app_widgets/popup_box.h"

#include <QAbstractButton>
#include <QBoxLayout>
#include <QEvent>
#include <QFocusEvent>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QTimer>
#include <QWidget>

#include <functional>

namespace construe::app {

namespace {

bool itemHolds(QLayoutItem* item, const QWidget* w);

bool layoutHolds(QLayout* l, const QWidget* w) {
    for (int i = 0; i < l->count(); ++i)
        if (itemHolds(l->itemAt(i), w)) return true;
    return false;
}

bool itemHolds(QLayoutItem* item, const QWidget* w) {
    if (!item) return false;
    if (QWidget* iw = item->widget()) return iw == w || iw->isAncestorOf(w);
    if (QLayout* il = item->layout()) return layoutHolds(il, w);
    return false;
}

int layoutDepth(const QLayout* l) {
    int d = 0;
    for (const QObject* p = l->parent(); p && qobject_cast<const QLayout*>(p); p = p->parent()) ++d;
    return d;
}

int formRow(QFormLayout* f, const QWidget* w) {
    for (int r = 0; r < f->rowCount(); ++r)
        for (auto role : {QFormLayout::LabelRole, QFormLayout::FieldRole, QFormLayout::SpanningRole})
            if (itemHolds(f->itemAt(r, role), w)) return r;
    return -1;
}

void collectLayouts(QLayout* l, std::vector<QLayout*>& out) {
    if (!l) return;
    out.push_back(l);
    for (int i = 0; i < l->count(); ++i)
        if (QLayout* il = l->itemAt(i)->layout()) collectLayouts(il, out);
}

QLayout* innermost(const QWidget* field, const std::function<bool(QLayout*)>& fits) {
    for (const QWidget* p = field->parentWidget(); p; p = p->isWindow() ? nullptr : p->parentWidget()) {
        std::vector<QLayout*> all;
        collectLayouts(p->layout(), all);
        QLayout* best = nullptr;
        int bestDepth = -1;
        for (QLayout* l : all)
            if (fits(l) && layoutHolds(l, field) && layoutDepth(l) > bestDepth) best = l, bestDepth = layoutDepth(l);
        if (best) return best;
    }
    return nullptr;
}

QLayout* rowLayout(const QWidget* field) {
    return innermost(field, [](QLayout* l) {
        auto* box = qobject_cast<QBoxLayout*>(l);
        return qobject_cast<QFormLayout*>(l) || (box && box->direction() == QBoxLayout::TopToBottom);
    });
}

}

QStringList confirmReasons(const std::vector<ConfirmBlocker>& blockers) {
    QStringList out;
    for (const auto& b : blockers)
        if (!b.why.isEmpty() && !out.contains(b.why)) out << b.why;
    return out;
}

QString confirmWhyTooltip(const QString& head, const QStringList& reasons) {
    if (reasons.isEmpty()) return {};
    QStringList lines;
    if (!head.isEmpty()) lines << head;
    lines << reasons;
    return lines.join('\n');
}

QString fieldCaption(const QWidget* field) {
    if (!field) return {};
    QString caption;
    innermost(field, [&](QLayout* l) {
        auto* f = qobject_cast<QFormLayout*>(l);
        if (!f) return false;
        const int r = formRow(f, field);
        QLayoutItem* li = r < 0 ? nullptr : f->itemAt(r, QFormLayout::LabelRole);
        auto* label = li ? qobject_cast<QLabel*>(li->widget()) : nullptr;
        if (!label || label->text().isEmpty()) return false;
        caption = label->text();
        return true;
    });
    if (caption.isEmpty()) caption = field->accessibleName();
    if (caption.isEmpty())
        if (auto* le = qobject_cast<const QLineEdit*>(field)) caption = le->placeholderText();
    caption.remove('&');
    caption = caption.trimmed();
    while (caption.endsWith(':')) caption.chop(1);
    return caption.trimmed();
}

QString inputFieldReason(const QWidget* field) {
    if (!field) return {};
    const QString caption = fieldCaption(field);
    const QString fill = caption.isEmpty() ? text("ui.why.fillAny") : text("ui.why.fill", {{"field", caption}});
    if (auto* e = qobject_cast<const ExprField*>(field)) {
        if (e->text().trimmed().isEmpty()) return fill;
        if (!e->valid() && !e->toolTip().isEmpty())
            return caption.isEmpty() ? e->toolTip() : text("ui.why.invalid", {{"field", caption}, {"error", e->toolTip()}});
        return {};
    }
    if (auto* le = qobject_cast<const QLineEdit*>(field)) return le->text().trimmed().isEmpty() ? fill : QString();
    if (auto* pe = qobject_cast<const QPlainTextEdit*>(field)) return pe->toPlainText().trimmed().isEmpty() ? fill : QString();
    return {};
}

QString invalidFieldReason(const QWidget* field) {
    const QString r = inputFieldReason(field);
    if (!r.isEmpty()) return r;
    const QString caption = fieldCaption(field);
    return caption.isEmpty() ? text("ui.why.badAny") : text("ui.why.bad", {{"field", caption}});
}

QString checkOneReason(const QWidget* list) {
    const QString caption = fieldCaption(list);
    return caption.isEmpty() ? text("ui.why.checkOneAny") : text("ui.why.checkOne", {{"field", caption}});
}

ConfirmWhy::ConfirmWhy(QAbstractButton* button) : QObject(button), button_(button) { addTrigger(button); }

void ConfirmWhy::setLine(QWidget* field, PanelMessage* line) {
    lines_[field] = line;
    madeLine_.insert(field);
    watch(field);
}

void ConfirmWhy::addTrigger(QAbstractButton* button) {
    if (!button) return;
    triggers_.insert(button);
    button->installEventFilter(this);
}

void ConfirmWhy::watch(QWidget* field) {
    if (!field || watched_.count(field)) return;
    watched_.insert(field);
    field->installEventFilter(this);
    if (auto* e = qobject_cast<ExprField*>(field)) connect(e, &ExprField::checked, this, [this] { reapply(); });
    for (QWidget* c : field->findChildren<QWidget*>())
        if (c->focusPolicy() != Qt::NoFocus) {
            parts_[c] = field;
            c->installEventFilter(this);
        }
    connect(field, &QObject::destroyed, this, [this, field] {
        watched_.erase(field);
        for (auto it = parts_.begin(); it != parts_.end();) it = it->second == field ? parts_.erase(it) : std::next(it);
        marked_.erase(field);
        touched_.erase(field);
        notes_.erase(field);
        lines_.erase(field);
        madeLine_.erase(field);
        blockers_.clear();
    });
}

PanelMessage* ConfirmWhy::line(const QWidget* field) const {
    const auto it = lines_.find(field);
    return it == lines_.end() ? nullptr : it->second.data();
}

PanelMessage* ConfirmWhy::lineFor(QWidget* field) {
    if (!madeLine_.count(field)) {
        madeLine_.insert(field);
        if (QLayout* l = rowLayout(field)) {
            const QString name = field->objectName().isEmpty() ? QString("confirmWhy") : field->objectName() + "Why";
            auto* line = new PanelMessage(name);
            if (auto* f = qobject_cast<QFormLayout*>(l)) {
                f->insertRow(formRow(f, field) + 1, static_cast<QWidget*>(nullptr), line);
            } else if (auto* box = qobject_cast<QBoxLayout*>(l)) {
                int i = 0;
                while (i < box->count() && !itemHolds(box->itemAt(i), field)) ++i;
                box->insertWidget(i + 1, line);
            }
            lines_[field] = line;
        }
    }
    return line(field);
}

void ConfirmWhy::show(QWidget* field, const QString& why) {
    if (PanelMessage* l = why.isEmpty() ? line(field) : lineFor(field))
        if (l->text() != why || l->isHidden() != why.isEmpty()) l->setMessage(why);
    if (!why.isEmpty()) {
        markFieldError(field, FieldMark::Error);
        marked_.insert(field);
    } else if (marked_.erase(field)) {
        auto* e = qobject_cast<ExprField*>(field);
        markFieldError(field, e && !e->valid() ? FieldMark::Error : FieldMark::None);
    }
}

void ConfirmWhy::setNote(QWidget* field, const QString& note) {
    watch(field);
    if (note.isEmpty()) notes_.erase(field);
    else notes_[field] = note;
    reapply();
}

void ConfirmWhy::update(const std::vector<ConfirmBlocker>& blockers, const QString& head, const QString& availableTip,
                        std::optional<bool> available) {
    blockers_ = blockers;
    available_ = available;
    head_ = head;
    availableTip_ = availableTip;
    for (const auto& b : blockers_) watch(b.field);
    reapply();
}

void ConfirmWhy::reapply() {
    reasons_ = confirmReasons(blockers_);
    if (button_) {
        button_->setEnabled(available_ ? *available_ : reasons_.isEmpty());
        button_->setToolTip(button_->isEnabled() ? availableTip_ : confirmWhyTooltip(head_, reasons_));
    }
    std::map<QWidget*, QString> why;
    for (const auto& b : blockers_)
        if (b.field && !why.count(b.field)) why[b.field] = touched(b.field) ? b.why : QString();
    for (const auto& [f, note] : notes_) why[const_cast<QWidget*>(f)] = note;
    for (QWidget* f : std::set<QWidget*>(watched_))
        show(f, why.count(f) ? why[f] : QString());
}

void ConfirmWhy::touchAll() {
    all_ = true;
    reapply();
}

void ConfirmWhy::untouch() {
    all_ = false;
    touched_.clear();
    reapply();
}

void ConfirmWhy::untouch(QWidget* field) {
    touched_.erase(field);
    if (all_) {
        all_ = false;
        for (QWidget* f : watched_)
            if (f != field) touched_.insert(f);
    }
    reapply();
}

bool ConfirmWhy::touched(const QWidget* field) const { return all_ || touched_.count(field) > 0; }

bool ConfirmWhy::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::FocusOut) {
        const auto reason = static_cast<QFocusEvent*>(e)->reason();
        auto* w = qobject_cast<QWidget*>(o);
        if (const auto it = parts_.find(w); it != parts_.end()) w = it->second;
        if (w && watched_.count(w) && reason != Qt::ActiveWindowFocusReason && reason != Qt::PopupFocusReason) {
            touched_.insert(w);
            reapply();
            QTimer::singleShot(0, this, [this] { reapply(); });
        }
    } else if (e->type() == QEvent::MouseButtonPress) {
        auto* b = qobject_cast<QAbstractButton*>(o);
        if (b && !b->isEnabled() && triggers_.count(b)) touchAll();
    }
    return QObject::eventFilter(o, e);
}

}
