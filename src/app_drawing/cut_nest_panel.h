// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "app_drawing/sheet_object_tool.h"

#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QWidget>

#include <functional>
#include <string>
#include <vector>

class QFormLayout;

namespace construe::app {

class CutNestPanel : public QWidget {
    Q_OBJECT
public:
    CutNestPanel(SheetHost host, std::function<void(const std::string&)> nested, QWidget* parent = nullptr);
    void refresh();
    void run();

private:
    SheetHost h_;
    std::function<void(const std::string&)> nested_;
    QLineEdit *width_ = nullptr, *height_ = nullptr, *gap_ = nullptr, *margin_ = nullptr;
    QWidget* parts_ = nullptr;
    QFormLayout* partsLayout_ = nullptr;
    QLabel* result_ = nullptr;
    struct Row {
        std::string file, element;
        size_t views = 0;
        QSpinBox* count = nullptr;
        bool edited = false;
    };
    std::vector<Row> rows_;
    std::string drawing_;
    std::string sheet_;
};

}
