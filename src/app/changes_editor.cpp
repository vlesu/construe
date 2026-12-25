// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/changes_editor.h"

#include "app_widgets/messages.h"
#include "doc/sheet_objects.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cstdlib>

namespace construe::app {

namespace {

struct Column {
    std::string doc::DocumentChange::*field;
    const char* key;
    const char* header;
};
const std::array<Column, 13>& columns() {
    static const std::array<Column, 13> c = {{
        {&doc::DocumentChange::number, "number", "ui.drawing.changeNumber"},
        {&doc::DocumentChange::sheet, "sheet", "ui.drawing.changeSheet"},
        {&doc::DocumentChange::document, "document", "ui.drawing.changeDocument"},
        {&doc::DocumentChange::date, "date", "ui.drawing.changeDate"},
        {&doc::DocumentChange::zone, "zone", "ui.drawing.changeZone"},
        {&doc::DocumentChange::changed, "changed", "ui.drawing.changeChanged"},
        {&doc::DocumentChange::replaced, "replaced", "ui.drawing.changeReplaced"},
        {&doc::DocumentChange::added, "added", "ui.drawing.changeAdded"},
        {&doc::DocumentChange::cancelled, "cancelled", "ui.drawing.changeCancelled"},
        {&doc::DocumentChange::total, "total", "ui.drawing.changeTotal"},
        {&doc::DocumentChange::incoming, "incoming", "ui.drawing.changeIncoming"},
        {&doc::DocumentChange::description, "description", "ui.drawing.changeDescription"},
        {&doc::DocumentChange::approver, "approver", "ui.drawing.changeApprover"},
    }};
    return c;
}

}

ChangesEditor::ChangesEditor(const QString& prefix, QWidget* parent) : QWidget(parent) {
    setObjectName(prefix + "ChangesBox");
    auto* cl = new QVBoxLayout(this);
    cl->setContentsMargins(0, 4, 0, 0);
    cl->addWidget(new QLabel(txt("ui.drawing.changes")));
    table_ = new QTableWidget(0, int(columns().size()));
    table_->setObjectName(prefix + "Changes");
    QStringList headers;
    for (const auto& c : columns()) headers << txt(c.header);
    table_->setHorizontalHeaderLabels(headers);
    table_->verticalHeader()->hide();
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->setMinimumHeight(90);
    cl->addWidget(table_);
    auto* row = new QHBoxLayout;
    auto* add = new QPushButton(txt("ui.drawing.changeAdd"));
    add->setObjectName(prefix + "ChangeAdd");
    auto* del = new QPushButton(txt("ui.drawing.changeRemove"));
    del->setObjectName(prefix + "ChangeRemove");
    row->addWidget(add);
    row->addWidget(del);
    row->addStretch(1);
    cl->addLayout(row);
    connect(add, &QPushButton::clicked, this, [this] {
        auto cs = changes_;
        int next = 1;
        if (!cs.empty()) next = std::atoi(cs.back().number.c_str()) + 1;
        doc::DocumentChange c;
        c.number = std::to_string(std::max(1, next));
        cs.push_back(c);
        emit edited(value(cs));
    });
    connect(del, &QPushButton::clicked, this, [this] {
        const int r = table_->currentRow();
        if (r < 0 || size_t(r) >= changes_.size()) return;
        auto cs = changes_;
        cs.erase(cs.begin() + r);
        emit edited(value(cs));
    });
    connect(table_, &QTableWidget::cellChanged, this, [this](int, int) { emit edited(value(fromTable())); });
}

void ChangesEditor::setChanges(const std::vector<doc::DocumentChange>& changes) {
    QWidget* fw = QApplication::focusWidget();
    if (fw && fw != table_ && table_->isAncestorOf(fw) && changes == changes_) return;
    changes_ = changes;
    const QSignalBlocker b(table_);
    table_->setRowCount(int(changes.size()));
    for (size_t i = 0; i < changes.size(); ++i)
        for (size_t c = 0; c < columns().size(); ++c) {
            auto* it = table_->item(int(i), int(c));
            if (!it) table_->setItem(int(i), int(c), it = new QTableWidgetItem);
            it->setText(QString::fromStdString(changes[i].*(columns()[c].field)));
        }
}

std::vector<doc::DocumentChange> ChangesEditor::fromTable() const {
    std::vector<doc::DocumentChange> out;
    for (int r = 0; r < table_->rowCount(); ++r) {
        doc::DocumentChange c;
        for (size_t k = 0; k < columns().size(); ++k) {
            const auto* it = table_->item(r, int(k));
            c.*(columns()[k].field) = it ? it->text().trimmed().toStdString() : std::string();
        }
        out.push_back(c);
    }
    return out;
}

Json ChangesEditor::record(const doc::DocumentChange& c) {
    Json j = Json::object();
    for (const auto& col : columns())
        if (!(c.*(col.field)).empty() || std::string(col.key) == "number") j[col.key] = c.*(col.field);
    return j;
}

Json ChangesEditor::value(const std::vector<doc::DocumentChange>& changes) {
    if (changes.empty()) return Json(nullptr);
    Json list = Json::array();
    for (const auto& c : changes) list.push_back(record(c));
    return list;
}

}
