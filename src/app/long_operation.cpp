// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/long_operation.h"

#include "app_widgets/messages.h"
#include "app_widgets/theme.h"

#include "base_util/thread.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>

namespace construe::app {

namespace {
class AbortDialog : public QDialog {
public:
    using QDialog::QDialog;
    std::function<void()> onAbort;
    void reject() override {
        if (onAbort) onAbort();
    }

protected:
    void closeEvent(QCloseEvent* e) override {
        e->ignore();
        if (onAbort) onAbort();
    }
};
}

namespace {

std::atomic<bool> g_hold{false};
std::atomic<bool> g_release{false};

}

void LongOperation::setHoldForTest(bool hold) {
    g_hold = hold;
    g_release = false;
}

void LongOperation::releaseForTest() { g_release = true; }

bool LongOperation::run(QWidget* parent, const QString& title, const std::function<void(const Cancel*)>& work) {
    auto cancel = std::make_shared<Cancel>();
    auto done = std::make_shared<std::atomic<bool>>(false);
    const bool hold = g_hold.load();
    WorkerThread worker([cancel, done, hold, &work] {
        while (hold && !g_release && !cancel->isRequested()) std::this_thread::sleep_for(std::chrono::milliseconds(LONG_OP_POLL_MS));
        if (!cancel->isRequested()) work(cancel.get());
        *done = true;
    });
    QApplication::setOverrideCursor(Qt::WaitCursor);
    {
        QElapsedTimer t;
        t.start();
        while (!*done && t.elapsed() < LONG_OP_SHOW_DELAY_MS) {
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents, LONG_OP_POLL_MS);
            if (!*done) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    QApplication::restoreOverrideCursor();
    if (!*done) {
        AbortDialog dlg(parent);
        dlg.setObjectName("longOperationDialog");
        dlg.setWindowTitle(text("ui.longOp.window"));
        dlg.setModal(true);
        auto* v = new QVBoxLayout(&dlg);
        auto* label = new QLabel(title);
        label->setObjectName("longOperationText");
        label->setWordWrap(true);
        v->addWidget(label);
        auto* bar = new QProgressBar;
        bar->setObjectName("longOperationProgress");
        bar->setRange(0, 0);
        v->addWidget(bar);
        auto* abort = new QPushButton(text("ui.longOp.abort"));
        abort->setObjectName("longOperationAbort");
        v->addWidget(abort, 0, Qt::AlignRight);
        auto requestAbort = [cancel, abort] {
            cancel->requested = true;
            abort->setEnabled(false);
            abort->setText(text("ui.longOp.aborting"));
        };
        QObject::connect(abort, &QPushButton::clicked, &dlg, requestAbort);
        dlg.onAbort = requestAbort;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &dlg, [&] {
            if (*done) return dlg.accept();
            const int total = cancel->total.load(), n = cancel->done.load();
            if (total > 0) {
                bar->setRange(0, total);
                bar->setValue(std::min(n, total));
            }
        });
        poll.start(LONG_OP_POLL_MS);
        dlg.exec();
        while (!*done) {
            cancel->requested = true;
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents, LONG_OP_POLL_MS);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    worker.join();
    return !cancel->isRequested();
}

}
