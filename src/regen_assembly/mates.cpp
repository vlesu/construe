// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "regen/inactive.h"
#include "regen/assembly_model.h"
#include "regen/part_queries.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_measure.h"

#include <Eigen/Dense>
#include <Eigen/Geometry>

#include <algorithm>

namespace construe::regen {

namespace mate_detail {

void MateSystem::worldPrim(const Ref& r, int ui, const D* x, int off, V& p, V& w) const {
    if (ui < 0) {
        p = vec(r.prim.p), w = vec(r.prim.w);
        return;
    }
    const Unknown& u = unk[size_t(ui)];
    const Vec3 p0 = u.base.R * r.prim.p, w0 = u.base.R * r.prim.w;
    if (!u.free) {
        p = vec(p0 + u.base.t), w = vec(w0);
        return;
    }
    const V wv{x[off + 3] / D(L), x[off + 4] / D(L), x[off + 5] / D(L)};
    p = add(rotate(wv, vec(p0)), V{x[off], x[off + 1], x[off + 2]});
    w = rotate(wv, vec(w0));
}

V MateSystem::worldDual(int ui, const V& local, const D* x, int off, bool dir) const {
    if (ui < 0) return local;
    const Unknown& u = unk[size_t(ui)];
    V r0;
    for (int i = 0; i < 3; ++i) r0[size_t(i)] = local[0] * D(u.base.R(i, 0)) + local[1] * D(u.base.R(i, 1)) + local[2] * D(u.base.R(i, 2));
    if (!u.free) return dir ? r0 : add(r0, vec(u.base.t));
    const V wv{x[off + 3] / D(L), x[off + 4] / D(L), x[off + 5] / D(L)};
    const V r = rotate(wv, r0);
    return dir ? r : add(r, V{x[off], x[off + 1], x[off + 2]});
}

Vec3 MateSystem::startDir(const Ref& rf, int ui) const { return ui < 0 ? rf.prim.w : Vec3(unk[size_t(ui)].base.R * rf.prim.w); }

Vec3 MateSystem::startPoint(const Ref& rf, int ui) const { return ui < 0 ? rf.prim.p : Vec3(unk[size_t(ui)].base.apply(rf.prim.p)); }

Vec3 MateSystem::bboxCenter(const std::string& top) const {
    BBox3 bb;
    bb.setEmpty();
    for (const auto& e : st.instances)
        if (e.state && (e.path == top || e.path.rfind(top + "/", 0) == 0))
            for (const auto& b : e.state->bodies) {
                extendPlaced(bb, kernel::measure(k).bbox(b.shape), e.world);
            }
    return bb.isEmpty() ? Vec3::Zero() : Vec3(bb.center());
}

void MateSystem::moveStart(int ui, const Motion3& m) {
    Unknown& u = unk[size_t(ui)];
    u.base = m * u.base;
    if (u.first >= 0)
        for (int i = 0; i < 3; ++i) sys.x0[size_t(u.first + i)] = u.base.t[i];
}

namespace {

class MateResidual final : public solver::ExternalFn {
public:
    explicit MateResidual(std::shared_ptr<const MateFn> fn) : fn_(std::move(fn)) {}
    int inputs() const override { return fn_->n; }
    int outputs() const override { return 1; }
    bool evaluate(const double* in, double* out, double* jac) const override {
        out[0] = fn_->value(in);
        if (jac) fn_->gradient(in, jac);
        return true;
    }

private:
    std::shared_ptr<const MateFn> fn_;
};

}

solver::EquationsResult solveMateSystem(const MateEquations& s) {
    solver::Equations eq;
    eq.setLength(s.L);
    eq.setSkipDiagnosis(s.skipDiagnosis);
    for (size_t i = 0; i < s.x0.size(); ++i) eq.addParam(s.x0[i], i < s.fixed.size() && s.fixed[i]);
    for (const auto& e : s.equations) {
        std::vector<solver::Term> in;
        in.reserve(e.params.size());
        for (int p : e.params) in.push_back(eq.param(p));
        auto out = eq.external(std::make_shared<const MateResidual>(e.fn), in);
        if (!out) {
            solver::EquationsResult bad;
            bad.status = solver::EquationsStatus::NotConverged;
            bad.x = s.x0;
            return bad;
        }
        if (e.ineq) (void)eq.addInequality(e.owner, (*out)[0]);
        else (void)eq.addEquation(e.owner, (*out)[0], e.aux);
    }
    return eq.solve();
}

}

using namespace mate_detail;

void solveMates(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                AssemblyState& st, const std::optional<std::pair<std::string, Motion3>>& drag, std::map<std::string, double>* residuals,
                const MateSolveOptions& opts) {
    solveMatesInspect(k, asmEl, vars, units, st, drag, residuals, opts, nullptr);
}

void mate_detail::solveMatesInspect(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                       AssemblyState& st, const std::optional<std::pair<std::string, Motion3>>& drag, std::map<std::string, double>* residuals,
                       const MateSolveOptions& opts, const std::function<void(MateSystem&)>* inspect) {
    const bool check = residuals != nullptr;
    std::map<std::string, std::map<std::string, double>> prevCoords;
    for (const auto& ms : st.mates)
        if (!ms.coordinates.empty()) prevCoords[ms.id] = ms.coordinates;
    for (const auto& [id, c] : st.nestedCoordinates) prevCoords[id] = c;
    st.mates.clear();
    st.dof = 0;
    st.flexUnits.clear();
    st.systemMates.clear();
    st.kinematicPairs.clear();
    auto flexNode = [&](const InstanceEntry& e) {
        return e.depth == 0 && e.flex && !e.suppressed && !e.error && !opts.rigid.count(e.path);
    };
    bool hasFlex = false;
    for (const auto& e : st.instances) hasFlex = hasFlex || flexNode(e);
    const bool hasDrives = std::any_of(asmEl.features().begin(), asmEl.features().end(),
                                       [](const auto& f) { return f->type() == doc::FeatureType::Drive && !f->suppressed(); });
    if (asmEl.mates().empty() && !hasFlex && !hasDrives) return;
    BBox3 all;
    all.setEmpty();
    for (const auto& e : st.instances)
        if (e.state)
            for (const auto& b : e.state->bodies) {
                extendPlaced(all, kernel::measure(k).bbox(b.shape), e.world);
            }
    const double L = all.isEmpty() ? 1.0 : std::max(1.0, all.diagonal().norm());
    MateSystem S(k, st, opts);
    S.L = L;
    S.check = check;
    auto& unk = S.unk;
    auto& unkOf = S.unkOf;
    auto unknownFor = [&](const std::string& top) {
        auto it = unkOf.find(top);
        if (it != unkOf.end()) return it->second;
        const auto* e = st.find(top);
        Unknown u;
        u.path = top;
        u.base = e->world;
        if (drag && drag->first == top) u.base = drag->second;
        u.free = !e->fixed && !opts.still.count(top);
        unk.push_back(u);
        return unkOf[top] = int(unk.size() - 1);
    };
    auto& rms = S.rms;
    auto initSide = [&](RM& r) {
        auto wOf = [&](const Ref& rf, int ui) { return ui < 0 ? rf.prim.w : Vec3(unk[size_t(ui)].base.R * rf.prim.w); };
        const double c = std::clamp(wOf(r.a, r.ia).normalized().dot(wOf(r.b, r.ib).normalized()), -1.0, 1.0);
        const bool planes = r.a.prim.kind == Prim::Kind::Plane && r.b.prim.kind == Prim::Kind::Plane;
        r.side = std::abs(c) < MATE_SIDE_EPS ? (planes ? -1.0 : 1.0) : (c > 0 ? 1.0 : -1.0);
        if (r.m->type() == "angle") {
            const double phi = std::acos(c);
            const std::string& br = r.m->angleBranch();
            r.theta = br == "direct"       ? r.value
                      : br == "supplement" ? PI - r.value
                      : std::abs(phi - r.value) <= std::abs(phi - (PI - r.value)) ? r.value
                                                                                 : PI - r.value;
            r.angleParallel = r.theta <= ANGLE_PARALLEL_EPS || r.theta >= PI - ANGLE_PARALLEL_EPS;
        }
    };
    const std::set<std::string> inactive = inactiveObjects(asmEl, st);
    for (const auto& m0 : asmEl.mates()) {
        MateStatus ms{m0.id(), {}, {}};
        if (m0.suppressed() || inactive.count(m0.id())) {
            st.mates.push_back(ms);
            continue;
        }
        const doc::Mate* orig = nullptr;
        if (auto dv = kinematicDerived(m0)) {
            S.pathMates.push_back(*dv);
            orig = &m0;
        } else if ((m0.type() == "distance" || m0.type() == "angle") && opts.drives.count(m0.id() + "#value")) {
            doc::Mate dv = m0;
            dv.type() = "free";
            dv.value().reset();
            S.pathMates.push_back(dv);
            orig = &m0;
        }
        const doc::Mate& m = orig ? S.pathMates.back() : m0;
        std::map<std::string, RM::Limit> limits;
        if (m0.limits()) {
            bool bad = false;
            for (auto it = m0.limits()->begin(); it != m0.limits()->end() && !bad; ++it) {
                const bool turn = it.key() == "angle" || it.key() == "angle2" || it.key() == "angle3" || (m0.type() == "angle" && it.key() == "value");
                RM::Limit lim;
                for (int side = 0; side < 2 && !bad; ++side) {
                    const Json& v = it.value()[size_t(side)];
                    if (!v.is_string()) continue;
                    auto q = expr::evaluateField(v.get<std::string>(), turn ? expr::Expected(expr::ANGLE) : expr::Expected(expr::LENGTH), vars.env(), units);
                    if (!q) {
                        ms.error = q.error();
                        bad = true;
                        break;
                    }
                    (side == 0 ? lim.lo : lim.hi) = q->value;
                }
                if (!bad && lim.lo && lim.hi && *lim.lo > *lim.hi) {
                    ms.error = Error("ASM_MATE_LIMITS").with("id", m0.id()).with("coordinate", it.key());
                    bad = true;
                }
                limits[it.key()] = lim;
            }
            if (bad) {
                st.mates.push_back(ms);
                continue;
            }
        }
        std::optional<Error> err;
        const auto sides = mateSides(m);
        auto a = m.type() == "cam" ? resolveCamRef(k, st, sides[0], err, &opts.rigid) : resolveRef(k, st, sides[0], err, &opts.rigid);
        auto b = a ? resolveRef(k, st, sides[1], err, &opts.rigid) : std::nullopt;
        std::optional<Ref> c;
        if (a && b && !sides[2].empty()) c = resolveRef(k, st, sides[2], err, &opts.rigid);
        if (!a || !b || (!sides[2].empty() && !c)) {
            ms.error = err ? *err : Error("ASM_MATE_REF_LOST").with("ref", !a ? sides[0] : !b ? sides[1] : sides[2]);
            ms.error->with("id", m.id());
            st.mates.push_back(ms);
            continue;
        }
        const doc::Mate* mp = &m;
        if (m.type() == "path") {
            int bad = 0;
            const auto mode = pathCurveMode(a->prim, b->prim, bad);
            if (!mode) {
                ms.error = Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", m.refs()[size_t(bad)]);
                st.mates.push_back(ms);
                continue;
            }
            S.pathMates.push_back(m);
            S.pathMates.back().type() = "coincident";
            S.pathMates.back().refModes() = {*mode, "axis"};
            mp = &S.pathMates.back();
        }
        if (m.type() == "cam") {
            const bool point = b->prim.kind == Prim::Kind::Point && b->prim.surface == Prim::Surface::None;
            const bool roller = b->prim.surface == Prim::Surface::Cylinder || b->prim.surface == Prim::Surface::Circle;
            const bool flat = b->prim.kind == Prim::Kind::Plane && b->prim.surface == Prim::Surface::None;
            if (!point && !roller && !flat) {
                ms.error = Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", m.refs()[1]);
                st.mates.push_back(ms);
                continue;
            }
            S.pathMates.push_back(m);
            S.pathMates.back().type() = point ? "coincident" : "tangent";
            S.pathMates.back().refModes() = {"surface", "surface"};
            mp = &S.pathMates.back();
        }
        if (c && !c->top.empty() && c->top != a->top && c->top != b->top) {
            const auto* ce = st.find(c->top);
            if (!ce || (!ce->fixed && !opts.still.count(c->top))) {
                ms.error = Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", sides[2]);
                st.mates.push_back(ms);
                continue;
            }
        }
        if (!mateReadingSupported(mp->type(), a->prim, mp->refModes()[0], b->prim, mp->refModes()[1])) {
            const bool first = mateRefHasMode(mp->type(), a->prim) && mp->refModes()[0] == "surface";
            ms.error = Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", first ? m.refs()[0] : m.refs()[1]);
            st.mates.push_back(ms);
            continue;
        }
        RM r{mp, *a, *b};
        r.orig = orig;
        r.limits = limits;
        if (const auto pc = prevCoords.find(m0.id()); pc != prevCoords.end()) r.prevCoord = pc->second;
        if (c) {
            r.c = c;
            if (!c->top.empty()) r.ic = unknownFor(c->top);
        }
        r.general = generalPair(mp->type(), a->prim, mp->refModes()[0], b->prim, mp->refModes()[1]).general;
        if (!a->top.empty()) r.ia = unknownFor(a->top);
        if (!b->top.empty()) r.ib = unknownFor(b->top);
        if (m.value()) {
            auto q = expr::evaluateField(*m.value(), m.type() == "angle" ? expr::Expected(expr::ANGLE)
                                                   : m.type() == "gear" ? expr::Expected(expr::DIMLESS)
                                                                      : expr::Expected(expr::LENGTH),
                                         vars.env(), units);
            if (!q) {
                ms.error = q.error();
                st.mates.push_back(ms);
                continue;
            }
            r.value = q->value;
        }
        initSide(r);
        rms.push_back(r);
        st.mates.push_back(ms);
    }
    if (hasDrives) addDriveMates(S, asmEl, vars, units, unknownFor);
    auto& subMates = S.subMates;
    for (const auto& node : st.instances) {
        if (!flexNode(node)) continue;
        for (const auto& sm : node.flex->systemMates) {
            std::array<Ref, 2> rf;
            bool ok = true;
            for (int side = 0; side < 2 && ok; ++side) {
                const std::string lp = sm.leaf[size_t(side)].empty() ? node.path : node.path + "/" + sm.leaf[size_t(side)];
                const auto* le = st.find(lp);
                const std::string top = mateUnitOf(st, lp, &opts.rigid);
                const auto* ue = st.find(top);
                if (!le || !ue) {
                    ok = false;
                    break;
                }
                const Prim& p = sm.prim[size_t(side)];
                const Motion3 rel = inverse(ue->world) * le->world;
                Ref& x = rf[size_t(side)];
                x.top = top;
                x.prim = movedPrimitive(p, rel);
                x.leaf = lp;
                x.local = p;
            }
            std::optional<Ref> third;
            if (ok && sm.hasThird) {
                const std::string lp = sm.leafThird.empty() ? node.path : node.path + "/" + sm.leafThird;
                const auto* le = st.find(lp);
                const std::string top = mateUnitOf(st, lp, &opts.rigid);
                const auto* ue = st.find(top);
                if (le && ue) {
                    Ref x;
                    x.top = top;
                    x.prim = movedPrimitive(sm.primThird, inverse(ue->world) * le->world);
                    x.leaf = lp;
                    x.local = sm.primThird;
                    third = x;
                } else {
                    ok = false;
                }
            }
            if (!ok) continue;
            doc::Mate dm;
            dm.id() = node.path + "/" + sm.id;
            dm.type() = sm.type;
            dm.refModes() = sm.refModes;
            if (sm.side != 0) dm.side() = sm.side;
            dm.nonParallel() = sm.nonParallel;
            dm.contact() = sm.contact;
            dm.noRotation() = sm.noRotation;
            dm.angleBranch() = sm.angleBranch;
            dm.flip() = sm.flip;
            if (sm.ratioGiven) dm.value() = std::string("given");
            if (sm.type == "lock") {
                const Motion3 rel = inverse(st.find(rf[0].top)->world) * st.find(rf[1].top)->world;
                const Eigen::Quaterniond q(rel.R);
                dm.relative() = std::array<double, 7>{q.w(), q.x(), q.y(), q.z(), rel.t.x(), rel.t.y(), rel.t.z()};
            }
            subMates.push_back(dm);
            RM r{&subMates.back(), rf[0], rf[1]};
            if (!sm.kind.empty()) {
                doc::Mate om = dm;
                const auto colon = sm.kind.find(':');
                om.type() = sm.kind.substr(0, colon);
                om.kind() = colon == std::string::npos ? std::string() : sm.kind.substr(colon + 1);
                if (sm.angles) om.angles() = *sm.angles;
                subMates.push_back(om);
                r.orig = &subMates.back();
            }
            if (const auto pc = prevCoords.find(dm.id()); pc != prevCoords.end()) r.prevCoord = pc->second;
            if (sm.limits.is_object())
                for (auto it = sm.limits.begin(); it != sm.limits.end(); ++it) {
                    RM::Limit lim;
                    if (it.value()[0].is_number()) lim.lo = it.value()[0].get<double>();
                    if (it.value()[1].is_number()) lim.hi = it.value()[1].get<double>();
                    r.limits[it.key()] = lim;
                }
            r.ia = unknownFor(rf[0].top);
            r.ib = unknownFor(rf[1].top);
            r.value = sm.value;
            r.sub = true;
            if (third) {
                r.c = third;
                r.ic = unknownFor(third->top);
            }
            r.general = generalPair(dm.type(), rf[0].prim, dm.refModes()[0], rf[1].prim, dm.refModes()[1]).general;
            initSide(r);
            rms.push_back(r);
        }
    }
    auto& sys = S.sys;
    sys.L = L;
    for (auto& u : unk)
        if (u.free) {
            u.first = int(sys.x0.size());
            for (int i = 0; i < 3; ++i) sys.x0.push_back(u.base.t[i]);
            for (int i = 0; i < 3; ++i) sys.x0.push_back(0.0);
        }
    sys.fixed.assign(sys.x0.size(), false);
    if (opts.translationOnly)
        for (const auto& u : unk)
            if (u.free)
                for (int i = 3; i < 6; ++i) sys.fixed[size_t(u.first + i)] = true;
    selectBranches(S);
    shiftCoaxialStart(S);
    startDistance(S);
    startAngular(S);
    startCsys(S);
    startCoincident(S);
    addEquations(S);
    startCoordinates(S);
    if (!check) addCoordinateEquations(S);
    if (check && inspect) {
        (*inspect)(S);
        return;
    }
    if (check) {
        for (const auto& eq : sys.equations) {
            std::vector<double> x;
            for (int pi : eq.params) x.push_back(sys.x0[size_t(pi)]);
            if (rms[size_t(eq.owner - 1)].sub) continue;
            double& r = (*residuals)[rms[size_t(eq.owner - 1)].m->id()];
            r = std::max(r, std::abs(eq.fn->value(x.data())));
        }
        return;
    }
    if (sys.equations.empty()) return;
    std::set<std::string> startBad;
    for (const auto& eq : sys.equations) {
        std::vector<double> x;
        for (int pi : eq.params) x.push_back(sys.x0[size_t(pi)]);
        const double v = eq.fn->value(x.data());
        if (eq.ineq ? v < -MATE_TOL / L : std::abs(v) > MATE_TOL / L) startBad.insert(rms[size_t(eq.owner - 1)].m->id());
    }
    solver::EquationsResult res;
    if (opts.pull) res = pullSolve(S, *opts.pull);
    else res = solveMateSystem(sys);
    if (!opts.pull && !check && (res.status == solver::EquationsStatus::NotConverged || res.status == solver::EquationsStatus::Conflict)) {
        for (int t = 0; t < MATE_SHAKE_TRIES; ++t) {
            MateEquations sh = sys;
            sh.skipDiagnosis = true;
            bool moved = false;
            for (size_t i = 0; i < unk.size(); ++i) {
                const Unknown& u = unk[i];
                if (!u.free) continue;
                const int ax = int((size_t(t) + i) % 3);
                const double sign = t < 3 ? 1.0 : -1.0;
                if (sh.fixed[size_t(u.first + 3 + ax)]) continue;
                sh.x0[size_t(u.first + 3 + ax)] += sign * MATE_SHAKE_ANGLE * L;
                moved = true;
            }
            if (!moved) break;
            const solver::EquationsResult tr = solveMateSystem(sh);
            if (tr.status != solver::EquationsStatus::Converged && tr.status != solver::EquationsStatus::Redundant) continue;
            MateEquations fin = sys;
            fin.x0 = tr.x;
            const solver::EquationsResult fr = solveMateSystem(fin);
            if (fr.status == solver::EquationsStatus::Converged || fr.status == solver::EquationsStatus::Redundant) {
                res = fr;
                break;
            }
        }
    }
    st.dof = res.dof;
    std::vector<int> fpar;
    for (size_t p = 0; p < sys.x0.size(); ++p)
        if (!sys.fixed[p]) fpar.push_back(int(p));
    std::vector<int> colOf(sys.x0.size(), -1);
    for (size_t c = 0; c < fpar.size(); ++c) colOf[size_t(fpar[c])] = int(c);
    Eigen::MatrixXd nullZ;
    {
        const Eigen::Index n = Eigen::Index(fpar.size());
        Eigen::MatrixXd J = Eigen::MatrixXd::Zero(Eigen::Index(sys.equations.size()), n);
        for (size_t e = 0; e < sys.equations.size(); ++e) {
            const auto& eq = sys.equations[e];
            if (eq.ineq) continue;
            std::vector<double> xe, g(eq.params.size());
            for (int p : eq.params) xe.push_back(res.x[size_t(p)]);
            eq.fn->gradient(xe.data(), g.data());
            for (size_t j = 0; j < eq.params.size(); ++j)
                if (const int c = colOf[size_t(eq.params[j])]; c >= 0) J(Eigen::Index(e), c) += g[j];
        }
        if (n > 0) {
            Eigen::JacobiSVD<Eigen::MatrixXd> svd(J, Eigen::ComputeFullV);
            const auto& sv = svd.singularValues();
            const double thr = PULL_NULL_TOL * std::max(1.0, sv.size() ? sv[0] : 0.0);
            Eigen::Index rank = 0;
            for (Eigen::Index i = 0; i < sv.size(); ++i) rank += sv[i] > thr;
            nullZ = svd.matrixV().rightCols(n - rank);
        }
    }
    if (nullZ.cols() > 0 && int(fpar.size()) > 0) {
        std::vector<int> rows;
        for (const auto& u : unk)
            if (u.free)
                for (int i = 0; i < 6; ++i)
                    if (const int c = colOf[size_t(u.first + i)]; c >= 0) rows.push_back(c);
        if (rows.size() < fpar.size()) {
            Eigen::MatrixXd B(Eigen::Index(rows.size()), nullZ.cols());
            for (size_t r = 0; r < rows.size(); ++r) B.row(Eigen::Index(r)) = nullZ.row(rows[r]);
            int d = 0;
            if (B.rows() > 0) {
                Eigen::JacobiSVD<Eigen::MatrixXd> svd(B);
                for (Eigen::Index i = 0; i < svd.singularValues().size(); ++i) d += svd.singularValues()[i] > 1e-6;
            }
            st.dof = d;
        }
    }
    auto instanceDof = [&](const Unknown& u) {
        std::vector<int> rows;
        for (int i = 0; i < 6; ++i)
            if (const int c = colOf[size_t(u.first + i)]; c >= 0) rows.push_back(c);
        if (rows.empty() || nullZ.cols() == 0) return 0;
        Eigen::MatrixXd B(Eigen::Index(rows.size()), nullZ.cols());
        for (size_t r = 0; r < rows.size(); ++r) B.row(Eigen::Index(r)) = nullZ.row(rows[r]);
        Eigen::JacobiSVD<Eigen::MatrixXd> svd(B);
        int k = 0;
        for (Eigen::Index i = 0; i < svd.singularValues().size(); ++i) k += svd.singularValues()[i] > 1e-6;
        return k;
    };
    std::map<std::string, Motion3> moved;
    for (auto& u : unk) {
        Motion3 nm = u.base;
        if (u.free) {
            const Vec3 w(res.x[size_t(u.first + 3)] / L, res.x[size_t(u.first + 4)] / L, res.x[size_t(u.first + 5)] / L);
            const double th = w.norm();
            const Eigen::Matrix3d Rw = th > 0 ? Eigen::AngleAxisd(th, w / th).toRotationMatrix() : Eigen::Matrix3d::Identity();
            nm.R = Rw * u.base.R;
            nm.t = Vec3(res.x[size_t(u.first)], res.x[size_t(u.first + 1)], res.x[size_t(u.first + 2)]);
            if (auto* e = const_cast<InstanceEntry*>(st.find(u.path))) e->freeDof = instanceDof(u);
        } else if (auto* e = const_cast<InstanceEntry*>(st.find(u.path))) {
            e->freeDof = 0;
        }
        moved[u.path] = nm * inverse(st.find(u.path)->world);
    }
    std::map<std::string, Motion3> relBefore;
    for (const auto& u : unk)
        if (const std::string parent = refParent(u.path); !parent.empty())
            if (const auto* pe = st.find(parent)) relBefore[u.path] = inverse(pe->world) * st.find(u.path)->world;
    for (auto& e : st.instances)
        for (const std::string& p : refSelfAndAncestors(e.path))
            if (auto it = moved.find(p); it != moved.end()) {
                e.world = it->second * e.world;
                e.world.R = Eigen::Quaterniond(e.world.R).normalized().toRotationMatrix();
                break;
            }
    for (const auto& [path, r0] : relBefore) {
        auto* e = const_cast<InstanceEntry*>(st.find(path));
        const Motion3 r1 = inverse(st.find(refParent(path))->world) * e->world;
        if ((r1.t - r0.t).norm() > 1e-9 || Eigen::AngleAxisd(r0.R.transpose() * r1.R).angle() > 1e-9) e->formChanged = true;
    }
    finishCoordinates(S, res.x);
    auto idOf = [&](uint64_t owner) { return rms[size_t(owner - 1)].m->id(); };
    if (res.diagnosis) {
        for (const auto& g0 : res.diagnosis->groups) {
            solver::Group g = g0;
            if ((g.kind == solver::GroupKind::Conflicting || res.status == solver::EquationsStatus::Conflict) && !g.constraints.empty()) {
                const uint64_t last = *std::max_element(g0.constraints.begin(), g0.constraints.end());
                for (auto a : g0.arcs)
                    if (uint64_t(a) > last && std::find(g.constraints.begin(), g.constraints.end(), uint64_t(a)) == g.constraints.end())
                        g.constraints.push_back(uint64_t(a));
                std::sort(g.constraints.begin(), g.constraints.end());
            }
            std::vector<std::string> ids;
            for (auto c : g.constraints)
                if (!rms[size_t(c - 1)].sub) ids.push_back(idOf(c));
            std::string suggested;
            if (!res.diagnosis->suggestedRemoval.empty() && !rms[size_t(res.diagnosis->suggestedRemoval.front() - 1)].sub)
                suggested = idOf(res.diagnosis->suggestedRemoval.front());
            for (auto c : g.constraints)
                for (auto& ms : st.mates)
                    if (ms.id == idOf(c)) {
                        if (g.kind == solver::GroupKind::Conflicting || res.status == solver::EquationsStatus::Conflict)
                            ms.error = Error("ASM_MATE_CONFLICT").with("ids", ids).with("suggested", suggested);
                        else if (!ms.error) ms.warning = Error("ASM_MATE_REDUNDANT").with("ids", ids);
                    }
        }
    }
    if (res.status == solver::EquationsStatus::NotConverged) {
        bool placed = false;
        for (auto& ms : st.mates) placed = placed || (!ms.error && startBad.count(ms.id));
        for (auto& ms : st.mates)
            if (!ms.error && !ms.warning && (!placed || startBad.count(ms.id)))
                ms.error = Error("ASM_MATE_CONFLICT").with("ids", std::vector<std::string>{ms.id}).with("suggested", ms.id);
    }
    {
        static const std::set<std::string> kinematic = {"joint", "slot", "universal", "gear", "screw", "cam"};
        std::set<std::string> seen;
        for (const auto& r : rms) {
            if (r.sub) continue;
            const doc::Mate& dm = r.orig ? *r.orig : *r.m;
            if (!kinematic.count(dm.type()) || !seen.insert(dm.id()).second) continue;
            if (const auto* ms = st.mate(dm.id()); !ms || ms->error) continue;
            KinematicPair kp;
            kp.mate = dm.id(), kp.type = dm.type(), kp.kind = dm.type() == "joint" ? dm.kind() : std::string();
            const std::array<const Ref*, 2> refs{&r.a, &r.b};
            for (int i = 0; i < 2; ++i) {
                const Ref& ref = *refs[size_t(i)];
                const Motion3 W = ref.leaf.empty() ? Motion3{} : (st.find(ref.leaf) ? st.find(ref.leaf)->world : Motion3{});
                kp.link[size_t(i)] = ref.leaf.empty() ? std::string() : topInstanceOf(ref.leaf);
                kp.primKind[size_t(i)] = ref.local.kind;
                kp.point[size_t(i)] = W.apply(ref.local.p);
                kp.dir[size_t(i)] = W.applyDir(ref.local.w);
                kp.radius[size_t(i)] = ref.local.gear ? ref.local.gear->d / 2 : ref.local.R;
                if (ref.local.gear) {
                    kp.teeth[size_t(i)] = ref.local.gear->form == "worm" ? ref.local.gear->starts : ref.local.gear->teeth;
                    kp.form[size_t(i)] = ref.local.gear->form;
                } else if (ref.local.teeth > 0) {
                    kp.teeth[size_t(i)] = ref.local.teeth;
                }
            }
            st.kinematicPairs.push_back(std::move(kp));
        }
    }
    for (const auto& u : unk)
        if (const auto* e = st.find(u.path); u.free && e && e->freeDof > 0) st.flexUnits.push_back(u.path);
    if (st.flexUnits.empty()) return;
    for (const auto& e : st.instances)
        if (e.depth == 0 && e.freeDof < 0 && !e.fixed && !e.suppressed && !e.error && e.connection.empty() && e.frame.empty() &&
            e.pattern.empty() && std::find(st.flexUnits.begin(), st.flexUnits.end(), e.path) == st.flexUnits.end())
            st.flexUnits.push_back(e.path);
    for (const auto& r : rms) {
        if (!r.sub)
            if (const auto* ms = st.mate(r.m->id()); !ms || ms->error) continue;
        SystemMate sm{r.m->id(), r.m->type(), {r.a.leaf, r.b.leaf}, {r.a.local, r.b.local}, r.value};
        if (r.c) {
            sm.hasThird = true;
            sm.leafThird = r.c->leaf;
            sm.primThird = r.c->local;
        }
        sm.refModes = r.m->refModes();
        sm.side = r.sigma != 0 && (r.m->type() == "distance" || r.m->type() == "tangent") ? int(r.sigma) : 0;
        sm.nonParallel = r.m->nonParallel();
        sm.contact = r.m->contact();
        sm.noRotation = r.m->noRotation();
        sm.angleBranch = r.m->angleBranch();
        sm.flip = r.m->flip();
        sm.ratioGiven = r.m->type() == "gear" && r.m->value().has_value();
        if (r.orig) sm.kind = r.orig->type() + ":" + r.orig->kind();
        for (const auto& [name, lim] : r.limits)
            sm.limits[name] = Json::array({lim.lo ? Json(*lim.lo) : Json(nullptr), lim.hi ? Json(*lim.hi) : Json(nullptr)});
        if (r.orig && r.orig->angles()) sm.angles = r.orig->angles();
        st.systemMates.push_back(sm);
    }
}

std::pair<Vec3, Vec3> orthoPair(const Vec3& n) {
    int i = 0;
    if (std::abs(n.y()) < std::abs(n[i])) i = 1;
    if (std::abs(n.z()) < std::abs(n[i])) i = 2;
    const Vec3 e = Vec3::Unit(i);
    const Vec3 u = n.cross(e).normalized();
    return {u, n.cross(u)};
}

const MateRefModes MATE_AXIS_MODES{"axis", "axis"};

MatePrimitive movedPrimitive(const MatePrimitive& p, const Motion3& m) {
    MatePrimitive q = p;
    q.p = m.apply(p.p);
    q.w = m.applyDir(p.w).normalized();
    if (p.frame) q.x = m.applyDir(p.x).normalized();
    if (p.freeform) q.freeform = std::make_shared<const MateFreeform>(MateFreeform{p.freeform->eval, m * p.freeform->place});
    return q;
}

std::array<std::string, 2> mateSidePair(const std::string& type, const std::vector<std::string>& refs) {
    auto at = [&](size_t i) { return i < refs.size() ? refs[i] : std::string(); };
    return type == "width" ? std::array<std::string, 2>{at(0), at(2)} : std::array<std::string, 2>{at(0), at(1)};
}

}
