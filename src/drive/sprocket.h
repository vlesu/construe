// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "drive/curve.h"
#include "drive/drive_export.h"

#include "base_error/error.h"

namespace construe::drive {

inline constexpr int DRIVE_SPROCKET_MIN_TEETH = 7;
inline constexpr int DRIVE_SPROCKET_MAX_TEETH = 250;
inline constexpr double DRIVE_LAMBDA_MIN = 1.4;
inline constexpr double DRIVE_LAMBDA_MAX = 2.0;

struct Chain {
    double t = 0, d = 0, b3 = 0, h = 0, A = 0;
    int rows = 1;
};

enum class SprocketProfile { Shifted, Plain };

struct SprocketGeometry {
    int z = 0;
    double lambda = 0, dd = 0, De = 0, Di = 0, Lx = 0;
    double r = 0, r1 = 0, r2 = 0, alpha = 0, beta = 0, phi = 0, FG = 0, e = 0, K = 0;
    double b = 0, B = 0, r3 = 0, h3 = 0, r4 = 0, Dc = 0;
};

CONSTRUE_DRIVE_API Result<SprocketGeometry> sprocketGeometry(const Chain& c, int z, SprocketProfile profile);
CONSTRUE_DRIVE_API Result<Loop> sprocketOutline(const Chain& c, int z, SprocketProfile profile, double phase = 0);

struct ToothedChain {
    double t = 0, u = 0, h1 = 0, b = 0, s = 0;
    int type = 1;
};
inline constexpr int DRIVE_TOOTHED_MIN_TEETH = 17;
inline constexpr int DRIVE_TOOTHED_MAX_TEETH = 96;
struct ToothedSprocketGeometry {
    int z = 0, zTheory = 0;
    double K = 1, dd = 0, De = 0, Di = 0, h2 = 0, e = 0, phi = 0, beta = 0, gamma = 0;
    double b3 = 0, b4 = 0, s1 = 0, h3 = 0, r1 = 0, y = 0, ty = 0, T = 0, C = 0;
};
CONSTRUE_DRIVE_API Result<ToothedSprocketGeometry> toothedSprocketGeometry(const ToothedChain& c, int z);
CONSTRUE_DRIVE_API Result<Loop> toothedSprocketOutline(const ToothedChain& c, int z, double phase = 0);

enum class PlateChainUse { Traction, Load, Drive };
struct PlateChain {
    double t = 0, d = 0;
    PlateChainUse use = PlateChainUse::Traction;
    double b3 = 0, h = 0;
};
inline constexpr int DRIVE_PLATE_MAX_TEETH = 60;
struct PlateSprocketGeometry {
    int z = 0, type = 1, valleys = 0;
    double lambda = 0, dd = 0, De = 0, Di = 0, K = 0, Kz = 0, r = 0, e = 0, beta = 0, gamma = 0, r1 = 0, hr = 0, Lx = 0;
    double bf = 0, b = 0, Dc = 0;
};
CONSTRUE_DRIVE_API Result<PlateSprocketGeometry> plateSprocketGeometry(const PlateChain& c, int z, double e = -1, bool doublePitch = false);
CONSTRUE_DRIVE_API Result<Loop> plateSprocketOutline(const PlateChain& c, int z, double e = -1, bool doublePitch = false, double phase = 0);

}
