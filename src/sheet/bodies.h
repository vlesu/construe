// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/develop.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "sheet/model.h"
#include "sheet/sheet_export.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::sheet {

using BooleanBases = std::function<std::vector<std::string>(const kernel::OpResult&, const std::vector<std::vector<std::string>>&)>;
struct Built {
    kernel::Shape shape;
    std::vector<std::string> bases;
    double volume = 0;
    int piece = -1;
};
CONSTRUE_SHEET_API Result<std::vector<Built>> buildPieces(const kernel::Kernel& k, const Model& m, bool flat, const BooleanBases& boolBases,
                                       const Cancel* cancel = nullptr, std::vector<int>* missedCorners = nullptr,
                                       bool perforation = true);
CONSTRUE_SHEET_API Result<Built> regionPrism(const kernel::Kernel& k, const Region& r, const Transform3& fold, double T,
                                             const std::string& faceA, const std::string& faceB, const BooleanBases& boolBases,
                                             const Cancel* cancel = nullptr);
struct OverlapPlace {
    int a = -1, b = -1;
    kernel::Shape shape;
    double volume = 0;
};
CONSTRUE_SHEET_API std::vector<OverlapPlace> overlapPlaces(const kernel::Kernel& k, const std::vector<Built>& pieces, double minVolume,
                                        const Cancel* cancel = nullptr);
struct PieceClash {
    int piece = -1, other = -1;
    int zone = 0;
};
CONSTRUE_SHEET_API std::optional<PieceClash> pieceClash(const kernel::Kernel& k, const Model& m, const std::vector<Built>& folded, size_t firstNew,
                                                        const std::string& feature, double minVolume, const Cancel* cancel = nullptr);
CONSTRUE_SHEET_API std::string helpfulRelief(const kernel::Kernel& k, const Model& m, bool flat, double before, const BooleanBases& boolBases,
                          const Cancel* cancel = nullptr);
CONSTRUE_SHEET_API Result<FlatPattern> flatPattern(const kernel::Kernel& k, const Model& m, const kernel::Shape& flatBody);

struct ConeZone {
    Point2 apex = Point2::Zero();
    Vec2 e0 = Vec2::UnitY();
    double l0 = 0, l1 = 0, alpha = 0, psi = 0, phi = 0, sgn = 1;
};
CONSTRUE_SHEET_API Result<ConeZone> coneZone(const Piece& b, double thickness, double kFactor);

struct ZoneDevelop {
    kernel::DevelopMap map;
    Plane frame;
    double inner = 0, outer = 0;
};
CONSTRUE_SHEET_API Result<ZoneDevelop> zoneDevelop(const Piece& b, double thickness, double kFactor);

}
