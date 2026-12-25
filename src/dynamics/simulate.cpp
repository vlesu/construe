// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "dynamics/dynamics.h"

#include "dynamics/laws.h"

#include <Eigen/Dense>
#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>
#include <set>

namespace construe::dynamics {

Constraints::~Constraints() = default;

namespace {

Eigen::Matrix3d skew(const Vec3& a) {
    Eigen::Matrix3d m;
    m << 0, -a.z(), a.y(), a.z(), 0, -a.x(), -a.y(), a.x(), 0;
    return m;
}

Eigen::Matrix3d expRot(const Vec3& w) {
    const double th = w.norm();
    return th < 1e-300 ? Eigen::Matrix3d::Identity() : Eigen::AngleAxisd(th, w / th).toRotationMatrix();
}

std::string key(const std::string& mate, const std::string& coord) { return mate + "#" + coord; }

struct State {
    std::vector<Pose> poses;
    Eigen::VectorXd u;
    double work = 0, dissipated = 0;
};

constexpr int POS = 7;

Eigen::VectorXd pack(const State& s) {
    const size_t n = s.poses.size();
    Eigen::VectorXd y(Eigen::Index(n * POS + n * 6 + 2));
    for (size_t b = 0; b < n; ++b) {
        const Eigen::Quaterniond q(s.poses[b].R);
        y.segment<3>(Eigen::Index(b * POS)) = s.poses[b].t;
        y[Eigen::Index(b * POS + 3)] = q.w(), y[Eigen::Index(b * POS + 4)] = q.x(), y[Eigen::Index(b * POS + 5)] = q.y(), y[Eigen::Index(b * POS + 6)] = q.z();
    }
    y.segment(Eigen::Index(n * POS), Eigen::Index(n * 6)) = s.u;
    y[y.size() - 2] = s.work, y[y.size() - 1] = s.dissipated;
    return y;
}

State unpack(const Eigen::VectorXd& y, size_t n) {
    State s;
    s.poses.resize(n);
    for (size_t b = 0; b < n; ++b) {
        s.poses[b].t = y.segment<3>(Eigen::Index(b * POS));
        Eigen::Quaterniond q(y[Eigen::Index(b * POS + 3)], y[Eigen::Index(b * POS + 4)], y[Eigen::Index(b * POS + 5)], y[Eigen::Index(b * POS + 6)]);
        q.normalize();
        s.poses[b].R = q.toRotationMatrix();
    }
    s.u = y.segment(Eigen::Index(n * POS), Eigen::Index(n * 6));
    s.work = y[y.size() - 2], s.dissipated = y[y.size() - 1];
    return s;
}

struct Eval {
    Eigen::VectorXd a;
    Eigen::VectorXd ydot;
    ConstraintState cs;
    Eigen::VectorXd lambda;
    std::vector<double> driveForce, springForce;
    double power = 0, dissipation = 0;
    double springEnergy = 0;
    bool ok = true;
    int rank = 0;
    std::vector<size_t> dependent;
    std::map<std::string, double> normal;
};

class Sim {
public:
    Sim(const Input& in) : in_(in), n_(in.bodies.size()) {
        static const expr::Env empty;
        env_ = in.env ? in.env : &empty;
        for (size_t b = 0; b < n_; ++b) bodyIndex_[in.bodies[b].id] = b;
    }

    Result<bool> prepare() {
        const ConstraintState cs = constraints().evaluate(startPoses(), startTwists());
        for (size_t i = 0; i < cs.coordinates.size(); ++i) coordIndex_[key(cs.coordinates[i].mate, cs.coordinates[i].name)] = i;
        for (size_t b = 0; b < n_; ++b) {
            const Body& bd = in_.bodies[b];
            if (!(bd.mass > 0) || !(bd.inertia.determinant() > 0)) return Error("DYN_NO_MASS").with("id", bd.id);
        }
        auto coordOf = [&](const std::string& mate, const std::string& c, size_t idx, const char* what) -> Result<size_t> {
            const auto it = coordIndex_.find(key(mate, c));
            if (it == coordIndex_.end())
                return Error("DYN_BAD_LOAD").with("index", double(idx)).with("detail", std::string(what)).with("mate", mate).with("coordinate", c);
            return it->second;
        };
        std::set<std::string> driven;
        for (size_t i = 0; i < in_.drives.size(); ++i) {
            auto c = coordOf(in_.drives[i].mate, in_.drives[i].coordinate, i, "drive");
            if (!c) return c.error();
            if (!driven.insert(key(in_.drives[i].mate, in_.drives[i].coordinate)).second)
                return Error("DYN_BAD_LOAD").with("index", double(i)).with("detail", std::string("duplicate"));
            const bool turn = cs.coordinates[*c].turn;
            auto l = compileLaw(in_.drives[i].law, turn ? expr::ANGLE : expr::LENGTH, turn);
            if (!l) return Error("DYN_BAD_LOAD").with("index", double(i)).with("detail", std::string("law")).with("cause", l.error().code);
            driveLaws_.push_back(std::move(*l));
            driveCoord_.push_back(*c);
        }
        for (size_t i = 0; i < in_.loads.size(); ++i) {
            const Load& ld = in_.loads[i];
            if (ld.kind == Load::Kind::Coordinate) {
                auto c = coordOf(ld.mate, ld.coordinate, i, "load");
                if (!c) return c.error();
                if (driven.count(key(ld.mate, ld.coordinate)))
                    return Error("DYN_BAD_LOAD").with("index", double(i)).with("detail", std::string("duplicate"));
                const bool turn = cs.coordinates[*c].turn;
                auto l = compileLaw(ld.law, turn ? TORQUE : expr::FORCE, turn);
                if (!l) return Error("DYN_BAD_LOAD").with("index", double(i)).with("detail", std::string("law")).with("cause", l.error().code);
                loadLaws_.push_back(std::move(*l));
                loadCoord_.push_back(*c);
            } else {
                if (!bodyIndex_.count(ld.body)) return Error("DYN_BAD_LOAD").with("index", double(i)).with("detail", std::string("body"));
                auto l = compileLaw(ld.law, expr::FORCE, false);
                if (!l) return Error("DYN_BAD_LOAD").with("index", double(i)).with("detail", std::string("law")).with("cause", l.error().code);
                loadLaws_.push_back(std::move(*l));
                loadCoord_.push_back(SIZE_MAX);
            }
        }
        for (size_t i = 0; i < in_.friction.size(); ++i) {
            auto c = coordOf(in_.friction[i].mate, in_.friction[i].coordinate, i, "friction");
            if (!c) return c.error();
            frictionCoord_.push_back(*c);
        }
        for (size_t i = 0; i < in_.springs.size(); ++i) {
            const Spring& sp = in_.springs[i];
            double free = 0;
            if (sp.kind == Spring::Kind::Torsion) {
                auto c = coordOf(sp.mate, sp.coordinate, i, "spring");
                if (!c) return c.error();
                springCoord_.push_back(*c);
                const double q0 = cs.coordinates[*c].value;
                free = sp.free ? *sp.free : (sp.k > 0 ? q0 + sp.preload / sp.k : q0);
            } else {
                springCoord_.push_back(SIZE_MAX);
                if ((!sp.bodyA.empty() && !bodyIndex_.count(sp.bodyA)) || (!sp.bodyB.empty() && !bodyIndex_.count(sp.bodyB)))
                    return Error("DYN_BAD_SPRING").with("index", double(i)).with("detail", std::string("body"));
                if (sp.bodyA == sp.bodyB) return Error("DYN_BAD_SPRING").with("index", double(i)).with("detail", std::string("sameBody"));
                const double L = (pointWorld(startPoses(), sp.bodyA, sp.pointA) - pointWorld(startPoses(), sp.bodyB, sp.pointB)).norm();
                if (L < 1e-12) return Error("DYN_BAD_SPRING").with("index", double(i)).with("detail", std::string("zeroLength"));
                free = sp.free ? *sp.free : (sp.k > 0 ? L - sp.preload / sp.k : L);
            }
            springFree_.push_back(free);
        }
        for (size_t i = 0; i < in_.stops.size(); ++i) {
            auto c = coordOf(in_.stops[i].mate, in_.stops[i].coordinate, i, "stop");
            if (!c) return c.error();
            const bool turn = cs.coordinates[*c].turn;
            Law l;
            l.kind = Law::Kind::Expression;
            l.expression = in_.stops[i].expression;
            auto cl = compileLaw(l, expr::DIMLESS, turn);
            if (!cl) return Error("DYN_BAD_LOAD").with("index", double(i)).with("detail", std::string("stop")).with("cause", cl.error().code);
            stopLaws_.push_back(std::move(*cl));
            stopCoord_.push_back(*c);
        }
        for (const auto& [k, v] : in_.initialRates)
            if (!coordIndex_.count(k)) return Error("DYN_BAD_LOAD").with("detail", std::string("initial")).with("coordinate", k);
        return true;
    }

    Result<Motion> run(const std::function<void(double)>& progress, const Cancel* cancel) {
        Motion out;
        State s;
        s.poses = startPoses();
        s.u = Eigen::VectorXd(Eigen::Index(6 * n_));
        for (size_t b = 0; b < n_; ++b) {
            s.u.segment<3>(Eigen::Index(6 * b)) = in_.bodies[b].velocity.v;
            s.u.segment<3>(Eigen::Index(6 * b + 3)) = in_.bodies[b].velocity.w;
        }
        if (!project(s, 0, true)) {
            out.stop = Motion::Stop::Jam;
            return out;
        }
        const int N = std::max(1, int(std::lround(in_.duration * in_.fps)));
        const double dtFrame = 1.0 / std::max(1, in_.fps);
        const double hMax = in_.maxStep > 0 ? std::min(in_.maxStep, dtFrame) : dtFrame;
        double t = 0, h = hMax / 8;
        Eval e = evaluate(s, 0);
        if (!in_.friction.empty() && e.ok) {
            lastNormal_ = e.normal;
            e = evaluate(s, 0);
            lastNormal_ = e.normal;
        }
        if (!e.ok) {
            out.stop = Motion::Stop::Jam;
            return out;
        }
        if (e.rank < int(e.lambda.size())) warnRedundant(out, e);
        out.frames.push_back(frame(s, e, 0));
        const double e0 = out.frames[0].energy.balance();
        double scale = 0;
        auto noteEnergy = [&](const Frame& f) {
            scale = std::max({scale, std::abs(f.energy.kinetic), std::abs(f.energy.gravity - out.frames[0].energy.gravity), std::abs(f.energy.springs),
                              std::abs(f.energy.work), std::abs(f.energy.dissipated)});
            out.energyResidual = std::max(out.energyResidual, std::abs(f.energy.balance() - e0));
        };
        noteEnergy(out.frames[0]);
        std::vector<double> events = eventValues(s, e, 0);
        for (int k = 1; k < N; ++k) {
            const double tNext = k * dtFrame;
            while (t < tNext - 1e-12) {
                if (cancel && cancel->isRequested()) {
                    out.stop = Motion::Stop::Cancelled;
                    out.stopTime = t;
                    return finish(out, scale);
                }
                h = std::min({h, hMax, tNext - t});
                if (h < DYN_MIN_STEP) {
                    out.stop = Motion::Stop::MinStep;
                    out.stopTime = t;
                    return finish(out, scale);
                }
                double err = 0;
                State next;
                if (!step(s, t, h, next, err)) {
                    h /= 4;
                    ++out.rejected;
                    continue;
                }
                if (err > 1) {
                    h *= std::max(0.2, 0.9 * std::pow(err, -0.2));
                    ++out.rejected;
                    continue;
                }
                if (!project(next, t + h, false)) {
                    out.stop = Motion::Stop::Jam;
                    out.stopTime = t;
                    return finish(out, scale);
                }
                Eval en = evaluate(next, t + h);
                if (!en.ok) {
                    out.stop = Motion::Stop::Jam;
                    out.stopTime = t;
                    return finish(out, scale);
                }
                const std::vector<double> ev = eventValues(next, en, t + h);
                size_t hit = SIZE_MAX;
                for (size_t i = 0; i < ev.size(); ++i)
                    if (events[i] >= 0 && ev[i] < 0) hit = std::min(hit, i);
                if (hit != SIZE_MAX) {
                    double lo = 0, hi = h;
                    State at = next;
                    Eval eat = en;
                    while (hi - lo > DYN_EVENT_TOL) {
                        const double mid = (lo + hi) / 2;
                        State sm;
                        double e2 = 0;
                        if (!step(s, t, mid, sm, e2) || !project(sm, t + mid, false)) break;
                        Eval em = evaluate(sm, t + mid);
                        if (!em.ok) break;
                        const auto vm = eventValues(sm, em, t + mid);
                        if (vm[hit] < 0) hi = mid, at = sm, eat = em;
                        else lo = mid;
                    }
                    ++out.steps;
                    out.frames.push_back(frame(at, eat, t + hi));
                    noteEnergy(out.frames.back());
                    describeEvent(out, hit, t + hi);
                    return finish(out, scale);
                }
                s = next;
                e = en;
                lastNormal_ = en.normal;
                events = ev;
                t += h;
                ++out.steps;
                h *= std::min(5.0, 0.9 * std::pow(std::max(err, 1e-10), -0.2));
                if (progress) progress(t / std::max(in_.duration, 1e-12));
            }
            t = tNext;
            out.frames.push_back(frame(s, e, t));
            noteEnergy(out.frames.back());
        }
        out.stop = Motion::Stop::End;
        out.stopTime = t;
        return finish(out, scale);
    }

private:
    static constexpr expr::Dim TORQUE{2, 0, 1, -2};
    const Input& in_;
    size_t n_;
    const expr::Env* env_ = nullptr;
    std::map<std::string, size_t> bodyIndex_, coordIndex_;
    std::vector<CompiledLaw> driveLaws_, loadLaws_, stopLaws_;
    std::vector<size_t> driveCoord_, loadCoord_, frictionCoord_, springCoord_, stopCoord_;
    std::vector<double> springFree_;
    std::map<std::string, double> lastNormal_;
    bool warnedRedundant_ = false;

    const Constraints& constraints() const { return *in_.constraints; }

    std::vector<Pose> startPoses() const {
        std::vector<Pose> p;
        for (const auto& b : in_.bodies) p.push_back(b.start);
        return p;
    }
    std::vector<Twist> startTwists() const {
        std::vector<Twist> t;
        for (const auto& b : in_.bodies) t.push_back(b.velocity);
        return t;
    }
    std::vector<Twist> twistsOf(const Eigen::VectorXd& u) const {
        std::vector<Twist> t(n_);
        for (size_t b = 0; b < n_; ++b) t[b] = {u.segment<3>(Eigen::Index(6 * b)), u.segment<3>(Eigen::Index(6 * b + 3))};
        return t;
    }
    Vec3 pointWorld(const std::vector<Pose>& poses, const std::string& body, const Vec3& p) const {
        if (body.empty()) return p;
        const Pose& ps = poses[bodyIndex_.at(body)];
        return ps.R * p + ps.t;
    }

    Result<CompiledLaw> compileLaw(const Law& l, expr::Dim dim, bool turn) const { return dynamics::compileLaw(l, dim, turn, *env_, in_.angleUnit); }

    double coordValue(const ConstraintState& cs, size_t c) const { return cs.coordinates[c].value; }
    double coordRate(const ConstraintState& cs, size_t c) const { return cs.coordinates[c].rate; }

    void massAndBias(const State& s, Eigen::MatrixXd& M, Eigen::VectorXd& bias) const {
        M = Eigen::MatrixXd::Zero(Eigen::Index(6 * n_), Eigen::Index(6 * n_));
        bias = Eigen::VectorXd::Zero(Eigen::Index(6 * n_));
        for (size_t b = 0; b < n_; ++b) {
            const Body& bd = in_.bodies[b];
            const Eigen::Matrix3d& R = s.poses[b].R;
            const Vec3 c = R * bd.com, w = s.u.segment<3>(Eigen::Index(6 * b + 3));
            const Eigen::Matrix3d Ic = R * bd.inertia * R.transpose(), C = skew(c);
            const Eigen::Index o = Eigen::Index(6 * b);
            M.block<3, 3>(o, o) = bd.mass * Eigen::Matrix3d::Identity();
            M.block<3, 3>(o, o + 3) = -bd.mass * C;
            M.block<3, 3>(o + 3, o) = bd.mass * C;
            M.block<3, 3>(o + 3, o + 3) = Ic - bd.mass * C * C;
            const Vec3 wwc = w.cross(w.cross(c));
            bias.segment<3>(o) = bd.mass * wwc;
            bias.segment<3>(o + 3) = w.cross(Ic * w) + bd.mass * c.cross(wwc);
        }
    }

    Eigen::VectorXd forces(const State& s, double t, const ConstraintState& cs, Eval& e) {
        Eigen::VectorXd Q = Eigen::VectorXd::Zero(Eigen::Index(6 * n_));
        auto addAt = [&](size_t b, const Vec3& r, const Vec3& F) {
            Q.segment<3>(Eigen::Index(6 * b)) += F;
            Q.segment<3>(Eigen::Index(6 * b + 3)) += r.cross(F);
        };
        auto pointVelocity = [&](size_t b, const Vec3& r) {
            return Vec3(s.u.segment<3>(Eigen::Index(6 * b)) + Vec3(s.u.segment<3>(Eigen::Index(6 * b + 3))).cross(r));
        };
        auto alongCoordinate = [&](size_t c, double f) {
            for (Eigen::Index j = 0; j < Q.size(); ++j) Q[j] += f * cs.coordinates[c].J[size_t(j)];
        };
        for (size_t b = 0; b < n_; ++b) addAt(b, s.poses[b].R * in_.bodies[b].com, in_.bodies[b].mass * in_.gravity);
        size_t li = 0;
        for (const Load& ld : in_.loads) {
            const CompiledLaw& law = loadLaws_[li];
            if (ld.kind == Load::Kind::Coordinate) {
                const size_t c = loadCoord_[li];
                const double v = coordRate(cs, c), f = law.at(t, coordValue(cs, c), v);
                alongCoordinate(c, f);
                e.power += f * v;
            } else {
                const size_t b = bodyIndex_.at(ld.body);
                const Vec3 r = s.poses[b].R * ld.point;
                const Vec3 d = ld.bodyFixed ? Vec3(s.poses[b].R * ld.direction) : ld.direction;
                const Vec3 F = law.at(t, 0, 0) * d.normalized();
                addAt(b, r, F);
                e.power += F.dot(pointVelocity(b, r));
            }
            ++li;
        }
        e.springForce.assign(in_.springs.size(), 0.0);
        e.springEnergy = 0;
        for (size_t i = 0; i < in_.springs.size(); ++i) {
            const Spring& sp = in_.springs[i];
            if (sp.kind == Spring::Kind::Torsion) {
                const size_t c = springCoord_[i];
                const double q = coordValue(cs, c), v = coordRate(cs, c);
                const double tau = -sp.k * (q - springFree_[i]) - sp.damping * v;
                alongCoordinate(c, tau);
                e.springForce[i] = tau;
                e.springEnergy += 0.5 * sp.k * (q - springFree_[i]) * (q - springFree_[i]);
                e.dissipation += sp.damping * v * v;
                continue;
            }
            const Vec3 pa = pointWorld(s.poses, sp.bodyA, sp.pointA), pb = pointWorld(s.poses, sp.bodyB, sp.pointB);
            const Vec3 d = pb - pa;
            const double L = d.norm();
            if (L < 1e-15) continue;
            const Vec3 n = d / L;
            Vec3 va = Vec3::Zero(), vb = Vec3::Zero();
            size_t ia = SIZE_MAX, ib = SIZE_MAX;
            if (!sp.bodyA.empty()) ia = bodyIndex_.at(sp.bodyA), va = pointVelocity(ia, pa - s.poses[ia].t);
            if (!sp.bodyB.empty()) ib = bodyIndex_.at(sp.bodyB), vb = pointVelocity(ib, pb - s.poses[ib].t);
            const double Ld = n.dot(vb - va), stretch = L - springFree_[i];
            bool active = true;
            if (sp.mode == Spring::Mode::Compression && stretch > 0) active = false;
            if (sp.mode == Spring::Mode::Tension && stretch < 0) active = false;
            if (!active) continue;
            const double f = sp.k * stretch + sp.damping * Ld;
            if (ia != SIZE_MAX) addAt(ia, pa - s.poses[ia].t, f * n);
            if (ib != SIZE_MAX) addAt(ib, pb - s.poses[ib].t, -f * n);
            e.springForce[i] = f;
            e.springEnergy += 0.5 * sp.k * stretch * stretch;
            e.dissipation += sp.damping * Ld * Ld;
        }
        for (size_t i = 0; i < in_.friction.size(); ++i) {
            const Friction& fr = in_.friction[i];
            const size_t c = frictionCoord_[i];
            const double v = coordRate(cs, c);
            const auto nIt = lastNormal_.find(fr.mate);
            double N = nIt == lastNormal_.end() ? 0 : nIt->second;
            if (cs.coordinates[c].turn) N *= fr.radius;
            const double mus = fr.muStatic > 0 ? std::max(fr.muStatic, fr.mu) : fr.mu;
            const double x = v / DYN_STICTION_VEL;
            const double mu = fr.mu + (mus - fr.mu) / (1 + (x / 4) * (x / 4));
            const double f = -(N * mu + fr.constant) * std::tanh(x) - fr.viscous * v;
            alongCoordinate(c, f);
            e.dissipation += -f * v;
        }
        return Q;
    }

    Eval evaluate(const State& s, double t) {
        Eval e;
        e.cs = constraints().evaluate(s.poses, twistsOf(s.u));
        Eigen::MatrixXd M;
        Eigen::VectorXd bias;
        massAndBias(s, M, bias);
        const Eigen::VectorXd Q = forces(s, t, e.cs, e);
        const size_t m = e.cs.rows.size(), nd = in_.drives.size();
        Eigen::MatrixXd J(Eigen::Index(m + nd), Eigen::Index(6 * n_));
        Eigen::VectorXd g(Eigen::Index(m + nd));
        for (size_t i = 0; i < m; ++i) {
            for (size_t j = 0; j < 6 * n_; ++j) J(Eigen::Index(i), Eigen::Index(j)) = e.cs.rows[i].J[j];
            g[Eigen::Index(i)] = e.cs.rows[i].gamma;
        }
        for (size_t d = 0; d < nd; ++d) {
            const auto& co = e.cs.coordinates[driveCoord_[d]];
            for (size_t j = 0; j < 6 * n_; ++j) J(Eigen::Index(m + d), Eigen::Index(j)) = co.J[j];
            g[Eigen::Index(m + d)] = driveLaws_[d].dd(t) + co.gamma;
        }
        const Eigen::LLT<Eigen::MatrixXd> llt(M);
        const Eigen::VectorXd f = Q - bias;
        const Eigen::VectorXd a0 = llt.solve(f);
        if (J.rows() > 0) {
            const Eigen::MatrixXd MiJt = llt.solve(J.transpose());
            const Eigen::MatrixXd S = J * MiJt;
            const Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd> cod(S);
            e.rank = int(cod.rank());
            e.lambda = cod.solve(J * a0 - g);
            e.a = a0 - MiJt * e.lambda;
            if (e.rank < int(J.rows())) {
                const Eigen::ColPivHouseholderQR<Eigen::MatrixXd> qr(J.transpose());
                for (Eigen::Index i = qr.rank(); i < J.rows(); ++i) e.dependent.push_back(size_t(qr.colsPermutation().indices()[i]));
            }
        } else {
            e.a = a0;
            e.lambda = Eigen::VectorXd(0);
        }
        e.ok = e.a.allFinite();
        e.driveForce.assign(nd, 0.0);
        for (size_t d = 0; d < nd; ++d) {
            const double fd = -e.lambda[Eigen::Index(m + d)];
            e.driveForce[d] = fd;
            e.power += fd * e.cs.coordinates[driveCoord_[d]].rate;
        }
        std::map<std::string, Vec3> force;
        for (size_t i = 0; i < m; ++i) {
            const double l = e.lambda[Eigen::Index(i)];
            for (size_t b = 0; b < n_; ++b) {
                Vec3 F;
                for (int k = 0; k < 3; ++k) F[k] = -e.cs.rows[i].J[6 * b + size_t(k)] * l;
                const auto [it, fresh] = force.try_emplace(e.cs.rows[i].mate + "#" + std::to_string(b), Vec3::Zero());
                it->second += F;
            }
        }
        e.normal.clear();
        for (const auto& [k, F] : force) {
            const std::string mate = k.substr(0, k.rfind('#'));
            e.normal[mate] = std::max(e.normal[mate], F.norm());
        }
        e.ydot = Eigen::VectorXd::Zero(Eigen::Index(n_ * POS + n_ * 6 + 2));
        for (size_t b = 0; b < n_; ++b) {
            e.ydot.segment<3>(Eigen::Index(b * POS)) = s.u.segment<3>(Eigen::Index(6 * b));
            const Eigen::Quaterniond q(s.poses[b].R);
            const Vec3 w = s.u.segment<3>(Eigen::Index(6 * b + 3));
            const Eigen::Quaterniond wq(0, w.x(), w.y(), w.z());
            const Eigen::Quaterniond qd = wq * q;
            e.ydot[Eigen::Index(b * POS + 3)] = 0.5 * qd.w(), e.ydot[Eigen::Index(b * POS + 4)] = 0.5 * qd.x();
            e.ydot[Eigen::Index(b * POS + 5)] = 0.5 * qd.y(), e.ydot[Eigen::Index(b * POS + 6)] = 0.5 * qd.z();
        }
        e.ydot.segment(Eigen::Index(n_ * POS), Eigen::Index(n_ * 6)) = e.a;
        e.ydot[e.ydot.size() - 2] = e.power;
        e.ydot[e.ydot.size() - 1] = e.dissipation;
        return e;
    }

    bool step(const State& s, double t, double h, State& out, double& err) {
        static const double c[7] = {0, 1.0 / 5, 3.0 / 10, 4.0 / 5, 8.0 / 9, 1, 1};
        static const double A[7][6] = {{0, 0, 0, 0, 0, 0},
                                       {1.0 / 5, 0, 0, 0, 0, 0},
                                       {3.0 / 40, 9.0 / 40, 0, 0, 0, 0},
                                       {44.0 / 45, -56.0 / 15, 32.0 / 9, 0, 0, 0},
                                       {19372.0 / 6561, -25360.0 / 2187, 64448.0 / 6561, -212.0 / 729, 0, 0},
                                       {9017.0 / 3168, -355.0 / 33, 46732.0 / 5247, 49.0 / 176, -5103.0 / 18656, 0},
                                       {35.0 / 384, 0, 500.0 / 1113, 125.0 / 192, -2187.0 / 6784, 11.0 / 84}};
        static const double b5[7] = {35.0 / 384, 0, 500.0 / 1113, 125.0 / 192, -2187.0 / 6784, 11.0 / 84, 0};
        static const double b4[7] = {5179.0 / 57600, 0, 7571.0 / 16695, 393.0 / 640, -92097.0 / 339200, 187.0 / 2100, 1.0 / 40};
        const Eigen::VectorXd y0 = pack(s);
        std::vector<Eigen::VectorXd> k(7);
        for (int i = 0; i < 7; ++i) {
            Eigen::VectorXd y = y0;
            for (int j = 0; j < i; ++j) y += h * A[i][j] * k[size_t(j)];
            const State si = unpack(y, n_);
            Eval ei = evaluate(si, t + c[i] * h);
            if (!ei.ok) return false;
            k[size_t(i)] = ei.ydot;
        }
        Eigen::VectorXd y5 = y0, y4 = y0;
        for (int i = 0; i < 7; ++i) y5 += h * b5[i] * k[size_t(i)], y4 += h * b4[i] * k[size_t(i)];
        double sum = 0;
        const Eigen::Index nState = y0.size() - 2;
        for (Eigen::Index i = 0; i < nState; ++i) {
            const double sc = DYN_ATOL + in_.rtol * std::max(std::abs(y0[i]), std::abs(y5[i]));
            const double r = (y5[i] - y4[i]) / sc;
            sum += r * r;
        }
        err = std::sqrt(sum / double(std::max<Eigen::Index>(1, nState)));
        out = unpack(y5, n_);
        return std::isfinite(err);
    }

    bool project(State& s, double t, bool first) {
        Eigen::MatrixXd M;
        Eigen::VectorXd bias;
        massAndBias(s, M, bias);
        const Eigen::LLT<Eigen::MatrixXd> llt(M);
        for (int it = 0; it < DYN_PROJECT_ITERATIONS; ++it) {
            const ConstraintState rs = constraints().residuals(s.poses);
            const ConstraintState cs = in_.drives.empty() ? ConstraintState{} : constraints().evaluate(s.poses, {});
            const size_t m = rs.rows.size(), nd = in_.drives.size();
            if (m + nd == 0) break;
            Eigen::MatrixXd J(Eigen::Index(m + nd), Eigen::Index(6 * n_));
            Eigen::VectorXd r(Eigen::Index(m + nd));
            for (size_t i = 0; i < m; ++i) {
                for (size_t j = 0; j < 6 * n_; ++j) J(Eigen::Index(i), Eigen::Index(j)) = rs.rows[i].J[j];
                r[Eigen::Index(i)] = rs.rows[i].residual;
            }
            for (size_t d = 0; d < nd; ++d) {
                const auto& co = cs.coordinates[driveCoord_[d]];
                for (size_t j = 0; j < 6 * n_; ++j) J(Eigen::Index(m + d), Eigen::Index(j)) = co.J[j];
                r[Eigen::Index(m + d)] = co.value - driveLaws_[d].q(t);
            }
            if (r.lpNorm<Eigen::Infinity>() <= DYN_PROJECT_TOL) break;
            const Eigen::MatrixXd MiJt = llt.solve(J.transpose());
            const Eigen::VectorXd dx = -MiJt * Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd>(J * MiJt).solve(r);
            if (!dx.allFinite()) return false;
            for (size_t b = 0; b < n_; ++b) {
                s.poses[b].t += dx.segment<3>(Eigen::Index(6 * b));
                s.poses[b].R = expRot(dx.segment<3>(Eigen::Index(6 * b + 3))) * s.poses[b].R;
            }
            if (it == DYN_PROJECT_ITERATIONS - 1) {
                const ConstraintState last = constraints().residuals(s.poses);
                double worst = 0;
                for (const auto& row : last.rows) worst = std::max(worst, std::abs(row.residual));
                if (worst > 1e3 * DYN_PROJECT_TOL) return false;
            }
        }
        const ConstraintState cs = constraints().evaluate(s.poses, twistsOf(s.u));
        const size_t m = cs.rows.size(), nd = in_.drives.size();
        std::vector<std::pair<size_t, double>> held;
        for (size_t d = 0; d < nd; ++d) held.push_back({driveCoord_[d], driveLaws_[d].d(t)});
        if (first)
            for (const auto& [k, v] : in_.initialRates) held.push_back({coordIndex_.at(k), v});
        if (m + held.size() == 0) return true;
        Eigen::MatrixXd J(Eigen::Index(m + held.size()), Eigen::Index(6 * n_));
        Eigen::VectorXd want = Eigen::VectorXd::Zero(J.rows());
        for (size_t i = 0; i < m; ++i)
            for (size_t j = 0; j < 6 * n_; ++j) J(Eigen::Index(i), Eigen::Index(j)) = cs.rows[i].J[j];
        for (size_t h = 0; h < held.size(); ++h) {
            for (size_t j = 0; j < 6 * n_; ++j) J(Eigen::Index(m + h), Eigen::Index(j)) = cs.coordinates[held[h].first].J[j];
            want[Eigen::Index(m + h)] = held[h].second;
        }
        const Eigen::MatrixXd MiJt = llt.solve(J.transpose());
        const Eigen::VectorXd du = -MiJt * Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd>(J * MiJt).solve(J * s.u - want);
        if (!du.allFinite()) return false;
        s.u += du;
        return true;
    }

    std::vector<double> eventValues(const State&, const Eval& e, double t) const {
        std::vector<double> v;
        for (const auto& c : e.cs.coordinates) {
            v.push_back(c.lo ? c.value - *c.lo + 1e-12 : 1);
            v.push_back(c.hi ? *c.hi - c.value + 1e-12 : 1);
        }
        for (size_t i = 0; i < stopLaws_.size(); ++i) {
            const auto& c = e.cs.coordinates[stopCoord_[i]];
            v.push_back(stopLaws_[i].at(t, c.value, c.rate) != 0 ? -1 : 1);
        }
        return v;
    }

    void describeEvent(Motion& out, size_t hit, double t) const {
        out.stopTime = t;
        const size_t nc = 2 * coordIndex_.size();
        if (hit < nc) {
            out.stop = Motion::Stop::Limit;
            for (const auto& [k, i] : coordIndex_)
                if (i == hit / 2) {
                    const auto h = k.rfind('#');
                    out.stopMate = k.substr(0, h), out.stopCoordinate = k.substr(h + 1);
                }
            return;
        }
        out.stop = Motion::Stop::Condition;
        const Stop& st = in_.stops[hit - nc];
        out.stopMate = st.mate, out.stopCoordinate = st.coordinate;
    }

    void warnRedundant(Motion& out, const Eval& e) {
        if (warnedRedundant_) return;
        warnedRedundant_ = true;
        std::vector<std::string> mates;
        for (size_t i : e.dependent) {
            const std::string m = i < e.cs.rows.size() ? e.cs.rows[i].mate : in_.drives[i - e.cs.rows.size()].mate;
            if (std::find(mates.begin(), mates.end(), m) == mates.end()) mates.push_back(m);
        }
        out.warnings.push_back(Error("DYN_REDUNDANT").with("ids", mates));
    }

    Frame frame(const State& s, const Eval& e, double t) const {
        Frame f;
        f.t = t;
        for (size_t b = 0; b < n_; ++b) {
            BodyFrame bf;
            bf.pose = s.poses[b];
            const Vec3 c = s.poses[b].R * in_.bodies[b].com;
            const Vec3 v = s.u.segment<3>(Eigen::Index(6 * b)), w = s.u.segment<3>(Eigen::Index(6 * b + 3));
            const Vec3 a = e.a.segment<3>(Eigen::Index(6 * b)), al = e.a.segment<3>(Eigen::Index(6 * b + 3));
            bf.comVelocity = v + w.cross(c);
            bf.comAcceleration = a + al.cross(c) + w.cross(w.cross(c));
            bf.angularVelocity = w;
            bf.angularAcceleration = al;
            f.bodies.push_back(bf);
        }
        for (const auto& c : e.cs.coordinates) {
            double acc = -c.gamma;
            for (size_t j = 0; j < c.J.size(); ++j) acc += c.J[j] * e.a[Eigen::Index(j)];
            f.coordinates.push_back({c.mate, c.name, c.turn, c.value, c.rate, acc});
        }
        std::map<std::string, ReactionFrame> rx;
        for (size_t i = 0; i < e.cs.rows.size(); ++i) {
            auto& r = rx[e.cs.rows[i].mate];
            r.mate = e.cs.rows[i].mate;
            const double l = e.lambda[Eigen::Index(i)];
            for (size_t b = 0; b < n_; ++b) {
                Vec3 F, T;
                bool any = false;
                for (int k = 0; k < 3; ++k) {
                    F[k] = -e.cs.rows[i].J[6 * b + size_t(k)] * l;
                    T[k] = -e.cs.rows[i].J[6 * b + 3 + size_t(k)] * l;
                    any = any || e.cs.rows[i].J[6 * b + size_t(k)] != 0 || e.cs.rows[i].J[6 * b + 3 + size_t(k)] != 0;
                }
                if (!any) continue;
                const auto [it, fresh] = r.onBody.try_emplace(in_.bodies[b].id, Vec3::Zero(), Vec3::Zero());
                it->second.first += F, it->second.second += T;
            }
        }
        for (auto& [k, r] : rx) f.reactions.push_back(std::move(r));
        for (size_t d = 0; d < in_.drives.size(); ++d) f.drives.push_back({e.driveForce[d], e.driveForce[d] * e.cs.coordinates[driveCoord_[d]].rate});
        f.springs = e.springForce;
        Eigen::MatrixXd M;
        Eigen::VectorXd bias;
        massAndBias(s, M, bias);
        f.energy.kinetic = 0.5 * s.u.dot(M * s.u);
        for (size_t b = 0; b < n_; ++b) f.energy.gravity -= in_.bodies[b].mass * in_.gravity.dot(s.poses[b].R * in_.bodies[b].com + s.poses[b].t);
        f.energy.springs = e.springEnergy;
        f.energy.work = s.work;
        f.energy.dissipated = s.dissipated;
        return f;
    }

    Motion finish(Motion& out, double scale) const {
        out.energyResidual = scale > 0 ? out.energyResidual / scale : 0;
        if (out.energyResidual > DYN_ENERGY_TOL) out.warnings.push_back(Error("DYN_ENERGY").with("actual", out.energyResidual));
        return std::move(out);
    }
};

}

Result<bool> validate(const Input& in) {
    if (!in.constraints) return Error("DYN_BAD_LOAD").with("detail", std::string("constraints"));
    Sim sim(in);
    return sim.prepare();
}

Result<Motion> simulate(const Input& in, const std::function<void(double)>& progress, const Cancel* cancel) {
    if (!in.constraints) return Error("DYN_BAD_LOAD").with("detail", std::string("constraints"));
    Sim sim(in);
    if (auto v = sim.prepare(); !v) return v.error();
    return sim.run(progress, cancel);
}

}
