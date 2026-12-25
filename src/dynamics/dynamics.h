// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "dynamics/dynamics_export.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"

#include <Eigen/Core>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen {
struct AssemblyState;
}
namespace construe::doc {
struct Element;
}

namespace construe::dynamics {

inline constexpr double DYN_RTOL = 1e-7;
inline constexpr double DYN_ATOL = 1e-9;
inline constexpr double DYN_MIN_STEP = 1e-9;
inline constexpr double DYN_STICTION_VEL = 1e-3;
inline constexpr double DYN_EVENT_TOL = 1e-6;
inline constexpr double DYN_ENERGY_TOL = 1e-4;
inline constexpr double DYN_GRAVITY = 9.80665;
inline constexpr int DYN_PROJECT_ITERATIONS = 8;
inline constexpr double DYN_PROJECT_TOL = 1e-9;

struct Pose {
    Eigen::Matrix3d R = Eigen::Matrix3d::Identity();
    Vec3 t = Vec3::Zero();
};
struct Twist {
    Vec3 v = Vec3::Zero();
    Vec3 w = Vec3::Zero();
};

struct Body {
    std::string id;
    double mass = 0;
    Vec3 com = Vec3::Zero();
    Eigen::Matrix3d inertia = Eigen::Matrix3d::Zero();
    Pose start;
    Twist velocity;
};

struct ConstraintState {
    struct Row {
        std::string mate;
        double residual = 0;
        std::vector<double> J;
        double gamma = 0;
    };
    struct Coordinate {
        std::string mate, name;
        bool turn = false;
        double value = 0, rate = 0;
        std::vector<double> J;
        double gamma = 0;
        std::optional<double> lo, hi;
    };
    std::vector<Row> rows;
    std::vector<Coordinate> coordinates;
};

class Constraints {
public:
    virtual ~Constraints();
    virtual ConstraintState evaluate(const std::vector<Pose>& poses, const std::vector<Twist>& twists) const = 0;
    virtual ConstraintState residuals(const std::vector<Pose>& poses) const = 0;
};

CONSTRUE_DYNAMICS_API std::unique_ptr<Constraints> assemblyConstraints(const kernel::Kernel& k, const doc::Element& asmEl,
                                                                      const expr::VariableTable& vars, const expr::DocumentUnits& units,
                                                                      const regen::AssemblyState& st, const std::vector<std::string>& bodies);

struct Law {
    enum class Kind { Constant, Table, Expression, Function } kind = Kind::Constant;
    double value = 0;
    std::vector<std::pair<double, double>> table;
    std::string expression;
    std::function<double(double)> function;
};

struct Load {
    enum class Kind { Coordinate, Point } kind = Kind::Coordinate;
    std::string mate, coordinate;
    std::string body;
    Vec3 point = Vec3::Zero();
    Vec3 direction = Vec3::UnitZ();
    bool bodyFixed = false;
    Law law;
};

struct Drive {
    std::string mate, coordinate;
    Law law;
};

struct Friction {
    std::string mate, coordinate;
    double mu = 0, muStatic = 0;
    double viscous = 0;
    double constant = 0;
    double radius = 0;
};

struct Spring {
    enum class Kind { Linear, Torsion } kind = Kind::Linear;
    std::string bodyA, bodyB;
    Vec3 pointA = Vec3::Zero(), pointB = Vec3::Zero();
    std::string mate, coordinate;
    double k = 0;
    std::optional<double> free;
    double preload = 0;
    double damping = 0;
    enum class Mode { Both, Compression, Tension } mode = Mode::Both;
};

struct Stop {
    std::string mate, coordinate;
    std::string expression;
};

struct Input {
    std::vector<Body> bodies;
    const Constraints* constraints = nullptr;
    Vec3 gravity = Vec3(0, 0, -DYN_GRAVITY);
    std::vector<Load> loads;
    std::vector<Drive> drives;
    std::vector<Friction> friction;
    std::vector<Spring> springs;
    std::vector<Stop> stops;
    std::map<std::string, double> initialRates;
    double duration = 1;
    int fps = 30;
    double rtol = DYN_RTOL;
    double maxStep = 0;
    const expr::Env* env = nullptr;
    expr::AngleUnit angleUnit = expr::AngleUnit::deg;
};

struct BodyFrame {
    Pose pose;
    Vec3 comVelocity = Vec3::Zero(), comAcceleration = Vec3::Zero();
    Vec3 angularVelocity = Vec3::Zero(), angularAcceleration = Vec3::Zero();
};
struct CoordinateFrame {
    std::string mate, name;
    bool turn = false;
    double q = 0, v = 0, a = 0;
};
struct ReactionFrame {
    std::string mate;
    std::map<std::string, std::pair<Vec3, Vec3>> onBody;
};
struct Energy {
    double kinetic = 0, gravity = 0, springs = 0, work = 0, dissipated = 0;
    double balance() const { return kinetic + gravity + springs - work + dissipated; }
};
struct Frame {
    double t = 0;
    std::vector<BodyFrame> bodies;
    std::vector<CoordinateFrame> coordinates;
    std::vector<ReactionFrame> reactions;
    std::vector<std::pair<double, double>> drives;
    std::vector<double> springs;
    Energy energy;
};

struct Motion {
    std::vector<Frame> frames;
    enum class Stop { End, Limit, Condition, Jam, MinStep, Cancelled } stop = Stop::End;
    double stopTime = 0;
    std::string stopMate, stopCoordinate;
    double energyResidual = 0;
    int steps = 0, rejected = 0;
    std::vector<Error> warnings;
};

CONSTRUE_DYNAMICS_API Result<bool> validate(const Input& in);

CONSTRUE_DYNAMICS_API Result<Motion> simulate(const Input& in, const std::function<void(double)>& progress = {},
                                                        const Cancel* cancel = nullptr);

}
