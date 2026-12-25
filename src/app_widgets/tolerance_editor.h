// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/tolerance_editor_api.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/tolerance_edit.h"
#include "base_json/json.h"
#include <QLabel>
#include <QPushButton>
#include <QWidget>
#include <optional>

namespace construe::app {

class ToleranceEditor : public QWidget, public app_widgets::ToleranceEditor {
    Q_OBJECT
public:
    QWidget* widget() override { return this; }
    QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) override;
    explicit ToleranceEditor(QWidget* parent = nullptr);
    void load(const Json& fit, bool sizeAllowed, std::optional<double> nominal, const QString& label, bool angular = false);
    void setNominal(std::optional<double> nominal, const QString& label);
    void setAngleLength(std::optional<double> length) {
        angleLength_ = length;
        updatePreview();
    }
    void suggestField(bool hole);
    std::optional<Json> tolerance(QString* error) const;
    ToleranceField* field() const { return field_; }

signals:
    void changed();

private:
    void updatePreview();
    ToleranceField* field_;
    QLabel* preview_;
    std::optional<double> nominal_;
    std::optional<double> angleLength_;
    QString label_;
    bool fieldTouched_ = false;
};

class ToleranceBox : public PopupBox, public app_widgets::ToleranceBox {
    Q_OBJECT
public:
    QFrame* widget() override { return this; }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void(const Json&)> slot) override;
    QMetaObject::Connection onRemoved(QObject* receiver, std::function<void()> slot) override;
    explicit ToleranceBox(QWidget* parent);
    void open(const QPoint& at, const Json& fit, bool exists, bool sizeAllowed, std::optional<double> nominal, const QString& label,
              bool angular = false);
    ToleranceEditor* editor() const { return editor_; }

signals:
    void accepted(const Json& tolerance);
    void removed();

protected:
    void acceptBox() override { accept(); }
    void cancelBox() override { hide(); }

private:
    void accept();
    ToleranceEditor* editor_;
    QPushButton *ok_, *remove_, *cancel_;
    QLabel* error_;
};

}
