// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include "app_widgets/choice_box.h"
#include <QString>
#include <QWidget>

namespace construe::app {

class ImportPanel : public QWidget {
    Q_OBJECT
public:
    explicit ImportPanel(QWidget* parent = nullptr);
    void reset(const QString& file, bool mesh, double healTolerance, double roundTolerance);
    bool recognize() const { return how_->current() == "recognize"; }
    double healTolerance() const { return heal_->currentData().toString().toDouble(); }
    double roundTolerance() const { return round_->currentData().toString().toDouble(); }

signals:
    void accepted();
    void cancelled();

private:
    void update();
    static void select(QComboBox* c, double mm);

    QLabel* file_ = nullptr;
    ChoiceBox* how_ = nullptr;
    QComboBox* heal_ = nullptr;
    QComboBox* round_ = nullptr;
    QLabel* healLabel_ = nullptr;
    bool mesh_ = false;
};

}
