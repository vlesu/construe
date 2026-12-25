// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/windows.h"

#include "app_widgets/messages.h"

#include <QDialog>
#include <QDir>
#include <QHeaderView>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace construe::app_service {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

class RecoveryListImpl final : public QObject, public RecoveryListWindow {
public:
    explicit RecoveryListImpl(QWidget* parent) : dlg_(new QDialog(parent)) {
        setParent(dlg_);
        dlg_->setObjectName("recoveryList");
        dlg_->setAttribute(Qt::WA_DeleteOnClose);
        dlg_->setWindowTitle(app::text("ui.recovery.title"));
        auto* lay = new QVBoxLayout(dlg_);
        table_ = new QTableWidget(0, 5, dlg_);
        table_->setObjectName("recoveryTable");
        table_->setHorizontalHeaderLabels(
            {app::text("ui.recovery.colFile"), app::text("ui.recovery.colTime"), app::text("ui.recovery.colSize"), {}, {}});
        table_->verticalHeader()->hide();
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->setSelectionMode(QAbstractItemView::NoSelection);
        lay->addWidget(table_);
        auto* all = new QPushButton(app::text("ui.recovery.deleteAll"), dlg_);
        all->setObjectName("recoveryDeleteAll");
        QObject::connect(all, &QPushButton::clicked, this, [this] {
            if (removeAll_) removeAll_();
            dlg_->close();
        });
        lay->addWidget(all, 0, Qt::AlignRight);
    }

    QWidget* widget() const override { return dlg_; }

    void addEntry(const RecoveryEntry& e) override {
        const int r = table_->rowCount();
        table_->insertRow(r);
        auto* doc = new QTableWidgetItem(q(e.document));
        if (!e.path.empty()) doc->setToolTip(QDir::toNativeSeparators(q(e.path)));
        table_->setItem(r, 0, doc);
        table_->setItem(r, 1, new QTableWidgetItem(e.old ? q(e.time) + " " + app::text("ui.recovery.old") : q(e.time)));
        const long long kb = (e.size + 1023) / 1024;
        table_->setItem(r, 2, new QTableWidgetItem(app::text("ui.recovery.sizeKb", {{"size", QString::number(kb)}})));
        auto* restore = new QPushButton(app::text("ui.main.restore"), table_);
        restore->setObjectName(QString("recoveryRestore_%1").arg(r));
        auto* remove = new QPushButton(app::text("ui.common.delete"), table_);
        remove->setObjectName(QString("recoveryDelete_%1").arg(r));
        const long long pid = e.pid;
        const int window = e.window;
        QObject::connect(restore, &QPushButton::clicked, this, [this, restore, pid, window] {
            drop(restore);
            if (restore_) restore_(pid, window);
        });
        QObject::connect(remove, &QPushButton::clicked, this, [this, remove, pid, window] {
            if (remove_) remove_(pid, window);
            drop(remove);
        });
        table_->setCellWidget(r, 3, restore);
        table_->setCellWidget(r, 4, remove);
        table_->resizeColumnsToContents();
        dlg_->resize(table_->horizontalHeader()->length() + 40, std::min(480, 80 + 32 * table_->rowCount()));
    }
    void setRestore(std::function<void(long long, int)> f) override { restore_ = std::move(f); }
    void setRemove(std::function<void(long long, int)> f) override { remove_ = std::move(f); }
    void setRemoveAll(std::function<void()> f) override { removeAll_ = std::move(f); }

private:
    void drop(QWidget* button) {
        for (int r = 0; r < table_->rowCount(); ++r)
            if (table_->cellWidget(r, 3) == button || table_->cellWidget(r, 4) == button) {
                table_->removeRow(r);
                break;
            }
        if (table_->rowCount() == 0) dlg_->close();
    }

    QDialog* dlg_;
    QTableWidget* table_ = nullptr;
    std::function<void(long long, int)> restore_, remove_;
    std::function<void()> removeAll_;
};

}

RecoveryEntry::RecoveryEntry() = default;
RecoveryEntry::~RecoveryEntry() = default;
RecoveryListWindow::~RecoveryListWindow() = default;

RecoveryListWindow* createRecoveryListWindow(QWidget* parent) { return new RecoveryListImpl(parent); }

}
