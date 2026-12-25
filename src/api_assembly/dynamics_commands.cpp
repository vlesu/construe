// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_assembly/motion.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "api_assembly/assembly_session.h"
#include "elastic/elastic.h"
#include "regen/part_queries.h"
#include "regen_assembly/assembly_solve.h"
#include "solutions/solutions.h"

#include <Eigen/Eigenvalues>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace construe::api_assembly {

using namespace construe::api;

namespace {

const char* const DYNAMICS_THEME = "api_assembly.dynamics";

struct DynamicsCache : ThemeData {
    std::map<std::string, std::pair<uint64_t, std::shared_ptr<const DynamicsResult>>> byStudy;
};

DynamicsCache& cacheOf(Session& s) {
    return static_cast<DynamicsCache&>(ThemeHost(s).themeData(DYNAMICS_THEME, [] { return std::make_unique<DynamicsCache>(); }));
}

const doc::MotionStudy* studyOf(const doc::Element& el, const std::string& id) {
    for (const auto& m : el.motions())
        if (m.id() == id) return &m;
    return nullptr;
}

std::string instanceOf(const std::string& ref) {
    std::string out;
    size_t at = 0;
    while (at < ref.size() && ref[at] == 'i') {
        const size_t slash = ref.find('/', at);
        const std::string seg = ref.substr(at, slash == std::string::npos ? std::string::npos : slash - at);
        if (seg.size() < 2 || !std::all_of(seg.begin() + 1, seg.end(), ::isdigit)) break;
        out += (out.empty() ? "" : "/") + seg;
        if (slash == std::string::npos) break;
        at = slash + 1;
    }
    return out;
}

struct BodyMass {
    std::string unit;
    double mass = 0, volume = 0;
    Vec3 com = Vec3::Zero();
    Eigen::Matrix3d inertia = Eigen::Matrix3d::Zero();
    bool missing = false;
    std::string material;
    regen::Motion3 world;
};

std::vector<BodyMass> bodyMasses(const AssemblySession& self, const regen::AssemblyState& a, const std::vector<std::string>& bodies) {
    std::vector<BodyMass> out(bodies.size());
    std::map<std::string, size_t> index;
    for (size_t b = 0; b < bodies.size(); ++b) {
        out[b].unit = bodies[b];
        index[bodies[b]] = b;
        if (const auto* e = a.find(bodies[b])) out[b].world = e->world;
    }
    struct Piece {
        double rho;
        kernel::MassProperties mp;
    };
    std::vector<std::vector<Piece>> pieces(bodies.size());
    for (const auto& em : self.entryMasses(a)) {
        const auto it = index.find(regen::mateUnitOf(a, em.entry->path));
        if (it == index.end()) continue;
        BodyMass& bm = out[it->second];
        if (!em.material) bm.missing = true;
        else if (bm.material.empty()) bm.material = (*em.material).value("name", std::string());
        pieces[it->second].push_back({em.density, em.mp});
    }
    for (size_t b = 0; b < bodies.size(); ++b) {
        BodyMass& bm = out[b];
        double m = 0;
        Vec3 c = Vec3::Zero();
        for (const auto& p : pieces[b]) {
            m += p.rho * p.mp.volume;
            c += p.rho * p.mp.volume * Vec3(p.mp.centroid);
            bm.volume += p.mp.volume;
        }
        if (m <= 0) continue;
        bm.com = c / m;
        for (const auto& p : pieces[b]) {
            const Vec3 d = Vec3(p.mp.centroid) - bm.com;
            bm.inertia += p.rho * (p.mp.inertia + p.mp.volume * (d.squaredNorm() * Eigen::Matrix3d::Identity() - d * d.transpose()));
        }
        bm.inertia *= 1e-9;
        bm.mass = m * 1e-9;
    }
    return out;
}

void applyManual(BodyMass& bm, const Json& dyn) {
    if (!dyn.contains("masses") || !dyn["masses"].contains(bm.unit)) return;
    const Json& mm = dyn["masses"][bm.unit];
    const double M = mm["mass"].get<double>();
    if (mm.contains("moments")) {
        const Eigen::Matrix3d R = bm.world.R;
        const Eigen::Vector3d d(mm["moments"][0].get<double>(), mm["moments"][1].get<double>(), mm["moments"][2].get<double>());
        bm.inertia = R * Eigen::Matrix3d(d.asDiagonal()) * R.transpose() * 1e6;
    } else if (bm.mass > 0) {
        bm.inertia *= M / bm.mass;
    }
    if (bm.mass <= 0) bm.com = bm.world.t;
    bm.mass = M;
    bm.missing = false;
}

}

Result<std::vector<DynamicsMass>> MotionApi::massTable(const std::string& id) const {
    AssemblySession self(s_);
    if (auto st = self.requireAssembly(); !st) return st.error();
    const doc::MotionStudy* m = studyOf(self.doc().active(), id);
    if (!m) return notFound(id);
    self.runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
    const auto a = self.assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const auto vars = regen::documentVariables(self.doc(), &self.links_, self.selfPath());
    const auto cs = regen::constraintSystem(self.k_, self.doc().active(), vars, self.units(), *a, {});
    const Json dyn = m->def().value("dynamics", Json::object());
    std::vector<DynamicsMass> out;
    for (BodyMass bm : bodyMasses(self, *a, cs.bodies)) {
        const bool manual = dyn.contains("masses") && dyn["masses"].contains(bm.unit);
        applyManual(bm, dyn);
        DynamicsMass row;
        row.instance = bm.unit;
        if (const auto* e = a->find(bm.unit)) row.name = e->name;
        row.material = bm.material;
        row.manual = manual;
        if (!bm.missing) {
            row.mass = bm.mass;
            row.com = bm.com;
            const Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> es(bm.inertia * 1e-6);
            for (int i = 0; i < 3; ++i) row.moments[size_t(i)] = es.eigenvalues()[i];
        }
        out.push_back(row);
    }
    return out;
}

Result<std::shared_ptr<const DynamicsResult>> MotionApi::solveDynamics(const std::string& id, const std::function<void(double)>& progress,
                                                                       const std::function<bool()>& cancelled) {
    AssemblySession self(s_);
    if (auto st = self.requireAssembly(); !st) return st.error();
    const doc::MotionStudy* m = studyOf(self.doc().active(), id);
    if (!m) return notFound(id);
    self.runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
    const auto a = self.assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const doc::Element& el = self.doc().active();
    const auto vars = regen::documentVariables(self.doc(), &self.links_, self.selfPath());
    const expr::Env env = vars.env();
    const auto units = self.units();
    const Json dyn = m->def().value("dynamics", Json::object());
    const auto cs0 = regen::constraintSystem(self.k_, el, vars, units, *a, {});
    auto res = std::make_shared<DynamicsResult>();
    res->bodies = cs0.bodies;
    dynamics::Input in;
    std::vector<std::string> noMass;
    std::map<std::string, size_t> bodyIndex;
    for (BodyMass bm : bodyMasses(self, *a, cs0.bodies)) {
        applyManual(bm, dyn);
        if (bm.missing || bm.mass <= 0) {
            noMass.push_back(bm.unit);
            continue;
        }
        dynamics::Body b;
        b.id = bm.unit;
        b.mass = bm.mass;
        const Eigen::Matrix3d R = bm.world.R;
        b.com = R.transpose() * (bm.com - bm.world.t) * 1e-3;
        b.inertia = R.transpose() * bm.inertia * R * 1e-6;
        if (!(b.inertia.determinant() > 0)) b.inertia += Eigen::Matrix3d::Identity() * std::max(1e-12, b.inertia.trace() * 1e-6);
        b.start = {R, bm.world.t * 1e-3};
        bodyIndex[b.id] = in.bodies.size();
        in.bodies.push_back(b);
    }
    if (!noMass.empty()) return Error("ASM_DYN_NO_MASS").with("ids", noMass);
    std::vector<std::string> ids;
    for (const auto& b : in.bodies) ids.push_back(b.id);
    const auto constraints = dynamics::assemblyConstraints(self.k_, el, vars, units, *a, ids);
    in.constraints = constraints.get();
    in.env = &env;
    in.angleUnit = units.angle;
    in.duration = m->def().value("duration", 1.0);
    in.fps = m->def().value("fps", regen::MOTION_DEFAULT_FPS);
    Vec3 gdir(0, 0, -1);
    double g = dynamics::DYN_GRAVITY;
    if (dyn.contains("gravity")) {
        const Json& gj = dyn["gravity"];
        if (gj.contains("dir")) gdir = Vec3(gj["dir"][0].get<double>(), gj["dir"][1].get<double>(), gj["dir"][2].get<double>());
        if (gj.contains("value")) {
            auto q = expr::evaluateField(gj["value"].get<std::string>(), expr::Expected(expr::Dim{1, 0, 0, -2}), env, units);
            if (!q) return Error("ASM_DYN_BAD_LOAD").with("detail", std::string("gravity")).with("cause", q.error().code);
            g = q->value * 1e-3;
        }
        if (gj.value("off", false)) g = 0;
    }
    in.gravity = gdir.norm() > 0 ? Vec3(gdir.normalized() * g) : Vec3::Zero();
    auto pointOf = [&](const std::string& ref, std::string& body, Vec3& p) -> bool {
        const auto prim = regen::worldMatePrimitive(self.k_, *a, ref);
        if (!prim) return false;
        const std::string inst = instanceOf(ref);
        const std::string unit = inst.empty() ? std::string() : regen::mateUnitOf(*a, inst);
        const auto it = bodyIndex.find(unit);
        if (it == bodyIndex.end()) {
            body.clear();
            p = prim->p * 1e-3;
            return true;
        }
        body = unit;
        const auto& st = in.bodies[it->second].start;
        p = st.R.transpose() * (prim->p * 1e-3 - st.t);
        return true;
    };
    struct MatePlace {
        std::string body;
        Vec3 p, w;
    };
    auto mateOn = [&](const std::string& mateId) -> std::optional<MatePlace> {
        std::optional<MatePlace> out;
        for (const auto& mt : el.mates()) {
            if (mt.id() != mateId) continue;
            for (const auto& ref : mt.refs()) {
                const auto prim = regen::worldMatePrimitive(self.k_, *a, ref);
                const std::string inst = instanceOf(ref);
                if (!prim || inst.empty()) continue;
                const std::string unit = regen::mateUnitOf(*a, inst);
                const auto it = bodyIndex.find(unit);
                if (it == bodyIndex.end() || (out && out->body > unit)) continue;
                const auto& st = in.bodies[it->second].start;
                out = MatePlace{unit, st.R.transpose() * (prim->p * 1e-3 - st.t), st.R.transpose() * prim->w};
            }
        }
        return out;
    };
    auto lawOf = [](const Json& j) {
        dynamics::Law l;
        const std::string law = j.value("law", std::string("constant"));
        if (law == "table") {
            l.kind = dynamics::Law::Kind::Table;
            if (const auto pts = j.find("points"); pts != j.end())
                for (const Json& p : *pts) l.table.push_back({p[0].get<double>(), p[1].get<double>()});
        } else {
            l.kind = dynamics::Law::Kind::Expression;
            l.expression = j.value("value", std::string("0"));
        }
        return l;
    };
    size_t index = 0;
    for (const Json& lj : dyn.value("loads", Json::array())) {
        dynamics::Load ld;
        ld.law = lawOf(lj);
        if (lj.value("kind", std::string()) == "point") {
            ld.kind = dynamics::Load::Kind::Point;
            if (!pointOf(lj.value("point", std::string()), ld.body, ld.point) || ld.body.empty())
                return Error("ASM_DYN_BAD_LOAD").with("index", double(index)).with("detail", std::string("point"));
            if (lj.contains("dir")) ld.direction = Vec3(lj["dir"][0].get<double>(), lj["dir"][1].get<double>(), lj["dir"][2].get<double>());
            ld.bodyFixed = lj.value("bodyFixed", false);
            if (ld.bodyFixed) ld.direction = in.bodies[bodyIndex.at(ld.body)].start.R.transpose() * ld.direction;
            api_assembly::DynamicsGlyph gl;
            gl.kind = api_assembly::DynamicsGlyph::Kind::Load;
            gl.bodyA = ld.body;
            gl.a = ld.point;
            gl.dir = ld.direction;
            gl.bodyFixed = ld.bodyFixed;
            res->glyphs.push_back(gl);
        } else {
            ld.mate = lj.value("mate", std::string());
            ld.coordinate = lj.value("coord", std::string());
        }
        in.loads.push_back(ld);
        ++index;
    }
    for (const Json& fj : dyn.value("friction", Json::array())) {
        dynamics::Friction fr;
        fr.mate = fj.value("mate", std::string());
        fr.coordinate = fj.value("coord", std::string());
        fr.mu = fj.value("mu", 0.0);
        fr.muStatic = fj.value("muStatic", 0.0);
        fr.viscous = fj.value("viscous", 0.0);
        fr.constant = fj.value("constant", 0.0);
        fr.radius = fj.value("radius", 0.0) * 1e-3;
        in.friction.push_back(fr);
    }
    index = 0;
    for (const Json& sj : dyn.value("springs", Json::array())) {
        dynamics::Spring sp;
        sp.k = sj.value("k", 0.0);
        sp.damping = sj.value("damping", 0.0);
        sp.preload = sj.value("preload", 0.0);
        const std::string mode = sj.value("mode", std::string());
        sp.mode = mode == "compression" ? dynamics::Spring::Mode::Compression : mode == "tension" ? dynamics::Spring::Mode::Tension : dynamics::Spring::Mode::Both;
        if (sj.value("kind", std::string()) == "torsion") {
            sp.kind = dynamics::Spring::Kind::Torsion;
            sp.mate = sj.value("mate", std::string());
            sp.coordinate = sj.value("coord", std::string());
            if (sj.contains("free")) sp.free = sj["free"].get<double>();
        } else {
            const Json refs = sj.value("refs", Json::array());
            if (refs.size() != 2 || !pointOf(refs[0].get<std::string>(), sp.bodyA, sp.pointA) || !pointOf(refs[1].get<std::string>(), sp.bodyB, sp.pointB))
                return Error("ASM_DYN_BAD_LOAD").with("index", double(index)).with("detail", std::string("spring"));
            if (sj.contains("free")) sp.free = sj["free"].get<double>() * 1e-3;
            if (sj.contains("part")) {
                const auto* e = a->find(sj["part"].get<std::string>());
                const Json* mat = e ? self.entryMaterial(*a, *e) : nullptr;
                if (!e || !e->state || e->state->springs.empty() || !mat)
                    return Error("ASM_DYN_BAD_LOAD").with("index", double(index)).with("detail", std::string("part"));
                const auto& se = e->state->springs.front();
                auto c = elastic::calculate({elastic::Kind::Compression, se.wire, 2 * se.radius, se.turns},
                                            {(*mat).value("name", std::string()), (*mat)["youngModulus"].get<double>(), (*mat)["poisson"].get<double>(), 0});
                if (!c) return Error("ASM_DYN_BAD_LOAD").with("index", double(index)).with("detail", std::string("part")).with("cause", c.error().code);
                if (!sj.contains("k")) sp.k = c->c * 1e3;
                if (!sj.contains("free") && !sj.contains("preload")) sp.free = se.pitch * se.turns * 1e-3;
            }
        }
        api_assembly::DynamicsGlyph gl;
        if (sp.kind == dynamics::Spring::Kind::Torsion) {
            gl.kind = api_assembly::DynamicsGlyph::Kind::Torsion;
            if (const auto mp = mateOn(sp.mate)) {
                gl.bodyA = mp->body;
                gl.a = mp->p;
                gl.dir = mp->w;
            }
        } else {
            gl.bodyA = sp.bodyA;
            gl.a = sp.pointA;
            gl.bodyB = sp.bodyB;
            gl.b = sp.pointB;
        }
        res->glyphs.push_back(gl);
        in.springs.push_back(sp);
        res->springs.push_back("spring" + std::to_string(index + 1));
        ++index;
    }
    const Json initial = dyn.value("initial", Json::object());
    for (auto it = initial.begin(); it != initial.end(); ++it) in.initialRates[it.key()] = it.value().get<double>();
    for (const Json& sj : dyn.value("stops", Json::array()))
        in.stops.push_back({sj.value("mate", std::string()), sj.value("coord", std::string()), sj.value("expr", std::string())});
    if (dyn.contains("solver")) {
        in.rtol = dyn["solver"].value("rtol", dynamics::DYN_RTOL);
        in.maxStep = dyn["solver"].value("maxStep", 0.0);
    }
    std::vector<Error> driveErrors;
    for (const auto& d : regen::motionDrives(*m, driveErrors)) {
        if (d.mate.empty()) return Error("ASM_DYN_BAD_LOAD").with("detail", std::string("driveAxis"));
        const regen::ConstraintSystem::Coordinate* co = nullptr;
        for (const auto& c : cs0.coordinates)
            if (c.mate == d.mate && (d.coordinate.empty() || c.name == d.coordinate) && !co) co = &c;
        if (!co) return Error("ASM_DYN_BAD_LOAD").with("detail", std::string("drive")).with("mate", d.mate);
        dynamics::Drive dr;
        dr.mate = d.mate;
        dr.coordinate = co->name;
        const bool turn = co->turn;
        const double q0 = co->value, T = in.duration;
        dr.law.kind = dynamics::Law::Kind::Function;
        const regen::MotionDrive dd = d;
        dr.law.function = [dd, q0, turn, T, &vars, units](double t) {
            const auto v = regen::motionDriveValue(dd, t, q0, turn, T, vars, units);
            return v ? (turn ? *v : *v * 1e-3) : (turn ? q0 : q0 * 1e-3);
        };
        in.drives.push_back(dr);
        res->drives.push_back(dr.mate + "#" + dr.coordinate);
    }
    for (const auto& mt : el.mates())
        if (const auto mp = mateOn(mt.id())) res->matePoints[mt.id()] = {mp->body, mp->p};
    const Cancel* cancel = nullptr;
    Cancel own;
    if (cancelled) cancel = &own;
    auto pr = [&](double f) {
        if (progress) progress(f);
        if (cancelled && cancelled()) own.requested = true;
    };
    auto r = dynamics::simulate(in, pr, cancel);
    if (!r) {
        Error e = r.error();
        if (e.code == "DYN_NO_MASS") {
            const std::string* body = e.stringParam("id");
            return Error("ASM_DYN_NO_MASS").with("ids", std::vector<std::string>{body ? *body : std::string()});
        }
        e.with("source", e.code);
        e.code = "ASM_DYN_BAD_LOAD";
        return e;
    }
    if (r->stop == dynamics::Motion::Stop::Cancelled) return Error("API_CANCELLED");
    res->motion = std::move(*r);
    if (res->motion.stop == dynamics::Motion::Stop::Jam) res->error = Error("ASM_DYN_JAM").with("t", res->motion.stopTime);
    if (res->motion.stop == dynamics::Motion::Stop::MinStep) res->error = Error("ASM_DYN_MIN_STEP").with("t", res->motion.stopTime);
    cacheOf(s_).byStudy[id] = {self.document().revision, res};
    return std::shared_ptr<const DynamicsResult>(res);
}

std::shared_ptr<const DynamicsResult> MotionApi::dynamicsResult(const std::string& id) const {
    AssemblySession self(s_);
    auto& c = cacheOf(s_).byStudy;
    const auto it = c.find(id);
    if (it == c.end() || it->second.first != self.document().revision) return nullptr;
    return it->second.second;
}

Result<std::string> MotionApi::dynamicsCsv(const std::string& id, const std::vector<std::string>& columns) const {
    const auto r = dynamicsResult(id);
    if (!r) return Error("API_STATE_UNAVAILABLE");
    using Get = std::function<double(const dynamics::Frame&)>;
    auto column = [&](const std::string& c) -> std::optional<Get> {
        if (c == "t") return Get([](const dynamics::Frame& f) { return f.t; });
        const auto dot = c.rfind('.');
        if (dot == std::string::npos) return std::nullopt;
        const std::string head = c.substr(0, dot), q = c.substr(dot + 1);
        if (head == "energy") {
            static const std::map<std::string, double dynamics::Energy::*> E = {{"kinetic", &dynamics::Energy::kinetic},
                                                                              {"gravity", &dynamics::Energy::gravity},
                                                                              {"springs", &dynamics::Energy::springs},
                                                                              {"work", &dynamics::Energy::work},
                                                                              {"dissipated", &dynamics::Energy::dissipated}};
            const auto it = E.find(q);
            if (it == E.end()) return std::nullopt;
            const auto p = it->second;
            return Get([p](const dynamics::Frame& f) { return f.energy.*p; });
        }
        if (const auto b = std::find(r->bodies.begin(), r->bodies.end(), head); b != r->bodies.end()) {
            const size_t i = size_t(b - r->bodies.begin());
            static const std::map<std::string, std::pair<int, int>> B = {{"x", {0, 0}}, {"y", {0, 1}}, {"z", {0, 2}}, {"vx", {1, 0}}, {"vy", {1, 1}},
                                                                         {"vz", {1, 2}}, {"ax", {2, 0}}, {"ay", {2, 1}}, {"az", {2, 2}}, {"wx", {3, 0}},
                                                                         {"wy", {3, 1}}, {"wz", {3, 2}}};
            const auto it = B.find(q);
            if (it == B.end()) return std::nullopt;
            const auto [what, k] = it->second;
            return Get([i, what = what, k = k](const dynamics::Frame& f) {
                const auto& bf = f.bodies[i];
                const Vec3 v = what == 0 ? bf.pose.t : what == 1 ? bf.comVelocity : what == 2 ? bf.comAcceleration : bf.angularVelocity;
                return v[k];
            });
        }
        if (const auto hash = head.find('#'); hash != std::string::npos && (q == "q" || q == "v" || q == "a")) {
            const std::string mate = head.substr(0, hash), name = head.substr(hash + 1);
            return Get([mate, name, q](const dynamics::Frame& f) {
                for (const auto& co : f.coordinates)
                    if (co.mate == mate && co.name == name) return q == "q" ? co.q : q == "v" ? co.v : co.a;
                return 0.0;
            });
        }
        if (const auto d = std::find(r->drives.begin(), r->drives.end(), head); d != r->drives.end() && (q == "force" || q == "power")) {
            const size_t i = size_t(d - r->drives.begin());
            return Get([i, q](const dynamics::Frame& f) { return q == "force" ? f.drives[i].first : f.drives[i].second; });
        }
        if (const auto s = std::find(r->springs.begin(), r->springs.end(), head); s != r->springs.end() && q == "force") {
            const size_t i = size_t(s - r->springs.begin());
            return Get([i](const dynamics::Frame& f) { return f.springs[i]; });
        }
        static const std::set<std::string> R = {"Fx", "Fy", "Fz", "F", "Mx", "My", "Mz"};
        if (R.count(q)) {
            return Get([head, q](const dynamics::Frame& f) {
                for (const auto& rx : f.reactions)
                    if (rx.mate == head && !rx.onBody.empty()) {
                        const auto& [F, M] = rx.onBody.rbegin()->second;
                        if (q == "F") return F.norm();
                        const Vec3& v = q[0] == 'F' ? F : M;
                        return v[q[1] - 'x'];
                    }
                return 0.0;
            });
        }
        return std::nullopt;
    };
    std::vector<Get> gets;
    for (const auto& c : columns) {
        auto g = column(c);
        if (!g) return invalidDefinition("unknown column " + c);
        gets.push_back(*g);
    }
    std::ostringstream os;
    os.precision(12);
    for (size_t i = 0; i < columns.size(); ++i) os << (i ? "," : "") << columns[i];
    os << "\n";
    for (const auto& f : r->motion.frames) {
        for (size_t i = 0; i < gets.size(); ++i) os << (i ? "," : "") << gets[i](f);
        os << "\n";
    }
    return os.str();
}

}
