// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "gear/gear.h"

#include <algorithm>
#include <cmath>

namespace construe::gear {

namespace {

constexpr double PI_ = 3.14159265358979323846;
constexpr double HA = 1.0;
constexpr double CS = 0.2;

Error bad(const char* name) { return Error("GEAR_BAD_VALUE").with("name", std::string(name)); }

}

Result<BevelGeometry> bevelGeometry(const BevelParams& p) {
    if (!(p.me > 0) || !std::isfinite(p.me)) return bad("module");
    if (p.z1 < 5) return bad("teeth");
    if (p.z2 < 5) return bad("mate");
    if (!(p.sigma > 0 && p.sigma < PI_)) return bad("shaftAngle");
    if (!(std::abs(p.xe) <= GEAR_MAX_SHIFT)) return bad("shift");
    BevelGeometry g;
    g.u = double(p.z2) / p.z1;
    g.delta = std::atan2(std::sin(p.sigma), g.u + std::cos(p.sigma));
    g.deltaMate = p.sigma - g.delta;
    g.de = p.me * p.z1;
    g.Re = g.de / (2 * std::sin(g.delta));
    g.hae = (HA + p.xe) * p.me;
    g.hfe = (HA + CS - p.xe) * p.me;
    g.dae = g.de + 2 * g.hae * std::cos(g.delta);
    g.dfe = g.de - 2 * g.hfe * std::cos(g.delta);
    const double bmax = std::min(0.3 * g.Re, 10 * p.me);
    g.b = p.b > 0 ? p.b : bmax;
    if (g.b > bmax * (1 + 1e-12)) return bad("width");
    return g;
}

bool standardDiameterFactor(double q) {
    for (double s : {8.0, 10.0, 12.5, 16.0, 20.0, 25.0, 7.1, 9.0, 11.2, 14.0, 18.0, 22.4})
        if (std::abs(q - s) < 1e-9) return true;
    return false;
}

Result<WormGeometry> wormGeometry(const WormParams& p) {
    if (!(p.m > 0) || !std::isfinite(p.m)) return bad("module");
    if (!standardDiameterFactor(p.q)) return bad("diameterFactor");
    if (p.z1 != 1 && p.z1 != 2 && p.z1 != 4) return bad("starts");
    if (p.z2 != 0 && p.z2 < 20) return bad("teeth");
    if (!(std::abs(p.x) <= 1)) return bad("shift");
    WormGeometry g;
    g.d1 = p.q * p.m;
    g.da1 = g.d1 + 2 * HA * p.m;
    g.df1 = g.d1 - 2 * (HA + CS) * p.m;
    g.gamma = std::atan2(double(p.z1), p.q);
    g.px = PI_ * p.m;
    g.pz = p.z1 * g.px;
    g.dw1 = (p.q + 2 * p.x) * p.m;
    if (p.z2 > 0) {
        g.d2 = p.z2 * p.m;
        g.da2 = (p.z2 + 2 * HA + 2 * p.x) * p.m;
        g.df2 = (p.z2 - 2 * HA - 2 * CS + 2 * p.x) * p.m;
        g.aw = 0.5 * (p.q + p.z2 + 2 * p.x) * p.m;
        g.u = double(p.z2) / p.z1;
    }
    return g;
}

}
