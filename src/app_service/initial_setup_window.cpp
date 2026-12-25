// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/initial_setup_window.h"

#include "app_service/basic_settings_fields.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_message_api.h"
#include "app_service/settings_pages.h"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QVBoxLayout>

namespace construe::app {

InitialSetupWindow::InitialSetupWindow(app_widgets::AppSettings& settings, QWidget* parent) : QWidget(parent, Qt::Dialog) {
    setObjectName("initialSetupWindow");
    setWindowTitle(txt("ui.initialSetup.title"));
    setWindowModality(Qt::NonModal);
    auto* v = new QVBoxLayout(this);
    auto* intro = new QLabel(txt("ui.initialSetup.intro"));
    intro->setObjectName("initialSetupIntro");
    intro->setWordWrap(true);
    v->addWidget(intro);
    fields_ = new BasicSettingsFields(settings, "first", this);
    form_ = new QFormLayout;
    for (const auto& f : fields_->fields()) {
        rows_[f.id] = form_->rowCount();
        form_->addRow(f.label, f.widget);
    }
    v->addLayout(form_);
    message_ = new QLabel;
    message_->setObjectName("firstMessage");
    message_->setWordWrap(true);
    v->addWidget(message_);
    auto* later = new QLabel(settingMessage("ui.initialSetup.later"));
    enableSettingLinks(later);
    later->setObjectName("initialSetupLater");
    later->setWordWrap(true);
    v->addWidget(later);
    auto* bottom = new QHBoxLayout;
    auto* done = new QPushButton(txt("ui.initialSetup.done"));
    done->setObjectName("initialSetupDone");
    done->setDefault(true);
    done->setAutoDefault(true);
    bottom->addStretch(1);
    bottom->addWidget(done);
    v->addLayout(bottom);
    connect(done, &QPushButton::clicked, this, &QWidget::close);
    connect(fields_, &BasicSettingsFields::visibilityChanged, this, [this] { showRows(); });
    connect(fields_, &BasicSettingsFields::message, this, [this](const QString& m) { message_->setText(m); });
    showRows();
}

void InitialSetupWindow::showRows() {
    for (const auto& [id, row] : rows_) form_->setRowVisible(row, fields_->fieldVisible(id));
}

void InitialSetupWindow::closeEvent(QCloseEvent* e) {
    QWidget::closeEvent(e);
    if (e->isAccepted()) emit closed();
}

void InitialSetupWindow::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape) {
        close();
        return;
    }
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        close();
        return;
    }
    QWidget::keyPressEvent(e);
}

}
