// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/app_assembly_export.h"
#include "app_features/command_panel.h"
#include "regen/assembly_model.h"

#include <QMetaObject>
#include <QObject>
#include <QImage>
#include <QString>
#include <QVector3D>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

class QWidget;

namespace construe::app {
class PanelModel;
}

namespace construe::app_assembly {

using MotionPlacements = std::map<std::string, regen::Motion3>;

class CONSTRUE_APP_ASSEMBLY_API MotionStudyPanel {
public:
    virtual ~MotionStudyPanel();
    virtual app::CommandPanel* commandPanel() = 0;
    virtual QWidget* timeline() = 0;
    virtual void start(const std::string& id) = 0;
    virtual const std::string& study() const = 0;
    virtual bool pickTracePoint(const std::string& ref) = 0;
    virtual int currentFrame() const = 0;
    virtual QMetaObject::Connection onShowFrame(QObject* receiver, std::function<void(const MotionPlacements&)> slot) = 0;
    using FrameRenderer = std::function<QImage(const MotionPlacements&, const std::vector<double>& camera, int width, int height)>;
    virtual void setFrameRenderer(FrameRenderer f) = 0;
    virtual QMetaObject::Connection onClosed(QObject* receiver, std::function<void()> slot) = 0;
};

struct MotionGlyphs {
    std::vector<std::vector<QVector3D>> springs, forces;
};

CONSTRUE_APP_ASSEMBLY_API MotionStudyPanel* createMotionStudyPanel(app::PanelModel& model, QWidget* parent = nullptr);
CONSTRUE_APP_ASSEMBLY_API std::set<std::string> motionCollidingParts(const MotionStudyPanel& p);

CONSTRUE_APP_ASSEMBLY_API MotionGlyphs motionGlyphs(const MotionStudyPanel& p);
CONSTRUE_APP_ASSEMBLY_API bool motionAddDynamicsRow(MotionStudyPanel& p, const std::string& page, const std::string& mate);

}
