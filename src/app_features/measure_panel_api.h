// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_widgets/pick_target.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "base_json/json.h"

#include <QMetaObject>
#include <QObject>
#include <QString>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class QDialog;
class QLabel;
class QToolButton;
class QTreeWidget;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class CommandPanel;
class DeleteSource;
class Session;
class View;
class ViewportTool;
CONSTRUE_APP_FEATURES_API QString measureItemText(const std::string& kind, double value);

CONSTRUE_APP_FEATURES_API std::optional<std::string> measureRefOf(const PickTarget& t, bool assembly);

struct MeasureView {
    QStringList lines;
    std::optional<std::array<Point3, 2>> span;
};

CONSTRUE_APP_FEATURES_API MeasureView measureSelection(const api::Session& s, const std::vector<PickTarget>& selection, bool assembly);

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API MeasurePanel {
public:
    virtual ~MeasurePanel();
    virtual QWidget* widget() = 0;
    virtual void refresh() = 0;
};

CONSTRUE_APP_FEATURES_API MeasurePanel* createMeasurePanel(app::PanelModel& model, app::View* view);

CONSTRUE_APP_FEATURES_API std::optional<std::array<Point3, 2>> measurePanelArrowSpan(const MeasurePanel& p);

class CONSTRUE_APP_FEATURES_API SheetMeasurePanel {
public:
    virtual ~SheetMeasurePanel();
    virtual QWidget* widget() = 0;
    virtual void showFor(const std::string& sheetId, const std::string& viewId, const std::vector<doc::DimensionRef>& refs) = 0;
    virtual QToolButton* closeButton() const = 0;
};

CONSTRUE_APP_FEATURES_API SheetMeasurePanel* createSheetMeasurePanel(app::PanelModel& model, QWidget* view);

}
