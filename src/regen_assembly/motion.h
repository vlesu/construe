// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "doc/model.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "regen/assembly_model.h"
#include "regen_assembly/regen_assembly_export.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

inline constexpr double MOTION_MAX_STEP = 0.0872664626;
inline constexpr double COLLISION_TOL = 0.01;
inline constexpr double TRACE_PLANE_TOL = 1e-6;
inline constexpr int EXTREME_MAX_COMBINATIONS = 64;
inline constexpr int MOTION_DEFAULT_FPS = 30;
inline constexpr int COLLISION_BISECTIONS = 40;

struct MotionDrive {
    std::string mate;
    std::string coordinate;
    std::array<std::string, 2> axis;
    std::string law;
    std::string unit;
    double start = 0, end = 0;
    bool hasEnd = false;
    std::vector<std::array<double, 2>> points;
    bool smooth = false;
    std::string expression;
    bool bounce = false, repeat = false;
};

struct CollisionSettings {
    bool off = false;
    std::vector<std::string> only;
    std::vector<std::array<std::string, 2>> excluded;
};

struct CollisionPair {
    std::array<std::string, 2> pair;
    Vec3 point = Vec3::Zero();
    Vec3 boxMin = Vec3::Zero(), boxMax = Vec3::Zero();
};

struct MotionEvent {
    enum class Kind { Limit, Jam, Collision } kind = Kind::Limit;
    double t = 0;
    std::string mate, coordinate;
    double value = 0;
    std::vector<std::string> mates;
    CollisionPair collision;
    std::map<std::string, double> drives;
};

struct MotionFrame {
    double t = 0;
    std::map<std::string, Motion3> placements;
    std::map<std::string, double> drives;
};

struct MotionResult {
    std::vector<MotionFrame> frames;
    std::vector<MotionEvent> events;
    std::vector<Error> driveErrors;
    bool stopped = false;
    bool cancelled = false;
};

struct NestedAssembly {
    const doc::Element* element = nullptr;
    const expr::VariableTable* vars = nullptr;
    expr::DocumentUnits units;
};

struct MotionOptions {
    bool continueAfterCollision = false;
    std::function<bool()> cancelled;
    std::function<void(double)> progress;
    std::function<NestedAssembly(const std::string& instancePath)> nested;
};

CONSTRUE_REGEN_ASSEMBLY_API std::vector<MotionDrive> motionDrives(const doc::MotionStudy& study, std::vector<Error>& errors);
CONSTRUE_REGEN_ASSEMBLY_API CollisionSettings motionCollisionSettings(const doc::MotionStudy& study);
CONSTRUE_REGEN_ASSEMBLY_API Result<double> motionDriveValue(const MotionDrive& d, double t, double q0, bool turn, double duration,
                                                            const expr::VariableTable& vars, const expr::DocumentUnits& units);

CONSTRUE_REGEN_ASSEMBLY_API MotionResult solveMotion(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                                     const expr::DocumentUnits& units, const AssemblyState& st,
                                                     const doc::MotionStudy& study, const MotionOptions& o = {});

struct DrivePreview {
    bool solved = false;
    bool atLimit = false;
    double value = 0;
    std::vector<CollisionPair> collisions;
    std::map<std::string, Motion3> placements;
};
CONSTRUE_REGEN_ASSEMBLY_API DrivePreview previewDrive(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                                      const expr::DocumentUnits& units, AssemblyState& st, const std::string& mate,
                                                      const std::string& coordinate, double value, const CollisionSettings& cs);

CONSTRUE_REGEN_ASSEMBLY_API std::vector<CollisionPair> findCollisions(const kernel::Kernel& k, const AssemblyState& st, const CollisionSettings& cs);

struct ExtremeRow {
    std::map<std::string, double> coordinates;
    bool solved = false;
    std::vector<CollisionPair> pairs;
    std::vector<double> volumes;
};
struct ExtremeResult {
    std::vector<ExtremeRow> rows;
    bool combined = true;
};
CONSTRUE_REGEN_ASSEMBLY_API ExtremeResult checkExtremePositions(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                                                const expr::DocumentUnits& units, const AssemblyState& st, const CollisionSettings& cs);

struct TracePoint {
    double t = 0;
    Vec3 p = Vec3::Zero();
};
CONSTRUE_REGEN_ASSEMBLY_API std::vector<TracePoint> motionTrace(const kernel::Kernel& k, const AssemblyState& st, const MotionResult& motion,
                                                                const std::string& point, const std::string& relative = {});

struct MotionKeyState {
    std::vector<double> camera;
    std::map<std::string, bool> visibility;
    std::map<std::string, double> opacity;
    std::optional<double> explode;
    std::map<std::string, Motion3> placements;
};
CONSTRUE_REGEN_ASSEMBLY_API MotionKeyState motionKeysAt(const doc::MotionStudy& study, double t);

struct BodyTwist {
    Vec3 v = Vec3::Zero();
    Vec3 w = Vec3::Zero();
};
struct ConstraintSystem {
    std::vector<std::string> bodies;
    int extra = 0;
    struct Row {
        std::string mate;
        double residual = 0;
        std::vector<double> J;
        double gamma = 0;
    };
    std::vector<Row> rows;
    struct Coordinate {
        std::string mate, name;
        bool turn = false;
        double value = 0, rate = 0;
        std::vector<double> J;
        double gamma = 0;
        std::optional<double> lo, hi;
    };
    std::vector<Coordinate> coordinates;
    std::vector<double> extraRate;
    double L = 1;
};
CONSTRUE_REGEN_ASSEMBLY_API ConstraintSystem constraintSystem(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                                             const expr::DocumentUnits& units, const AssemblyState& st,
                                                             const std::map<std::string, BodyTwist>& twists,
                                                             const std::map<std::string, Motion3>& at = {});

}
