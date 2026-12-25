// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/types.h"

#include <QDialog>

#include <functional>

class QLabel;
class QLineEdit;

namespace construe::app {

class FormulaCurveDialog : public QDialog {
    Q_OBJECT
public:
    explicit FormulaCurveDialog(QWidget* parent);
    void openWith(const Json& formula, std::function<QString(const Json&)> check, std::function<void(const Json&)> accepted);
    Json formula() const;

    QLineEdit* paramField() const { return param_; }
    QLineEdit* fromField() const { return from_; }
    QLineEdit* toField() const { return to_; }
    QLineEdit* xField() const { return x_; }
    QLineEdit* yField() const { return y_; }
    QLineEdit* toleranceField() const { return tol_; }
    QLabel* messageLabel() const { return message_; }

private:
    void accept() override;
    QLineEdit *param_, *from_, *to_, *x_, *y_, *tol_;
    QLabel* message_;
    std::function<QString(const Json&)> check_;
    std::function<void(const Json&)> accepted_;
};

}
