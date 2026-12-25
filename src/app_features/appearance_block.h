// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_appearance/appearance.h"
#include "base_error/error.h"

#include <QWidget>

#include <optional>
#include <vector>

class QComboBox;
class QLabel;
class QToolButton;

namespace construe::app {

class PanelModel;

class AppearanceBlock : public QWidget {
    Q_OBJECT
public:
    AppearanceBlock(PanelModel& model, const char* objectPrefix, QWidget* parent = nullptr);
    void setTarget(const api_appearance::AppearanceTarget& t);
    const api_appearance::AppearanceTarget& target() const { return target_; }
    void refresh();
    void openEditor();
    void replaceWith(const QString& choice);
    bool testMode = false;
    Result<std::string> loadImage(const QString& path, const std::string& role, const std::string& source, const std::string& license);

signals:
    void commandFailed(const Error& e);

private:
    void apply(const Json& appearance);
    void choose(int index);
    void replaceAll();

    PanelModel& model_;
    api_appearance::AppearanceTarget target_;
    QComboBox* list_ = nullptr;
    QLabel* source_ = nullptr;
    QLabel* warning_ = nullptr;
    QToolButton* replace_ = nullptr;
    std::vector<Json> palette_;
    std::optional<Json> current_;
    bool loading_ = false;
};

}
