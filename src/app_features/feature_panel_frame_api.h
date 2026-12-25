// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "api_assembly/assembly_state.h"
#include "app_features/feature_panel_api.h"

#include <QMetaObject>
#include <QObject>
#include <QString>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class QDialog;
class QTreeWidget;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::sketch3d {
struct Curve;
struct Solution;
}

namespace construe::app {

class PanelModel;
class CommandPanel;
class DeleteSource;
class ViewportTool;
struct Curve;
struct Solution;

struct FramePanelGroup {
    std::string id;
    Json profile;
    std::vector<std::string> segments;
    std::string anchor;
    std::string angle = "0", offsetX = "0", offsetY = "0", gap = "0";
    std::string bendRadius, bendGrip = "0";
    bool mirror = false;
    std::string corner = "miter";
    Json members = Json::object();
};

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API FramePanel : public FeaturePanel {
public:
    virtual ~FramePanel();
    virtual std::vector<std::string> skeletonSketches() const = 0;
    virtual const std::vector<app::FramePanelGroup>& groups() const = 0;
    virtual Json plates() const = 0;
    virtual const std::string& currentSheet() const = 0;
};

CONSTRUE_APP_FEATURES_API FramePanel* createFramePanel(app::PanelModel& model, QWidget* parent = nullptr);

}
