// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/settings_pages.h"

#include "app_widgets/messages.h"
#include "app_widgets/theme.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace construe::app {

QString settingsSearchKey(const QString& s) {
    QString k = s;
    k.remove('&');
    k = k.trimmed().toLower();
    k.replace(QChar(0x0451), QChar(0x0435));
    return k;
}

bool settingsTextMatches(const QString& query, const QStringList& texts) {
    const QString q = settingsSearchKey(query);
    if (q.isEmpty()) return false;
    return std::any_of(texts.begin(), texts.end(), [&](const QString& t) { return settingsSearchKey(t).contains(q); });
}

SettingsPages::SettingsPages(const QString& prefix, QWidget* parent) : QWidget(parent), prefix_(prefix) {
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    auto* left = new QVBoxLayout;
    search_ = new QLineEdit;
    search_->setObjectName(prefix + "Search");
    search_->setPlaceholderText(txt("ui.settings.search"));
    search_->setClearButtonEnabled(true);
    left->addWidget(search_);
    list_ = new QListWidget;
    list_->setObjectName(prefix + "Sections");
    list_->setProperty("retranslateItems", true);
    list_->setFixedWidth(SETTINGS_SECTIONS_W_PX);
    left->addWidget(list_, 1);
    noMatch_ = new QLabel(txt("ui.settings.noMatch"));
    noMatch_->setObjectName(prefix + "NoMatch");
    noMatch_->setWordWrap(true);
    noMatch_->setFixedWidth(SETTINGS_SECTIONS_W_PX);
    noMatch_->hide();
    left->addWidget(noMatch_);
    h->addLayout(left);
    stack_ = new QStackedWidget;
    stack_->setObjectName(prefix + "Pages");
    h->addWidget(stack_, 1);

    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row != current_) setCurrentSection(row);
    });
    connect(search_, &QLineEdit::textChanged, this, [this] { applyFilter(); });
}

int SettingsPages::addSection(const QString& id, const QString& title) {
    Section s;
    s.id = id;
    s.scroll = new QScrollArea;
    s.scroll->setObjectName(prefix_ + "Page_" + id);
    s.scroll->setWidgetResizable(true);
    s.scroll->setFrameShape(QFrame::NoFrame);
    s.body = new QWidget;
    s.layout = new QVBoxLayout(s.body);
    s.scroll->setWidget(s.body);
    stack_->addWidget(s.scroll);
    auto* item = new QListWidgetItem(title);
    item->setData(Qt::UserRole, id);
    list_->addItem(item);
    sections_.push_back(std::move(s));
    if (current_ < 0) setCurrentSection(0);
    return int(sections_.size()) - 1;
}

void SettingsPages::addGroup(int section, const QString& id, const QString& title) {
    Section& s = sections_[size_t(section)];
    auto* g = new QLabel(title);
    g->setObjectName(prefix_ + "Group_" + id);
    QFont f = g->font();
    f.setBold(true);
    g->setFont(f);
    if (!s.rows.empty()) s.layout->addSpacing(SETTINGS_GROUP_GAP_PX);
    s.layout->addWidget(g);
    s.group = g;
}

QWidget* SettingsPages::insertRow(int section, const QString& id, const QString& label, QWidget* field, const QStringList& keys) {
    Section& s = sections_[size_t(section)];
    auto* row = new QWidget;
    row->setObjectName(prefix_ + "Row_" + id);
    row->setAttribute(Qt::WA_StyledBackground, true);
    row->setProperty("settingKeys", keys);
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(SETTINGS_ROW_PAD_PX, SETTINGS_ROW_PAD_PX, SETTINGS_ROW_PAD_PX, SETTINGS_ROW_PAD_PX);
    QLabel* l = nullptr;
    if (!label.isEmpty()) {
        l = new QLabel(label);
        l->setWordWrap(true);
        l->setBuddy(field);
        h->addWidget(l, 0, Qt::AlignTop | Qt::AlignLeft);
    }
    h->addWidget(field, 1);
    s.layout->addWidget(row);
    s.rows.push_back({row, l, field, s.group, keys});
    return row;
}

QWidget* SettingsPages::addRow(int section, const QString& id, const QString& label, QWidget* field, const QStringList& keys) {
    return insertRow(section, id, label, field, keys);
}

QWidget* SettingsPages::addRow(int section, const QString& id, const QString& label, QLayout* field, const QStringList& keys) {
    auto* holder = new QWidget;
    field->setContentsMargins(0, 0, 0, 0);
    holder->setLayout(field);
    return insertRow(section, id, label, holder, keys);
}

void SettingsPages::finish() {
    for (Section& s : sections_) {
        int w = 0;
        for (const Row& r : s.rows)
            if (r.label) w = std::max(w, std::min(r.label->sizeHint().width(), SETTINGS_LABEL_MAX_W_PX));
        for (const Row& r : s.rows)
            if (r.label) r.label->setFixedWidth(w);
        s.layout->addStretch(1);
    }
}

void SettingsPages::setCurrentSection(int section) {
    if (section < 0 || section >= sectionCount()) return;
    clearTarget();
    const bool changed = section != current_;
    current_ = section;
    stack_->setCurrentIndex(section);
    if (list_->currentRow() != section) {
        const QSignalBlocker block(list_);
        list_->setCurrentRow(section);
    }
    if (changed) emit sectionChanged(section);
}

QString SettingsPages::sectionTitle(int section) const {
    const QListWidgetItem* it = list_->item(section);
    return it ? it->text() : QString();
}

bool SettingsPages::sectionVisible(int section) const {
    const QListWidgetItem* it = list_->item(section);
    return it && !it->isHidden();
}

QString SettingsPages::filter() const { return search_->text(); }

void SettingsPages::setFilter(const QString& query) { search_->setText(query); }

QStringList SettingsPages::rowTexts(int, const Row& r) const {
    QStringList t;
    if (r.label) t << r.label->text();
    if (r.group) t << r.group->text();
    if (auto* b = qobject_cast<QAbstractButton*>(r.field)) t << b->text();
    if (auto* l = qobject_cast<QLabel*>(r.field)) t << l->text();
    for (auto* b : r.field->findChildren<QCheckBox*>()) t << b->text();
    return t;
}

void SettingsPages::mark(QWidget* row, const char* property, bool on) {
    if (row->property(property).toBool() == on) return;
    row->setProperty(property, on);
    const bool target = row->property("settingsTarget").toBool();
    const bool match = row->property("settingsMatch").toBool();
    const QColor c = target ? COLOR_SETTINGS_TARGET_BG.color : COLOR_SEARCH_MATCH_BG.color;
    row->setStyleSheet(target || match ? QString("QWidget#%1 { background-color: %2; }").arg(row->objectName(), c.name()) : QString());
}

void SettingsPages::clearTarget() {
    if (!target_) return;
    mark(target_, "settingsTarget", false);
    target_ = nullptr;
}

void SettingsPages::applyFilter() {
    clearTarget();
    const QString q = search_->text();
    const bool any = !settingsSearchKey(q).isEmpty();
    int firstVisible = -1;
    for (int i = 0; i < sectionCount(); ++i) {
        const Section& s = sections_[size_t(i)];
        bool hit = !any || settingsTextMatches(q, {sectionTitle(i)});
        for (const Row& r : s.rows) {
            const bool m = any && settingsTextMatches(q, rowTexts(i, r));
            mark(r.widget, "settingsMatch", m);
            hit = hit || m;
        }
        list_->item(i)->setHidden(!hit);
        if (hit && firstVisible < 0) firstVisible = i;
    }
    noMatch_->setVisible(firstVisible < 0);
    if (firstVisible >= 0 && !sectionVisible(current_)) setCurrentSection(firstVisible);
    else if (current_ >= 0) {
        const QSignalBlocker block(list_);
        list_->setCurrentRow(sectionVisible(current_) ? current_ : -1);
    }
    if (const auto rows = matchedRows(); !rows.empty())
        for (QWidget* r : rows)
            if (stack_->currentWidget()->isAncestorOf(r)) {
                page(current_)->ensureWidgetVisible(r);
                break;
            }
}

QWidget* SettingsPages::rowOfKey(const QString& key) const {
    for (const Section& s : sections_)
        for (const Row& r : s.rows)
            if (r.keys.contains(key)) return r.widget;
    return nullptr;
}

bool SettingsPages::showKey(const QString& key) {
    for (int i = 0; i < sectionCount(); ++i)
        for (const Row& r : sections_[size_t(i)].rows) {
            if (!r.keys.contains(key)) continue;
            if (!sectionVisible(i)) search_->clear();
            setCurrentSection(i);
            target_ = r.widget;
            mark(r.widget, "settingsTarget", true);
            page(i)->ensureWidgetVisible(r.widget);
            return true;
        }
    return false;
}

std::vector<QWidget*> SettingsPages::matchedRows() const {
    std::vector<QWidget*> out;
    for (const Section& s : sections_)
        for (const Row& r : s.rows)
            if (r.widget->property("settingsMatch").toBool()) out.push_back(r.widget);
    return out;
}

QScrollArea* SettingsPages::page(int section) const {
    return section >= 0 && section < sectionCount() ? sections_[size_t(section)].scroll : nullptr;
}

}
