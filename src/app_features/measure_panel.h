// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/measure_panel_api.h"
#include "base_geom/math.h"
#include "app_widgets/pick_target.h"
#include "doc/types.h"
#include "base_json/json.h"

#include <QFrame>
#include <QStringList>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

class QLabel;
class QToolButton;

namespace construe::app {

inline constexpr int MEASURE_DIGITS = 3;
inline constexpr int MEASURE_PANEL_MARGIN_PX = 8;
inline constexpr int MEASURE_ARROW_HEAD_PX = 10;
inline constexpr int MEASURE_ARROW_WIDTH_PX = 2;

class PanelModel;
class View;

class MeasurePanel : public QFrame {
    Q_OBJECT
public:
    MeasurePanel(PanelModel& model, View* view);
    void open();
    void refresh();
    QLabel* resultLabel() const { return text_; }
    std::optional<std::array<Point3, 2>> arrowSpan() const;

protected:
    void hideEvent(QHideEvent*) override;

private:
    PanelModel& model_;
    View* view_;
    QLabel* text_;
    QToolButton* close_;
    QWidget* arrow_;
    std::optional<std::array<Point3, 2>> span_;
};

class SheetMeasurePanel : public QFrame {
    Q_OBJECT
public:
    SheetMeasurePanel(PanelModel& model, QWidget* view);
    void showFor(const std::string& sheetId, const std::string& viewId, const std::vector<doc::DimensionRef>& refs);
    QLabel* resultLabel() const { return text_; }
    QToolButton* closeButton() const { return close_; }

private:
    PanelModel& model_;
    QLabel* text_;
    QToolButton* close_;
};

}
