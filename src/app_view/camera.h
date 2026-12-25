// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"

#include <QMatrix4x4>
#include <QPointF>
#include <QQuaternion>
#include <QSize>
#include <QVector3D>

namespace construe::app {

enum class StandardView { Front, Back, Left, Right, Top, Bottom, Iso };

struct CONSTRUE_APP_VIEW_API Camera {
    QVector3D direction{0, 0, -1};
    QVector3D up{0, 1, 0};
    QVector3D center{0, 0, 0};
    double scale = 200;
    QSize viewport{800, 600};
    double depthRange = 10000;
    bool perspective = false;

    double eyeDistance() const;
    QVector3D eye() const { return center - direction * float(perspective ? eyeDistance() : depthRange * 0.5); }

    QVector3D right() const { return QVector3D::crossProduct(direction, up).normalized(); }
    double mmPerPx() const { return scale / std::max(1, viewport.height()); }

    QMatrix4x4 view() const;
    QMatrix4x4 projection() const;
    QMatrix4x4 viewProjection() const { return projection() * view(); }

    QPointF project(const QVector3D& p, double* depth = nullptr) const;
    QVector3D unproject(const QPointF& s, double depth) const;
    QVector3D unprojectOnCenterPlane(const QPointF& s) const;
    void ray(const QPointF& s, QVector3D& origin, QVector3D& dir) const;

    void setStandard(StandardView v);
    void setNormalTo(const QVector3D& normal, const QVector3D& planeY);
    void fit(const QVector3D& bboxMin, const QVector3D& bboxMax);
    void frameOn(const QVector3D& bboxMin, const QVector3D& bboxMax, double fraction);

    static Camera rotated(const Camera& c0, const QPointF& d, const QVector3D& pivot);
    void rotateScreen(double degX, double degY, double degRoll, const QVector3D& pivot);
    void panPixels(const QPointF& d, const QVector3D* at = nullptr);
    void zoomAt(const QPointF& s, double factor);
};

CONSTRUE_APP_VIEW_API double easeInOutCubic(double t);
CONSTRUE_APP_VIEW_API Camera interpolateCamera(const Camera& a, const Camera& b, double t);

}
