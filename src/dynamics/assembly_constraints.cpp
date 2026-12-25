// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "dynamics/dynamics.h"

#include "regen_assembly/motion.h"

#include <Eigen/Dense>

#include <algorithm>
#include <map>

namespace construe::dynamics {

namespace {

class AssemblyConstraints final : public Constraints {
public:
    AssemblyConstraints(const kernel::Kernel& k, const doc::Element& el, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                        const regen::AssemblyState& st, const std::vector<std::string>& bodies)
        : k_(k), el_(el), vars_(vars), units_(units), st0_(st), bodies_(bodies) {}

    ConstraintState evaluate(const std::vector<Pose>& poses, const std::vector<Twist>& twists) const override {
        regen::AssemblyState st = st0_;
        std::map<std::string, regen::BodyTwist> tw;
        for (size_t b = 0; b < bodies_.size(); ++b) {
            if (b < poses.size()) place(st, bodies_[b], poses[b]);
            if (b < twists.size()) tw[bodies_[b]] = {twists[b].v * 1e3, twists[b].w};
        }
        for (auto& ms : st.mates)
            if (const auto it = last_.find(ms.id); it != last_.end()) ms.coordinates = it->second;
        const auto cs = regen::constraintSystem(k_, el_, vars_, units_, st, tw);
        for (const auto& c : cs.coordinates) last_[c.mate][c.name] = c.value;
        return convert(cs, true);
    }

    ConstraintState residuals(const std::vector<Pose>& poses) const override {
        std::map<std::string, regen::Motion3> at;
        for (size_t b = 0; b < bodies_.size() && b < poses.size(); ++b) at[bodies_[b]] = {poses[b].R, poses[b].t * 1e3};
        ConstraintState cs = convert(regen::constraintSystem(k_, el_, vars_, units_, st0_, {}, at), false);
        cs.coordinates.clear();
        return cs;
    }

private:
    const kernel::Kernel& k_;
    const doc::Element& el_;
    const expr::VariableTable& vars_;
    expr::DocumentUnits units_;
    regen::AssemblyState st0_;
    std::vector<std::string> bodies_;
    mutable std::map<std::string, std::map<std::string, double>> last_;

    static void place(regen::AssemblyState& st, const std::string& top, const Pose& p) {
        const regen::InstanceEntry* e = st.find(top);
        if (!e) return;
        const regen::Motion3 to{p.R, p.t * 1e3};
        const regen::Motion3 delta = to * regen::inverse(e->world);
        for (auto& x : st.instances)
            if (x.path == top || x.path.rfind(top + "/", 0) == 0) x.world = delta * x.world;
    }

    ConstraintState convert(const regen::ConstraintSystem& cs, bool coords) const {
        const size_t n = bodies_.size(), nb = cs.bodies.size(), na = size_t(cs.extra);
        std::vector<int> to(nb, -1);
        for (size_t i = 0; i < nb; ++i) {
            const auto it = std::find(bodies_.begin(), bodies_.end(), cs.bodies[i]);
            if (it != bodies_.end()) to[i] = int(it - bodies_.begin());
        }
        auto bodyRow = [&](const std::vector<double>& J, double vScale, double wScale) {
            std::vector<double> out(6 * n, 0.0);
            for (size_t i = 0; i < nb; ++i) {
                if (to[i] < 0) continue;
                for (int k = 0; k < 3; ++k) {
                    out[size_t(to[i]) * 6 + size_t(k)] = J[i * 6 + size_t(k)] * vScale;
                    out[size_t(to[i]) * 6 + 3 + size_t(k)] = J[i * 6 + 3 + size_t(k)] * wScale;
                }
            }
            return out;
        };
        ConstraintState out;
        const size_t m = cs.rows.size();
        Eigen::MatrixXd P = Eigen::MatrixXd::Identity(Eigen::Index(m), Eigen::Index(m));
        if (na > 0 && m > 0) {
            Eigen::MatrixXd Ja = Eigen::MatrixXd::Zero(Eigen::Index(m), Eigen::Index(na));
            for (size_t i = 0; i < m; ++i)
                for (size_t a = 0; a < na; ++a) Ja(Eigen::Index(i), Eigen::Index(a)) = cs.rows[i].J[nb * 6 + a];
            P -= Ja * Ja.completeOrthogonalDecomposition().pseudoInverse();
        }
        std::vector<std::vector<double>> rows;
        for (const auto& r : cs.rows) rows.push_back(bodyRow(r.J, 1e3, 1.0));
        for (size_t i = 0; i < m; ++i) {
            ConstraintState::Row row;
            row.mate = cs.rows[i].mate;
            row.J.assign(6 * n, 0.0);
            for (size_t j = 0; j < m; ++j) {
                const double p = P(Eigen::Index(i), Eigen::Index(j));
                if (p == 0) continue;
                row.residual += p * cs.rows[j].residual;
                row.gamma += p * cs.rows[j].gamma;
                for (size_t c = 0; c < 6 * n; ++c) row.J[c] += p * rows[j][c];
            }
            out.rows.push_back(std::move(row));
        }
        if (!coords) return out;
        for (const auto& c : cs.coordinates) {
            ConstraintState::Coordinate co;
            co.mate = c.mate, co.name = c.name, co.turn = c.turn;
            const double s = c.turn ? 1.0 : 1e-3;
            co.value = c.value * s, co.rate = c.rate * s, co.gamma = c.gamma * s;
            co.J = bodyRow(c.J, 1e3 * s, s);
            if (c.lo) co.lo = *c.lo * s;
            if (c.hi) co.hi = *c.hi * s;
            out.coordinates.push_back(std::move(co));
        }
        return out;
    }
};

}

std::unique_ptr<Constraints> assemblyConstraints(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                                 const expr::DocumentUnits& units, const regen::AssemblyState& st, const std::vector<std::string>& bodies) {
    return std::make_unique<AssemblyConstraints>(k, asmEl, vars, units, st, bodies);
}

}
