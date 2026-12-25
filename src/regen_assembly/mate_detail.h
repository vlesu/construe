// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen_assembly/mates.h"
#include "solver/equations.h"
#include "base_geom/constants.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "drive/path.h"
#include "expr/variables.h"

#include <array>
#include <cmath>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::regen::mate_detail {

inline constexpr double ANGLE_PARALLEL_EPS = 1e-9;
inline constexpr double MATE_ANGLE_START_SIN = 1e-3;
inline constexpr double MATE_PARALLEL_START_COS = 1e-3;
inline constexpr int MATE_SHAKE_TRIES = 6;
inline constexpr double MATE_SHAKE_ANGLE = 0.05;
inline constexpr double MATE_SIDE_EPS = 1e-6;
inline constexpr int PULL_ITER_MAX = 30;
inline constexpr double PULL_NULL_TOL = 1e-8;
inline constexpr double PULL_STEP_MAX = 0.25;
inline constexpr double PULL_STOP = 1e-9;
inline constexpr int PULL_HALVINGS = 6;
inline constexpr double KIN_REF_TIE = 1e-3;
inline constexpr int GEAR_TURN_SEARCH = 1000;
inline constexpr double DRIVE_LENGTH_STEP = 1e-7;
inline constexpr double PULL_TURN_MAX = 0.1;

inline constexpr int N = 16;
struct D {
    double v = 0;
    std::array<double, N> d{};
    D() = default;
    D(double x) : v(x) {}
};
inline D operator+(const D& a, const D& b) {
    D r(a.v + b.v);
    for (int i = 0; i < N; ++i) r.d[i] = a.d[i] + b.d[i];
    return r;
}
inline D operator-(const D& a, const D& b) {
    D r(a.v - b.v);
    for (int i = 0; i < N; ++i) r.d[i] = a.d[i] - b.d[i];
    return r;
}
inline D operator-(const D& a) { return D(0.0) - a; }
inline D operator*(const D& a, const D& b) {
    D r(a.v * b.v);
    for (int i = 0; i < N; ++i) r.d[i] = a.d[i] * b.v + a.v * b.d[i];
    return r;
}
inline D operator/(const D& a, const D& b) {
    D r(a.v / b.v);
    for (int i = 0; i < N; ++i) r.d[i] = (a.d[i] * b.v - a.v * b.d[i]) / (b.v * b.v);
    return r;
}
inline D dsqrt(const D& a) {
    D r(std::sqrt(a.v));
    const double k = r.v > 0 ? 0.5 / r.v : 0.0;
    for (int i = 0; i < N; ++i) r.d[i] = a.d[i] * k;
    return r;
}
inline D dsin(const D& a) {
    D r(std::sin(a.v));
    const double c = std::cos(a.v);
    for (int i = 0; i < N; ++i) r.d[i] = a.d[i] * c;
    return r;
}
inline D dcos(const D& a) {
    D r(std::cos(a.v));
    const double s = -std::sin(a.v);
    for (int i = 0; i < N; ++i) r.d[i] = a.d[i] * s;
    return r;
}
inline D datan2(const D& y, const D& x) {
    D r(std::atan2(y.v, x.v));
    const double q = x.v * x.v + y.v * y.v;
    if (q > 0)
        for (int i = 0; i < N; ++i) r.d[i] = (x.v * y.d[i] - y.v * x.d[i]) / q;
    return r;
}

using V = std::array<D, 3>;
inline V vec(const Vec3& x) { return {D(x.x()), D(x.y()), D(x.z())}; }
inline V add(const V& a, const V& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline V sub(const V& a, const V& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline V mul(const V& a, const D& s) { return {a[0] * s, a[1] * s, a[2] * s}; }
inline D dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline V cross(const V& a, const V& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
inline D norm(const V& a) { return dsqrt(dot(a, a)); }

inline V rotate(const V& w, const V& x) {
    const D th2 = dot(w, w);
    if (th2.v < 1e-16) return add(add(x, cross(w, x)), mul(cross(w, cross(w, x)), D(0.5)));
    const D th = dsqrt(th2);
    const V k = mul(w, D(1.0) / th);
    const D c = dcos(th), s = dsin(th);
    return add(add(mul(x, c), mul(cross(k, x), s)), mul(k, dot(k, x) * (D(1.0) - c)));
}

inline std::array<D, 2> gearAnglesD(const V& PA, const V& WA, const V& UA, const V& PB, const V& UB) {
    const V d = sub(PB, PA);
    const V c = sub(d, mul(WA, dot(d, WA)));
    return {datan2(dot(cross(c, UA), WA), dot(c, UA)), datan2(dot(cross(c, UB), WA), dot(c, UB))};
}

inline std::array<D, 2> screwAnglesD(const V& PA, const V& WA, const V& UA, const V& PB, const V& UB) {
    return {datan2(dot(cross(UA, UB), WA), dot(UA, UB)), dot(sub(PB, PA), WA)};
}

inline D wrapPi(const D& x) {
    const double k = std::ceil((x.v - PI) / (2 * PI));
    return x - D(2 * PI * k);
}

inline Vec3 rimReference(const Vec3& w) {
    Vec3 c = w.normalized();
    for (int i = 0; i < 3; ++i)
        if (std::abs(c[i]) < 1e-9) c[i] = 0;
    return orthoPair(c.normalized()).first;
}

struct GearPlan {
    enum class Kind { None, Rims, Rack, Ratio, Bevel, Worm, BevelRims, WormPair } kind = Kind::None;
    std::string detail;
    double dist = 0;
    double ratio = 0;
    double roll = 0;
    bool rackFirst = false;
    double sigma = 0;
    double mid = 0;
    bool wormFirst = false;
};
GearPlan gearPlan(const doc::Mate& m, const MatePrimitive& a, const MatePrimitive& b, std::optional<double> value);
Vec3 gearSideVector(const MatePrimitive& p);

inline std::array<D, 2> gearPairAnglesD(const GearPlan& g, const V& PA, const V& WA, const V& QA, const V& PB, const V& WB, const V& QB) {
    using K = GearPlan::Kind;
    if (g.kind == K::Bevel || g.kind == K::Worm || g.kind == K::BevelRims || g.kind == K::WormPair) {
        const V c = cross(WA, WB);
        return {datan2(dot(cross(c, QA), WA), dot(c, QA)), datan2(dot(cross(c, QB), WB), dot(c, QB))};
    }
    if (g.kind == K::Rack) {
        const V &PP = g.rackFirst ? PB : PA, &WP = g.rackFirst ? WB : WA, &UP = g.rackFirst ? QB : QA;
        const V &PR = g.rackFirst ? PA : PB, &WR = g.rackFirst ? WA : WB, &NR = g.rackFirst ? QA : QB;
        const D phi = datan2(dot(cross(NR, UP), WP), dot(NR, UP)), s = dot(sub(PP, PR), WR);
        return g.rackFirst ? std::array<D, 2>{s, phi} : std::array<D, 2>{phi, s};
    }
    const V d = sub(PB, PA);
    const V c = sub(d, mul(WA, dot(d, WA)));
    return {datan2(dot(cross(c, QA), WA), dot(c, QA)), datan2(dot(cross(c, QB), WA), dot(c, QB))};
}

using Prim = MatePrimitive;

struct Ref {
    int inst = -1;
    std::string top;
    Prim prim;
    std::string leaf;
    Prim local;
};

std::optional<Ref> resolveRef(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref, std::optional<Error>& err,
                              const std::set<std::string>* rigid = nullptr);
std::optional<Prim> camChainPrim(const kernel::Kernel& k, const kernel::Shape& body, int face, std::optional<Error>& err, const std::string& ref);
std::optional<Ref> resolveCamRef(const kernel::Kernel& k, const AssemblyState& st, const std::string& ref, std::optional<Error>& err,
                                 const std::set<std::string>* rigid = nullptr);

struct Unknown {
    std::string path;
    Motion3 base;
    bool free = false;
    int first = -1;
};

struct MateFn final {
    std::function<D(const D*)> f;
    int n = 0;
    double value(const double* x) const {
        std::array<D, N> a;
        for (int i = 0; i < n; ++i) a[size_t(i)] = D(x[i]);
        return f(a.data()).v;
    }
    void gradient(const double* x, double* g) const {
        std::array<D, N> a;
        for (int i = 0; i < n; ++i) {
            a[size_t(i)] = D(x[i]);
            a[size_t(i)].d[size_t(i)] = 1;
        }
        const D r = f(a.data());
        for (int i = 0; i < n; ++i) g[i] = r.d[size_t(i)];
    }
};

struct MateEquations {
    double L = 1;
    std::vector<double> x0;
    std::vector<bool> fixed;
    struct Eq {
        uint64_t owner = 0;
        std::vector<int> params;
        std::shared_ptr<const MateFn> fn;
        bool aux = false;
        bool ineq = false;
    };
    std::vector<Eq> equations;
    bool skipDiagnosis = false;
};

solver::EquationsResult solveMateSystem(const MateEquations& s);

struct CoordFn {
    std::function<D(const D*)> f;
    std::vector<int> params;
    bool length = true;
    bool turn = false;
    double rawStart = 0, start = 0;
};

struct RM {
    const doc::Mate* m;
    Ref a, b;
    int ia = -1, ib = -1;
    double value = 0;
    double theta = 0;
    double side = 1;
    bool angleParallel = false;
    bool sub = false;
    double sigma = 0;
    bool general = false;
    std::optional<Ref> c;
    int ic = -1;
    const doc::Mate* orig = nullptr;
    struct Limit {
        std::optional<double> lo, hi;
    };
    std::map<std::string, Limit> limits;
    std::map<std::string, CoordFn> coords;
    std::map<std::string, double> prevCoord;
    double kA = 0, kB = 0;
    int driveLength = -1;
};

struct DriveLengthData {
    Plane plane;
    std::vector<drive::Wheel> wheels;
    size_t tensioner = 0;
    double length = 0;
};

struct MateSystem {
    const kernel::Kernel& k;
    AssemblyState& st;
    const MateSolveOptions& opts;
    double L = 1;
    bool check = false;
    std::vector<Unknown> unk;
    std::map<std::string, int> unkOf;
    std::vector<RM> rms;
    std::deque<doc::Mate> subMates;
    std::deque<doc::Mate> pathMates;
    std::deque<doc::Mate> driveMates;
    std::vector<DriveLengthData> driveLengths;
    MateEquations sys;
    std::map<int, std::vector<Vec3>> claims;

    MateSystem(const kernel::Kernel& kk, AssemblyState& s, const MateSolveOptions& o) : k(kk), st(s), opts(o) {}

    void worldPrim(const Ref& r, int ui, const D* x, int off, V& p, V& w) const;
    V worldDual(int ui, const V& local, const D* x, int off, bool dir) const;
    Vec3 startDir(const Ref& rf, int ui) const;
    Vec3 startPoint(const Ref& rf, int ui) const;
    bool freeUnknown(int ui) const { return ui >= 0 && unk[size_t(ui)].free; }
    Vec3 bboxCenter(const std::string& top) const;
    void moveStart(int ui, const Motion3& m);
};

void selectBranches(MateSystem& S);
void shiftCoaxialStart(MateSystem& S);
void startAngular(MateSystem& S);
void startCsys(MateSystem& S);

void addEquations(MateSystem& S);

enum class DGeom { Plane, Line, Point, Circle, Cylinder, Cone, Sphere, Torus, None };

using DistOptions = MateOptions;

struct DistPair {
    bool handled = false;
    bool supported = false;
    bool swap = false;
    DGeom a = DGeom::None, b = DGeom::None;
    int kind = 0;
    bool usesSide = false;
    bool insideOutside = false;
    bool turn = false;
    bool planes = false;
    bool skew = false;
    bool nonParallelOption = false;
    bool contactOption = false;
};
DistPair distancePair(const std::string& type, const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB,
                      const DistOptions& o);
inline DistOptions distOptions(const doc::Mate& m) { return {m.nonParallel(), m.contact() == "point"}; }
std::optional<std::pair<int, double>> distanceSideValue(const std::string& type, const Prim& a, const std::string& modeA, const Prim& b,
                                                        const std::string& modeB, const DistOptions& o);
void startDistance(MateSystem& S);
bool addDistanceEquations(MateSystem& S, size_t ri, const std::vector<int>& params, int offA, int offB);
bool coincidentReadingSupported(const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB);
bool coincidentHasSide(const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB);
void startCoincident(MateSystem& S);
bool addCoincEquations(MateSystem& S, size_t ri, const std::vector<int>& params, int offA, int offB);

struct GeneralPair {
    bool general = false;
    bool supported = false;
    bool usesSide = false;
};
GeneralPair generalPair(const std::string& type, const Prim& a, const std::string& modeA, const Prim& b, const std::string& modeB);
std::optional<std::pair<int, double>> generalSideValue(const std::string& type, const Prim& a, const std::string& modeA, const Prim& b,
                                                       const std::string& modeB);
bool addGeneralEquations(MateSystem& S, size_t ri, std::vector<int> params, int offA, int offB);

std::array<std::string, 3> mateSides(const doc::Mate& m);
std::optional<std::string> pathCurveMode(const Prim& curve, const Prim& point, int& bad);
bool addThreeRefEquations(MateSystem& S, size_t ri, const std::vector<int>& params, int offA, int offB);

std::vector<std::string> mateDriveCoordinates(const doc::Mate& m);
std::optional<CoordFn> coordinateFn(const MateSystem& S, const RM& r, const std::string& name);
void startCoordinates(MateSystem& S);
void solveMatesInspect(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                       AssemblyState& st, const std::optional<std::pair<std::string, Motion3>>& drag, std::map<std::string, double>* residuals,
                       const MateSolveOptions& opts, const std::function<void(MateSystem&)>* inspect);
D continuous(const CoordFn& c, const D* x);
void addCoordinateEquations(MateSystem& S);
void finishCoordinates(MateSystem& S, const std::vector<double>& x);
bool addKinematicEquations(MateSystem& S, size_t ri, const std::vector<int>& params, int offA, int offB);
std::optional<doc::Mate> kinematicDerived(const doc::Mate& m);

void addRotationCoupling(MateSystem& S, uint64_t owner, const std::vector<int>& params, const Ref& A, int ia, int oa, const Ref& B,
                         int ib, int ob, double kA, double kB, const std::optional<std::array<double, 2>>& angles);
void addDriveMates(MateSystem& S, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                   const std::function<int(const std::string&)>& unknownFor);
bool addDriveEquations(MateSystem& S, size_t ri, const std::vector<int>& params, int offA, int offB);

solver::EquationsResult pullSolve(MateSystem& S, const MatePull& pull);

}
