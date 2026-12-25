// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/retranslate.h"

#include "app_widgets/messages.h"
#include "app_widgets/panel_section.h"
#include "app_widgets/selection_field_widget.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVariantMap>

#include <map>
#include <set>

namespace construe::app {

namespace {

QString part(const QString& s, const QString& from, const QString& to) {
    if (s.trimmed().isEmpty()) return {};
    if (QString t = translatedText(s, from, to, [&](const QString& v) { return retranslatedText(v, from, to); }); !t.isEmpty()) return t;
    static const QRegularExpression number("\\d+(?:[.,]\\d+)?");
    QStringList nums;
    QString pattern;
    qsizetype last = 0;
    for (auto it = number.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        pattern += s.mid(last, m.capturedStart() - last) + "%" + QString::number(nums.size() + 1);
        nums << m.captured();
        last = m.capturedEnd();
    }
    if (nums.isEmpty() || nums.size() > 9) return {};
    pattern += s.mid(last);
    QString t = translatedText(pattern, from, to);
    if (t.isEmpty()) {
        static const QRegularExpression lead("^(\\d+(?:[.,]\\d+)?)(.*)$");
        const auto m = lead.match(s);
        if (!m.hasMatch()) return {};
        const QString tail = translatedText(m.captured(2), from, to);
        return tail.isEmpty() ? QString() : m.captured(1) + tail;
    }
    for (int i = int(nums.size()); i >= 1; --i) t.replace("%" + QString::number(i), nums[i - 1]);
    return t;
}

template <class Tr>
QString remembered(QObject* o, const QByteArray& slot, const QString& cur, const QString& from, const QString& to, const Tr& tr) {
    const QByteArray name = "construe_i18n_" + slot;
    QVariantMap m = o->property(name.constData()).toMap();
    if (m.value(from).toString() != cur) m.clear();
    m[from] = cur;
    const QString out = m.contains(to) ? m.value(to).toString() : tr(cur);
    m[to] = out;
    o->setProperty(name.constData(), m);
    return out;
}

struct Pieces {
    QString text;
    int left = 0;
};
int letters(const QString& s, const QString& from) {
    const QChar::Script script = from == "ru" ? QChar::Script_Cyrillic : QChar::Script_Latin;
    int n = 0;
    for (const QChar c : s) n += c.isLetter() && c.script() == script;
    return n;
}
Pieces pieces(const QString& s, const QString& from, const QString& to, std::map<QString, Pieces>& memo) {
    if (const auto it = memo.find(s); it != memo.end()) return it->second;
    Pieces best{s, letters(s, from)};
    if (QString t = part(s, from, to); !t.isEmpty()) best = {t, letters(t, from)};
    static const QString seps[] = {"\n", "\t", QString::fromUtf8(" — "), ": ", ", ", "  ", " (", QString::fromUtf8(" ▾"), QString::fromUtf8("▾ ")};
    for (const QString& sep : seps) {
        if (best.left == 0) break;
        for (qsizetype at = s.indexOf(sep); at >= 0; at = s.indexOf(sep, at + 1)) {
            const QString rest = s.mid(at + sep.size());
            const Pieces head = pieces(s.left(at), from, to, memo);
            Pieces cand;
            if (const qsizetype close = rest.lastIndexOf(')'); sep == " (" && close >= 0) {
                const Pieces in = pieces(rest.left(close), from, to, memo), after = pieces(rest.mid(close + 1), from, to, memo);
                cand = {head.text + sep + in.text + ")" + after.text, head.left + in.left + after.left};
            } else {
                const Pieces tail = pieces(rest, from, to, memo);
                cand = {head.text + sep + tail.text, head.left + tail.left};
            }
            if (cand.left < best.left) best = cand;
        }
    }
    return memo[s] = best;
}

}

QString retranslatedText(const QString& s, const QString& from, const QString& to) {
    if (s.isEmpty() || from == to) return s;
    if (QString t = part(s, from, to); !t.isEmpty()) return t;
    if (s.startsWith("<b>") && s.endsWith("</b>")) {
        const QString t = part(s.mid(3, s.size() - 7), from, to);
        return t.isEmpty() ? s : "<b>" + t + "</b>";
    }
    std::map<QString, Pieces> memo;
    const Pieces out = pieces(s, from, to, memo);
    return out.left < letters(s, from) ? out.text : s;
}

void retranslateWidgets(const QString& from, const QString& to) {
    if (from == to) return;
    const auto plain = [&](const QString& s) { return retranslatedText(s, from, to); };
    const auto tr = [&](QObject* o, const QByteArray& slot, const QString& s) { return remembered(o, slot, s, from, to, plain); };
    std::set<QAction*> actions;
    for (QWidget* w : QApplication::allWidgets()) {
        for (QAction* a : w->actions()) actions.insert(a);
        for (QAction* a : w->findChildren<QAction*>(Qt::FindDirectChildrenOnly)) actions.insert(a);
        if (!w->toolTip().isEmpty()) w->setToolTip(tr(w, "toolTip", w->toolTip()));
        if (w->isWindow() && !w->windowTitle().isEmpty()) w->setWindowTitle(tr(w, "windowTitle", w->windowTitle()));
        if (auto* m = qobject_cast<QMenu*>(w)) {
            m->setTitle(tr(m, "title", m->title()));
            continue;
        }
        if (auto* f = qobject_cast<SelectionFieldWidget*>(w)) {
            f->retranslate(from, to);
            continue;
        }
        if (auto* sec = qobject_cast<PanelSection*>(w)) sec->retranslate(from, to);
        if (w->property(PanelSection::HEADER_PROPERTY).toBool()) continue;
        if (auto* b = qobject_cast<QAbstractButton*>(w)) {
            if (!b->text().isEmpty()) b->setText(tr(b, "text", b->text()));
        } else if (auto* l = qobject_cast<QLabel*>(w)) {
            if (!l->text().isEmpty()) l->setText(tr(l, "text", l->text()));
        } else if (auto* g = qobject_cast<QGroupBox*>(w)) {
            g->setTitle(tr(g, "title", g->title()));
        } else if (auto* e = qobject_cast<QLineEdit*>(w)) {
            if (!e->placeholderText().isEmpty()) e->setPlaceholderText(tr(e, "placeholder", e->placeholderText()));
        } else if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) {
            if (!pe->placeholderText().isEmpty()) pe->setPlaceholderText(tr(pe, "placeholder", pe->placeholderText()));
        } else if (auto* c = qobject_cast<QComboBox*>(w)) {
            if (!c->isEditable())
                for (int i = 0; i < c->count(); ++i) c->setItemText(i, tr(c, "item" + QByteArray::number(i), c->itemText(i)));
            else if (c->lineEdit() && !c->lineEdit()->placeholderText().isEmpty())
                c->lineEdit()->setPlaceholderText(tr(c, "placeholder", c->lineEdit()->placeholderText()));
        } else if (auto* tb = qobject_cast<QTabBar*>(w)) {
            for (int i = 0; i < tb->count(); ++i) {
                tb->setTabText(i, tr(tb, "tab" + QByteArray::number(i), tb->tabText(i)));
                if (!tb->tabToolTip(i).isEmpty()) tb->setTabToolTip(i, tr(tb, "tabTip" + QByteArray::number(i), tb->tabToolTip(i)));
            }
        } else if (auto* sp = qobject_cast<QSpinBox*>(w)) {
            sp->setPrefix(tr(sp, "prefix", sp->prefix()));
            sp->setSuffix(tr(sp, "suffix", sp->suffix()));
        } else if (auto* dp = qobject_cast<QDoubleSpinBox*>(w)) {
            dp->setPrefix(tr(dp, "prefix", dp->prefix()));
            dp->setSuffix(tr(dp, "suffix", dp->suffix()));
        } else if (auto* tw = qobject_cast<QTableWidget*>(w)) {
            for (int i = 0; i < tw->columnCount(); ++i)
                if (auto* h = tw->horizontalHeaderItem(i)) h->setText(tr(tw, "header" + QByteArray::number(i), h->text()));
        } else if (auto* lw = qobject_cast<QListWidget*>(w); lw && lw->property("retranslateItems").toBool()) {
            for (int i = 0; i < lw->count(); ++i) lw->item(i)->setText(tr(lw, "item" + QByteArray::number(i), lw->item(i)->text()));
        } else if (auto* tree = qobject_cast<QTreeWidget*>(w)) {
            if (auto* h = tree->headerItem())
                for (int i = 0; i < tree->columnCount(); ++i) h->setText(i, tr(tree, "header" + QByteArray::number(i), h->text(i)));
        }
    }
    for (QAction* a : actions) {
        if (a->isSeparator()) continue;
        QString implicit = QString(a->text()).remove('&').trimmed();
        if (implicit.endsWith(QString::fromUtf8("…"))) implicit.chop(1);
        else if (implicit.endsWith("...")) implicit.chop(3);
        const bool ownTip = a->toolTip() != implicit;
        const QString tip = a->toolTip();
        if (!a->text().isEmpty()) a->setText(tr(a, "text", a->text()));
        if (ownTip && !tip.isEmpty()) a->setToolTip(tr(a, "toolTip", tip));
    }
}

}
