// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/tolerance_edit_api.h"
#include "base_json/json.h"
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <optional>

namespace construe::app {

class ToleranceEdit : public QLineEdit, public app_widgets::ToleranceEdit {
    Q_OBJECT
public:
    QLineEdit* widget() override { return this; }
    explicit ToleranceEdit(QWidget* parent = nullptr);

    void showList();
    QMenu* list() const { return menu_; }
    QAction* listAction() const { return arrow_; }

protected:
    void keyPressEvent(QKeyEvent* e) override;

private:
    void pick(const QString& field);
    QAction* arrow_;
    QPointer<QMenu> menu_;
};

class ToleranceField : public ToleranceEdit, public app_widgets::ToleranceField {
    Q_OBJECT
public:
    QLineEdit* widget() override { return this; }
    QMetaObject::Connection onToleranceEdited(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onAcceptRequested(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onEnterRejected(QObject* receiver, std::function<void(const QString&)> slot) override;
    explicit ToleranceField(QWidget* parent = nullptr);

    void setTolerance(const Json* tolerance);
    static QString record(const Json& tolerance, bool angular = false);
    std::optional<Json> tolerance() const;
    bool isEmpty() const { return text().trimmed().isEmpty(); }
    bool valid() const { return valid_; }
    QString error() const { return error_; }
    void setRequired(bool on);
    void setSizeAllowed(bool on);
    void setAngular(bool on);
    bool angular() const { return angular_; }
    void setAngleClassAllowed(bool on);
    void setTipKey(const char* key);
    void markError(const QString& text);

signals:
    void toleranceEdited();
    void acceptRequested();
    void enterRejected(const QString& error);

protected:
    void keyPressEvent(QKeyEvent* e) override;

private:
    void check();
    void showError(bool on);
    bool required_ = false;
    bool sizeAllowed_ = true;
    bool angular_ = false;
    bool angleClassAllowed_ = false;
    bool valid_ = true;
    QString error_;
    const char* tipKey_ = nullptr;
};

}
