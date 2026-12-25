// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/name_completer.h"

#include "app_widgets/theme.h"
#include "expr/expression.h"
#include "api_variables/variables_types.h"

#include <QFocusEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>

#include <set>

namespace construe::app {

namespace {

bool identChar(QChar c) { return c.isLetterOrNumber() || c == '_'; }

}

NameCompletion completeName(const QString& text, int cursor, const std::vector<api::ExpressionName>& names) {
    NameCompletion out;
    cursor = std::clamp(cursor, 0, int(text.size()));
    if (text.left(cursor).count('"') % 2 == 1) return out;
    int start = cursor;
    while (start > 0 && (identChar(text[start - 1]) || (text[start - 1] == '.' && start - 1 > 0 && identChar(text[start - 2])))) --start;
    while (start < cursor && !(text[start].isLetter() || text[start] == '_')) ++start;
    if (start >= cursor) return out;
    int b = start;
    while (b > 0 && text[b - 1] == ' ') --b;
    if (b > 0 && (text[b - 1].isDigit() || (text[b - 1] == '.' && b > 1 && text[b - 2].isDigit()))) return out;
    const QString frag = text.mid(start, cursor - start);
    if (!frag.contains('.') && expr::isReservedName(frag.toStdString())) {
        bool function = false;
        for (const auto& n : names) function = function || (n.kind == api::ExpressionName::Kind::Builtin && QString::fromStdString(n.name) == frag);
        if (!function) return out;
    }
    out.start = start;
    out.length = int(frag.size());
    const int dot = int(frag.lastIndexOf('.'));
    const QString scope = dot >= 0 ? frag.left(dot + 1) : QString();
    const QString part = frag.mid(dot + 1).toLower();
    std::vector<NameCompletion::Item> prefix, inside;
    std::set<QString> seen;
    for (const auto& n : names) {
        const QString full = QString::fromStdString(n.name);
        if (!scope.isEmpty() && !full.startsWith(scope, Qt::CaseInsensitive)) continue;
        const QString rest = full.mid(scope.size());
        const int d = int(rest.indexOf('.'));
        const QString level = d >= 0 ? rest.left(d + 1) : rest;
        const QString key = level.toLower();
        const QString word = d >= 0 ? level.chopped(1).toLower() : key;
        if (!word.contains(part)) continue;
        if (!seen.insert(key).second) continue;
        NameCompletion::Item it;
        const QString base = full.left(scope.size()) + level;
        if (d >= 0) {
            it.insert = base;
            it.display = base + QString::fromUtf8("…");
        } else if (n.kind != api::ExpressionName::Kind::Variable) {
            it.insert = base + "(";
            QStringList ps;
            for (const auto& p : n.params) ps << QString::fromStdString(p);
            it.display = base + "(" + (n.params.empty() ? QString::fromUtf8("…") : ps.join(", ")) + ")";
        } else {
            it.insert = it.display = base;
        }
        (word.startsWith(part) ? prefix : inside).push_back(it);
    }
    for (auto* v : {&prefix, &inside})
        for (const auto& it : *v)
            if (int(out.items.size()) < COMPLETE_MAX_ROWS) out.items.push_back(it);
    for (const auto& it : out.items)
        if (it.insert.compare(frag, Qt::CaseSensitive) == 0) {
            out.items.clear();
            break;
        }
    return out;
}

namespace {
const char* const PROP = "construeNameCompleter";
}

NameCompleter::NameCompleter(QLineEdit* edit, Source source) : QObject(edit), edit_(edit), source_(std::move(source)), list_(new QListWidget) {
    edit_->setProperty(PROP, QVariant::fromValue(static_cast<QObject*>(this)));
    list_->setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint);
    list_->setAttribute(Qt::WA_ShowWithoutActivating);
    list_->setFocusPolicy(Qt::NoFocus);
    list_->setObjectName("nameCompletion");
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(edit_, &QObject::destroyed, list_, &QObject::deleteLater);
    connect(edit_, &QLineEdit::textEdited, this, [this] { update(); });
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
        const int row = list_->row(it);
        hide();
        insert(row);
    });
    edit_->installEventFilter(this);
}

NameCompleter* NameCompleter::of(const QLineEdit* edit) {
    return edit ? qobject_cast<NameCompleter*>(edit->property(PROP).value<QObject*>()) : nullptr;
}

QWidget* NameCompleter::popup() const { return list_; }

bool NameCompleter::popupVisible() const { return list_->isVisible(); }

QStringList NameCompleter::shownRows() const {
    QStringList out;
    if (popupVisible())
        for (int i = 0; i < list_->count(); ++i) out << list_->item(i)->text();
    return out;
}

void NameCompleter::hide() { list_->hide(); }

bool NameCompleter::eventFilter(QObject* o, QEvent* e) {
    if (o != edit_) return QObject::eventFilter(o, e);
    if (e->type() == QEvent::FocusOut || e->type() == QEvent::Hide) hide();
    if (e->type() == QEvent::KeyPress && popupVisible()) {
        const int k = static_cast<QKeyEvent*>(e)->key();
        const int n = list_->count();
        if (k == Qt::Key_Down || k == Qt::Key_Up) {
            const int row = (std::max(0, list_->currentRow()) + (k == Qt::Key_Down ? 1 : n - 1)) % std::max(1, n);
            list_->setCurrentRow(row);
            return true;
        }
        if (k == Qt::Key_Tab || k == Qt::Key_Backtab || k == Qt::Key_Return || k == Qt::Key_Enter) {
            const int row = std::max(0, list_->currentRow());
            hide();
            insert(row);
            return true;
        }
        if (k == Qt::Key_Escape) {
            hide();
            return true;
        }
    }
    return QObject::eventFilter(o, e);
}

void NameCompleter::update() {
    shown_ = source_ ? completeName(edit_->text(), edit_->cursorPosition(), source_()) : NameCompletion{};
    if (shown_.items.empty() || !edit_->isVisible()) {
        hide();
        return;
    }
    list_->clear();
    for (const auto& it : shown_.items) list_->addItem(it.display);
    list_->setCurrentRow(0);
    const int x = std::clamp(edit_->fontMetrics().horizontalAdvance(edit_->text().left(shown_.start)), 0, std::max(0, edit_->width() - 40));
    const int rowH = list_->sizeHintForRow(0) > 0 ? list_->sizeHintForRow(0) : edit_->fontMetrics().height() + 4;
    const int w = std::max(160, list_->sizeHintForColumn(0) + 24);
    list_->resize(w, rowH * int(shown_.items.size()) + 2 * list_->frameWidth() + 2);
    list_->move(edit_->mapToGlobal(QPoint(x, edit_->height())));
    list_->show();
    list_->raise();
}

void NameCompleter::insert(int row) {
    if (row < 0 || row >= int(shown_.items.size())) return;
    const auto it = shown_.items[size_t(row)];
    QString t = edit_->text();
    t.replace(shown_.start, shown_.length, it.insert);
    const int at = shown_.start + int(it.insert.size());
    edit_->setText(t);
    edit_->setCursorPosition(at);
    emit edit_->textEdited(t);
}

}
