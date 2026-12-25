// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace construe::api {
class Session;
}

namespace construe::app {

class SpringWizard final : public QWidget {
    Q_OBJECT
public:
    SpringWizard(api::Session& session, QWidget* parent = nullptr);
    Json requirement() const;
    const Json& variants() const { return variants_; }

signals:
    void inserted(const Json& result);
    void failed(const QString& text);

private:
    void select();
    void insert();

    api::Session& s_;
    QComboBox* kind_ = nullptr;
    QLineEdit *F1_ = nullptr, *F2_ = nullptr, *stroke_ = nullptr, *maxOuter_ = nullptr, *minInner_ = nullptr, *maxFree_ = nullptr,
              *cycles_ = nullptr, *length_ = nullptr;
    QPushButton *select_ = nullptr, *insert_ = nullptr;
    QTableWidget* table_ = nullptr;
    QLabel* reason_ = nullptr;
    Json variants_ = Json::array();
};

}
