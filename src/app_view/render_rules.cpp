// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/render_rules.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::app {

StyleLayout styleLayout(DisplayStyle s) {
    StyleLayout l;
    switch (s) {
    case DisplayStyle::ShadedEdges: break;
    case DisplayStyle::Shaded: l.visibleEdges = false; break;
    case DisplayStyle::HiddenRemoved: l.shadedFaces = false; break;
    case DisplayStyle::HiddenDashed: l.shadedFaces = false, l.hiddenEdges = true, l.hiddenDashed = true; break;
    case DisplayStyle::Wireframe: l.drawFaces = false, l.shadedFaces = false, l.hiddenEdges = true, l.edgesOverFacesInId = true; break;
    case DisplayStyle::Textured: l.textures = true; break;
    }
    return l;
}

double draftAngleDeg(const QVector3D& n, const QVector3D& pull) {
    return std::asin(std::clamp(double(QVector3D::dotProduct(n.normalized(), pull.normalized())), -1.0, 1.0)) * 180.0 / std::numbers::pi;
}

QColor draftColor(const QVector3D& n, const QVector3D& pull, double thresholdDeg) {
    const double a = draftAngleDeg(n, pull);
    return a >= thresholdDeg ? ANALYSIS_POSITIVE : a <= -thresholdDeg ? ANALYSIS_NEGATIVE : ANALYSIS_NEUTRAL;
}

double dominantCurvature(double k1, double k2) { return std::abs(k1) >= std::abs(k2) ? k1 : k2; }

QColor curvatureColor(double k, double refR) {
    const double t = std::clamp(k * refR, -1.0, 1.0);
    const QColor& to = t >= 0 ? ANALYSIS_CONVEX : ANALYSIS_CONCAVE;
    const double u = std::abs(t);
    auto mix = [&](int a, int b) { return int(std::lround(a + (b - a) * u)); };
    return QColor(mix(ANALYSIS_FLAT.red(), to.red()), mix(ANALYSIS_FLAT.green(), to.green()), mix(ANALYSIS_FLAT.blue(), to.blue()));
}

bool zebraLight(const QVector3D& d, const QVector3D& n, int stripes) {
    const QVector3D nn = n.normalized();
    const QVector3D r = d - 2.0f * QVector3D::dotProduct(d, nn) * nn;
    const double s = stripes * (std::asin(std::clamp(double(r.y()), -1.0, 1.0)) / std::numbers::pi + 0.5);
    return s - std::floor(s) < 0.5;
}

}
