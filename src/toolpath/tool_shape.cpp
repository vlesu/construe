// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "toolpath/tool_shape.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace construe::toolpath {

namespace {

constexpr double INF = std::numeric_limits<double>::infinity();

double halfAngleTan(double includedDeg) { return std::tan(includedDeg / 2 * PI / 180); }

}

double cutterHeightAt(const ToolShape& t, double r) {
    const double R = t.diameter / 2;
    r = std::abs(r);
    if (r > R + 1e-12) return INF;
    r = std::min(r, R);
    switch (t.cutter) {
        case Cutter::Flat:
            return 0;
        case Cutter::Ball:
            return R - std::sqrt(std::max(0.0, R * R - r * r));
        case Cutter::BullNose: {
            const double c = std::clamp(t.cornerRadius, 0.0, R);
            const double flat = R - c;
            if (r <= flat) return 0;
            const double u = r - flat;
            return c - std::sqrt(std::max(0.0, c * c - u * u));
        }
        case Cutter::Chamfer: {
            const double r0 = t.tipDiameter / 2;
            if (r <= r0) return 0;
            const double tg = halfAngleTan(t.angle > 0 ? t.angle : 90);
            return tg > 0 ? (r - r0) / tg : 0;
        }
        case Cutter::Drill: {
            const double tg = halfAngleTan(t.angle > 0 ? t.angle : 118);
            return tg > 0 ? r / tg : 0;
        }
    }
    return 0;
}

double bodyRadiusAt(const ToolShape& t, double h) {
    if (h < 0) return 0;
    const double R = t.diameter / 2;
    if (h <= t.fluteLength) {
        if (t.cutter == Cutter::Chamfer || t.cutter == Cutter::Drill || t.cutter == Cutter::Ball || t.cutter == Cutter::BullNose) {
            double lo = 0, hi = R;
            if (cutterHeightAt(t, R) <= h) return R;
            for (int i = 0; i < 60; ++i) {
                const double mid = (lo + hi) / 2;
                (cutterHeightAt(t, mid) <= h ? lo : hi) = mid;
            }
            return lo;
        }
        return R;
    }
    if (h <= t.stickout) return (t.shankDiameter > 0 ? t.shankDiameter : t.diameter) / 2;
    double z = t.stickout;
    for (const auto& s : t.holder) {
        if (h <= z + s.length) {
            const double f = s.length > 0 ? (h - z) / s.length : 0;
            return (s.bottom + (s.top - s.bottom) * f) / 2;
        }
        z += s.length;
    }
    return 0;
}

double totalLength(const ToolShape& t) {
    double z = std::max(t.stickout, t.fluteLength);
    for (const auto& s : t.holder) z += s.length;
    return z;
}

}
