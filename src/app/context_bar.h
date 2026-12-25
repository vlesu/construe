// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/view_types.h"

#include <QFrame>
#include <QPoint>
#include <QString>

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

class QGraphicsOpacityEffect;

namespace construe::app {

struct ContextSelection {
    enum class Kind { None, Plane, Planes, RefPlane, Sketch, Feature, BodyItems, SketchEntities, SketchConstraint, SketchDimension };
    Kind kind = Kind::None;
    bool planarFace = false;
    bool cylinderFace = false;
    bool baseSet = false;
    std::vector<std::string> constraints;
    bool diametral = false;
    bool weak = false;
};

std::vector<QString> contextCommands(const ContextSelection& s);
enum class FaceShape { Plane, Cylinder, Other };
ContextSelection viewContextSelection(const std::set<PickTarget>& selection, const std::function<FaceShape(const PickTarget&)>& faceShape);
std::optional<std::string> curvesSketch(const std::set<PickTarget>& selection);
QString contextCommandLabel(const QString& command);

class ContextBar : public QFrame {
    Q_OBJECT
public:
    explicit ContextBar(QWidget* parent);
    void showAt(const std::vector<QString>& commands, QPoint at);
    void updateFade(QPoint cursor);
    std::vector<QString> commands() const { return commands_; }

signals:
    void triggered(const QString& command);
    void hovered(const QString& command);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    std::vector<QString> commands_;
    QGraphicsOpacityEffect* opacity_ = nullptr;
};

}
