// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/command_search.h"

#include "app_widgets/command_registry.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace construe::app {

namespace {

QString norm(QString s) {
    s = s.toLower();
    s.replace(QChar(0x0451), QChar(0x0435));
    return s;
}

}

std::vector<int> rankCommands(const std::vector<SearchEntry>& entries, const QString& query) {
    const QString q = norm(query).simplified();
    std::vector<int> out;
    if (q.isEmpty()) return out;
    const QStringList qw = q.split(' ', Qt::SkipEmptyParts);
    std::vector<std::pair<int, int>> scored;
    for (int i = 0; i < int(entries.size()); ++i) {
        const SearchEntry& e = entries[size_t(i)];
        const QString title = norm(e.title);
        QStringList hay = {title};
        for (const QString& w : e.words) hay << norm(w);
        const QStringList keys = e.key.split(", ", Qt::SkipEmptyParts);
        const bool byKey = std::any_of(keys.begin(), keys.end(), [&](const QString& k) { return norm(k) == q; });
        bool all = true;
        for (const QString& w : qw)
            if (std::none_of(hay.begin(), hay.end(), [&](const QString& h) { return h.contains(w); })) all = false;
        if (!all && !byKey) continue;
        int rank = 3;
        if (byKey) rank = 0;
        else {
            for (const QString& h : hay) {
                if (h.startsWith(q)) rank = std::min(rank, 0);
                else if (h.startsWith(qw.front()) || h.contains(' ' + qw.front())) rank = std::min(rank, 1);
                else if (h.contains(qw.front())) rank = std::min(rank, 2);
            }
        }
        scored.push_back({rank * 2 + (e.available ? 0 : 1), i});
    }
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [r, i] : scored) out.push_back(i);
    return out;
}

CommandSearch::CommandSearch(QWidget* parent) : QFrame(parent) {
    setObjectName("commandSearch");
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(4, 4, 4, 4);
    field_ = new QLineEdit(this);
    field_->setObjectName("commandSearchField");
    field_->setPlaceholderText(text("ui.commandSearch.placeholder"));
    field_->setClearButtonEnabled(true);
    list_ = new QListWidget(this);
    list_->setObjectName("commandSearchList");
    list_->setIconSize(QSize(CONTEXT_BAR_ICON_PX, CONTEXT_BAR_ICON_PX));
    list_->setFocusPolicy(Qt::NoFocus);
    l->addWidget(field_);
    l->addWidget(list_);
    setFixedWidth(SEARCH_W_PX);
    connect(field_, &QLineEdit::textChanged, this, [this] { refill(); });
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
        list_->setCurrentItem(it);
        runCurrent();
    });
    field_->installEventFilter(this);
    qApp->installEventFilter(this);
    hide();
}

void CommandSearch::open(const std::vector<SearchEntry>& entries, const QStringList& recent, QPoint at) {
    entries_ = entries;
    recent_ = recent;
    field_->clear();
    refill();
    adjustSize();
    QWidget* p = parentWidget();
    at.setX(std::clamp(at.x(), 0, std::max(0, p->width() - width())));
    at.setY(std::clamp(at.y(), 0, std::max(0, p->height() - height())));
    move(at);
    show();
    raise();
    field_->setFocus(Qt::ShortcutFocusReason);
}

void CommandSearch::refill() {
    list_->clear();
    std::vector<int> idx = rankCommands(entries_, field_->text());
    if (field_->text().trimmed().isEmpty()) {
        for (const QString& r : recent_)
            for (int i = 0; i < int(entries_.size()); ++i)
                if (entries_[size_t(i)].object == r) idx.push_back(i);
        for (int i = 0; i < int(entries_.size()); ++i)
            if (std::find(idx.begin(), idx.end(), i) == idx.end()) idx.push_back(i);
    }
    for (int i : idx) {
        const SearchEntry& e = entries_[size_t(i)];
        auto* it = new QListWidgetItem(e.icon, e.key.isEmpty() ? e.title : e.title + "    " + keyLabel(e.key), list_);
        it->setData(Qt::UserRole, e.object);
        if (!e.available) {
            it->setFlags(it->flags() & ~Qt::ItemIsEnabled);
            it->setToolTip(e.why);
            it->setText(it->text() + QString::fromUtf8(" — ") + e.why);
        }
    }
    for (int r = 0; r < list_->count(); ++r)
        if (list_->item(r)->flags() & Qt::ItemIsEnabled) {
            list_->setCurrentRow(r);
            break;
        }
    const int rowH = std::max(list_->sizeHintForRow(0), 1);
    list_->setFixedHeight(rowH * std::min(SEARCH_MAX_ROWS, std::max(1, list_->count())) + 2 * list_->frameWidth());
    adjustSize();
}

QStringList CommandSearch::shownObjects() const {
    QStringList out;
    for (int r = 0; r < list_->count(); ++r) out << list_->item(r)->data(Qt::UserRole).toString();
    return out;
}

void CommandSearch::runCurrent() {
    QListWidgetItem* it = list_->currentItem();
    if (!it || !(it->flags() & Qt::ItemIsEnabled)) return;
    const QString object = it->data(Qt::UserRole).toString();
    hide();
    emit chosen(object);
}

bool CommandSearch::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::MouseButtonPress && isVisible()) {
        auto* wgt = qobject_cast<QWidget*>(o);
        if (wgt && wgt != this && !isAncestorOf(wgt)) hide();
        return false;
    }
    if (o == field_ && e->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(e);
        auto step = [this](int d) {
            for (int r = list_->currentRow() + d; r >= 0 && r < list_->count(); r += d)
                if (list_->item(r)->flags() & Qt::ItemIsEnabled) {
                    list_->setCurrentRow(r);
                    return;
                }
        };
        switch (k->key()) {
            case Qt::Key_Down: step(1); return true;
            case Qt::Key_Up: step(-1); return true;
            case Qt::Key_Return:
            case Qt::Key_Enter: runCurrent(); return true;
            case Qt::Key_Escape: hide(); return true;
            default: break;
        }
    }
    return QFrame::eventFilter(o, e);
}

}
