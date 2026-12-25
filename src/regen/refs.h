// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "kernel/kernel_fwd.h"
#include "regen/names.h"
#include "regen/part_model.h"
#include "regen/regen_export.h"
#include "sketch/sketch.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

inline constexpr double NAMING_SPLIT_TOL = 1e-6;

enum class SplitPolicy { None, Coplanar, SameSurface, All };

struct CONSTRUE_REGEN_API RefResolution {
    naming::RefFate fate = naming::RefFate::Lost;
    naming::ResolveResult rr;
    std::vector<naming::EntityRef> entities;
    std::vector<Message> warnings;
    Error error(const std::string& name) const;
};

CONSTRUE_REGEN_API RefResolution resolveRef(const kernel::Kernel& k, const PartState& state, const std::string& name, naming::EntityKind kind,
                         SplitPolicy policy);

CONSTRUE_REGEN_API naming::ResolveResult resolveName(const kernel::Kernel& k, const PartState& state, const std::string& name, naming::EntityKind kind);

CONSTRUE_REGEN_API Result<naming::EntityRef> resolveOneEntity(const kernel::Kernel& k, const PartState& state, const std::string& name,
                                           std::optional<naming::EntityKind> kind = std::nullopt);

struct RefHint {
    naming::EntityKind kind = naming::EntityKind::Face;
    std::string type;
    Point3 point = Point3::Zero();
    double measure = 0;
    std::optional<Point3> origin;
    std::optional<Vec3> dir;
    std::optional<double> radius;
};

CONSTRUE_REGEN_API RefHint refHint(const kernel::Kernel& k, const PartState& state, const naming::EntityRef& e);

CONSTRUE_REGEN_API Json hintToJson(const RefHint& h);
CONSTRUE_REGEN_API std::optional<RefHint> hintFromJson(const Json& j);

CONSTRUE_REGEN_API std::optional<naming::EntityRef> matchHint(const kernel::Kernel& k, const PartState& state, const RefHint& h,
                                                              const std::vector<naming::EntityRef>& candidates);

CONSTRUE_REGEN_API bool partsOnOneSurface(const kernel::Kernel& k, const PartState& state, const std::vector<naming::EntityRef>& parts,
                                          SplitPolicy policy);

CONSTRUE_REGEN_API std::string regionHintKey(const std::string& sketchId, const std::string& regionId);
CONSTRUE_REGEN_API Json regionHintJson(const sketch::Region& r);
CONSTRUE_REGEN_API const sketch::Region* findRegion(const sketch::ProfileSet& ps, const std::string& sketchId, const std::string& regionId,
                                 bool* geometric = nullptr);

class CONSTRUE_REGEN_API RefHintsScope {
public:
    explicit RefHintsScope(const Json* hints, const doc::Feature* feature = nullptr);
    ~RefHintsScope();
    RefHintsScope(const RefHintsScope&) = delete;
    RefHintsScope& operator=(const RefHintsScope&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
