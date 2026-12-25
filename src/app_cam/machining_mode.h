// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_cam/app_cam_export.h"
#include "api_cam/cam_types.h"
#include "app_view/view_types.h"
#include "base_error/error.h"

#include <QObject>
#include <QString>

#include <memory>
#include <optional>
#include <string>
#include <vector>

class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {
class View;
}

namespace construe::app_cam {

class CONSTRUE_APP_CAM_API MachiningMode : public QObject {
    Q_OBJECT
public:
    MachiningMode(api::Session& s, app::View& view, QWidget* parent);
    ~MachiningMode() override;

    QWidget* ribbonTab() const;
    QWidget* panel() const;

    void sync();
    bool active() const;
    const std::string& machining() const;

    std::vector<app::DrawBody> bodies();

    void check();
    void suggest();
    void calculate();
    void simulate(int segments = 0);
    void play();
    void pause();
    void stepForward();
    void setSpeed(int segmentsPerTick);
    Status exportPrograms(const std::string& post);
    Status exportSheet();

    const api_cam::CamCheck& lastCheck() const;
    const api_cam::CamPaths& lastPaths() const;
    const std::optional<api_cam::CamSimulation>& lastSimulation() const;
    bool playing() const;

signals:
    void sceneChanged();

private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

CONSTRUE_APP_CAM_API QString remarkText(const api_cam::CamRemark& r);

}
