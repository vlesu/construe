// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/motion.h"
#include "base_geom/constants.h"
#include "regen_assembly/assembly_solve.h"
#include "regen/part_model.h"
#include "expr/expression.h"
#include "kernel/kernel.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>
#include <set>

namespace construe::regen {

namespace {

bool turnCoordinate(const doc::Mate& m, const std::string& c) {
    return c == "angle" || c == "angle2" || c == "angle3" || (m.type() == "angle" && c == "value");
}

const doc::Mate* findMate(const doc::Element& el, const std::string& id) {
    for (const auto& m : el.mates())
        if (m.id() == id) return &m;
    return nullptr;
}

std::string mainCoordinate(const doc::Mate& m) {
    auto c = doc::mateCoordinates(m.type(), m.kind());
    if (m.type() == "gear" || m.type() == "screw") return "angle";
    return c.empty() ? std::string() : c.front();
}

double scaleOf(const AssemblyState& st, const kernel::Kernel& k) {
    BBox3 all;
    all.setEmpty();
    for (const auto& e : st.instances)
        if (e.state)
            for (const auto& b : e.state->bodies) extendPlaced(all, kernel::measure(k).bbox(b.shape), e.world);
    return all.isEmpty() ? 1.0 : std::max(1.0, all.diagonal().norm());
}

double movement(const AssemblyState& a, const AssemblyState& b, double L) {
    double m = 0;
    for (const auto& e : a.instances) {
        const auto* f = b.find(e.path);
        if (!f) continue;
        m = std::max(m, (f->world.t - e.world.t).norm() + L * Eigen::AngleAxisd(e.world.R.transpose() * f->world.R).angle());
    }
    return m;
}

std::map<std::string, Motion3> placementsOf(const AssemblyState& st) {
    std::map<std::string, Motion3> p;
    for (const auto& e : st.instances) p[e.path] = e.world;
    return p;
}

Motion3 interpolate(const Motion3& a, const Motion3& b, double s) {
    Motion3 r;
    r.t = a.t + (b.t - a.t) * s;
    r.R = Eigen::Quaterniond(a.R).slerp(s, Eigen::Quaterniond(b.R)).toRotationMatrix();
    return r;
}

Motion3 keyPlacement(const Json& v) {
    Motion3 m;
    m.R = Eigen::Quaterniond(v[0].get<double>(), v[1].get<double>(), v[2].get<double>(), v[3].get<double>()).normalized().toRotationMatrix();
    m.t = Vec3(v[4].get<double>(), v[5].get<double>(), v[6].get<double>());
    return m;
}

}

std::vector<MotionDrive> motionDrives(const doc::MotionStudy& study, std::vector<Error>& errors) {
    std::vector<MotionDrive> out;
    const Json& def = study.def();
    if (!def.contains("drives")) return out;
    std::set<std::string> seen;
    int axisIndex = 0;
    for (const Json& j : def["drives"]) {
        MotionDrive d;
        d.mate = j.value("mate", std::string());
        d.coordinate = j.value("coord", std::string());
        if (j.contains("axis")) {
            d.axis = {j["axis"][0].get<std::string>(), j["axis"][1].get<std::string>()};
            d.mate = study.id() + "-axis" + std::to_string(++axisIndex);
            d.coordinate = "angle";
        }
        d.law = j.value("law", std::string());
        d.unit = j.value("unit", std::string());
        d.start = j.value("start", 0.0);
        d.hasEnd = j.contains("end");
        d.end = j.value("end", d.start);
        if (j.contains("points"))
            for (const Json& p : j["points"]) d.points.push_back({p[0].get<double>(), p[1].get<double>()});
        d.smooth = j.value("smooth", false);
        d.expression = j.value("expression", std::string());
        d.bounce = j.value("bounce", false);
        d.repeat = j.value("repeat", false);
        const std::string key = d.mate + "#" + d.coordinate;
        if (!seen.insert(key).second) {
            errors.push_back(Error("MOTION_DRIVE_DUPLICATE").with("id", study.id()).with("mate", d.mate));
            continue;
        }
        out.push_back(d);
    }
    return out;
}

CollisionSettings motionCollisionSettings(const doc::MotionStudy& study) {
    CollisionSettings cs;
    const Json& def = study.def();
    if (!def.contains("collisions")) return cs;
    const Json& c = def["collisions"];
    cs.off = c.value("off", false);
    if (c.contains("only"))
        for (const Json& p : c["only"]) cs.only.push_back(p.get<std::string>());
    if (c.contains("excluded"))
        for (const Json& p : c["excluded"]) cs.excluded.push_back({p[0].get<std::string>(), p[1].get<std::string>()});
    return cs;
}

Result<double> motionDriveValue(const MotionDrive& d, double t, double q0, bool turn, double duration, const expr::VariableTable& vars,
                                const expr::DocumentUnits& units) {
    double t0 = 0, P = duration;
    if (d.law == "table" && !d.points.empty()) t0 = d.points.front()[0], P = d.points.back()[0] - t0;
    else if (d.bounce) P = duration / 2;
    double tau = t;
    if (P > 0 && (d.bounce || d.repeat)) {
        const double rel = t - t0;
        if (d.bounce) {
            const double m = std::fmod(std::max(0.0, rel), 2 * P);
            tau = t0 + (m <= P ? m : 2 * P - m);
        } else if (rel > P) {
            tau = t0 + std::fmod(rel, P);
        }
    }
    if (d.law == "speed") {
        double k = 1;
        if (d.unit == "rpm") k = 2 * PI / 60;
        else if (d.unit == "deg/s") k = PI / 180;
        if ((d.unit == "mm/s") == turn || d.unit.empty()) return Error("MOTION_DRIVE_UNIT").with("mate", d.mate).with("unit", d.unit);
        const double v0 = d.start * k, v1 = (d.hasEnd ? d.end : d.start) * k, T = std::max(1e-12, d.bounce ? P : duration);
        return q0 + v0 * tau + (v1 - v0) * tau * tau / (2 * T);
    }
    if (d.law == "table") {
        if (d.points.empty()) return Error("MOTION_DRIVE_LAW").with("mate", d.mate);
        const double k = turn ? PI / 180 : 1.0;
        const auto& p = d.points;
        if (tau <= p.front()[0] || p.size() == 1) return p.front()[1] * k;
        if (tau >= p.back()[0]) return p.back()[1] * k;
        size_t i = 0;
        while (i + 2 < p.size() && tau > p[i + 1][0]) ++i;
        const double s = (tau - p[i][0]) / std::max(1e-12, p[i + 1][0] - p[i][0]);
        if (!d.smooth) return (p[i][1] + (p[i + 1][1] - p[i][1]) * s) * k;
        const double y0 = p[i == 0 ? 0 : i - 1][1], y1 = p[i][1], y2 = p[i + 1][1], y3 = p[std::min(p.size() - 1, i + 2)][1];
        const double s2 = s * s, s3 = s2 * s;
        return k * 0.5 * (2 * y1 + (-y0 + y2) * s + (2 * y0 - 5 * y1 + 4 * y2 - y3) * s2 + (-y0 + 3 * y1 - 3 * y2 + y3) * s3);
    }
    if (d.law == "expression") {
        const expr::Env base = vars.env();
        const double tv = tau;
        expr::Env env([base, tv](const std::string& name) -> expr::EnvValue {
            if (name == "t") return Result<expr::Quantity>(expr::Quantity{tv, expr::DIMLESS});
            return base(name);
        }, base.functions);
        auto q = expr::evaluateField(d.expression, turn ? expr::Expected(expr::ANGLE) : expr::Expected(expr::LENGTH), env, units);
        if (!q) return q.error();
        return q->value;
    }
    return Error("MOTION_DRIVE_LAW").with("mate", d.mate);
}

MotionKeyState motionKeysAt(const doc::MotionStudy& study, double t) {
    MotionKeyState ks;
    const Json& def = study.def();
    if (!def.contains("keys")) return ks;
    std::vector<const Json*> keys;
    for (const Json& k : def["keys"]) keys.push_back(&k);
    std::sort(keys.begin(), keys.end(), [](const Json* a, const Json* b) { return a->value("t", 0.0) < b->value("t", 0.0); });
    auto around = [&](const char* field, const std::string& sub, const Json*& a, const Json*& b, double& s) {
        a = b = nullptr;
        for (const Json* k : keys) {
            if (!k->contains(field) || (!sub.empty() && !(*k)[field].contains(sub))) continue;
            if (k->value("t", 0.0) <= t) a = k;
            else if (!b) b = k;
        }
        if (!a) a = b, b = nullptr;
        s = a && b ? (t - a->value("t", 0.0)) / std::max(1e-12, b->value("t", 0.0) - a->value("t", 0.0)) : 0.0;
    };
    const Json *a, *b;
    double s;
    around("camera", "", a, b, s);
    if (a) {
        for (size_t i = 0; i < 9; ++i) {
            const double va = (*a)["camera"][i].get<double>();
            ks.camera.push_back(b ? va + ((*b)["camera"][i].get<double>() - va) * s : va);
        }
    }
    around("explode", "", a, b, s);
    if (a) ks.explode = b ? (*a)["explode"].get<double>() + ((*b)["explode"].get<double>() - (*a)["explode"].get<double>()) * s : (*a)["explode"].get<double>();
    std::set<std::string> paths, opaque, placed;
    for (const Json* k : keys) {
        if (k->contains("visibility"))
            for (auto it = (*k)["visibility"].begin(); it != (*k)["visibility"].end(); ++it) paths.insert(it.key());
        if (k->contains("opacity"))
            for (auto it = (*k)["opacity"].begin(); it != (*k)["opacity"].end(); ++it) opaque.insert(it.key());
        if (k->contains("placements"))
            for (auto it = (*k)["placements"].begin(); it != (*k)["placements"].end(); ++it) placed.insert(it.key());
    }
    for (const auto& p : paths) {
        const Json* last = nullptr;
        for (const Json* k : keys)
            if (k->value("t", 0.0) <= t && k->contains("visibility") && (*k)["visibility"].contains(p)) last = k;
        if (last) ks.visibility[p] = (*last)["visibility"][p].get<bool>();
    }
    for (const auto& p : opaque) {
        around("opacity", p, a, b, s);
        if (a) ks.opacity[p] = b ? (*a)["opacity"][p].get<double>() + ((*b)["opacity"][p].get<double>() - (*a)["opacity"][p].get<double>()) * s : (*a)["opacity"][p].get<double>();
    }
    for (const auto& p : placed) {
        around("placements", p, a, b, s);
        if (a) ks.placements[p] = b ? interpolate(keyPlacement((*a)["placements"][p]), keyPlacement((*b)["placements"][p]), s) : keyPlacement((*a)["placements"][p]);
    }
    return ks;
}

namespace {

doc::Element withServiceMates(const doc::Element& asmEl, const std::vector<MotionDrive>& drives) {
    doc::Element el = asmEl;
    for (const auto& d : drives) {
        if (d.axis[0].empty()) continue;
        doc::Mate m;
        m.id() = d.mate;
        m.name() = d.mate;
        m.type() = "joint";
        m.kind() = "cylindrical";
        m.refs() = {d.axis[0], d.axis[1]};
        el.mates().push_back(m);
    }
    return el;
}

bool conflict(const AssemblyState& st) {
    for (const auto& ms : st.mates)
        if (ms.error && ms.error->code == "ASM_MATE_CONFLICT") return true;
    return false;
}

struct Solver {
    const kernel::Kernel& k;
    const doc::Element& el;
    const expr::VariableTable& vars;
    const expr::DocumentUnits& units;
    double L = 1;
    const MotionOptions* o = nullptr;
    mutable std::map<std::string, AssemblyState> nestedStates;
    bool solveNested(AssemblyState& st, const std::string& top, const std::map<std::string, double>& drives) const {
        const auto* te = st.find(top);
        if (!te || !o || !o->nested) return false;
        const NestedAssembly na = o->nested(top);
        if (!na.element || !na.vars) return false;
        AssemblyState sub;
        if (auto it = nestedStates.find(top); it != nestedStates.end()) sub.mates = it->second.mates;
        Motion3 inv;
        inv.R = te->world.R.transpose();
        inv.t = -(inv.R * te->world.t);
        const std::string prefix = top + "/";
        for (const auto& e : st.instances) {
            if (e.path.rfind(prefix, 0) != 0) continue;
            InstanceEntry c = e;
            c.path = e.path.substr(prefix.size());
            c.depth = e.depth - 1;
            c.world = inv * e.world;
            sub.instances.push_back(c);
        }
        MateSolveOptions mo;
        mo.drives = drives;
        solveMates(k, *na.element, *na.vars, na.units, sub, std::nullopt, nullptr, mo);
        if (conflict(sub)) return false;
        for (auto& e : st.instances)
            if (e.path.rfind(prefix, 0) == 0)
                if (const auto* c = sub.find(e.path.substr(prefix.size()))) e.world = te->world * c->world;
        nestedStates[top] = std::move(sub);
        return true;
    }
    std::optional<double> nestedCoordinate(AssemblyState& st, const std::string& path, const std::string& name) const {
        const auto slash = path.find('/');
        if (slash == std::string::npos || !solveNested(st, path.substr(0, slash), {})) return std::nullopt;
        const auto& sub = nestedStates.at(path.substr(0, slash));
        const auto* ms = sub.mate(path.substr(slash + 1));
        if (!ms) return std::nullopt;
        const auto c = ms->coordinates.find(name);
        return c == ms->coordinates.end() ? std::nullopt : std::optional<double>(c->second);
    }
    bool solve(AssemblyState& st, const std::map<std::string, double>& drives) const {
        std::map<std::string, double> own;
        std::map<std::string, std::map<std::string, double>> nested;
        for (const auto& [key, v] : drives) {
            const auto slash = key.find('/'), hash = key.find('#');
            if (slash != std::string::npos && slash < hash)
                if (const auto* e = st.find(key.substr(0, slash)); e && !e->flex && e->kind == "assembly") {
                    nested[key.substr(0, slash)][key.substr(slash + 1)] = v;
                    continue;
                }
            own[key] = v;
        }
        for (const auto& [top, d] : nested)
            if (!solveNested(st, top, d)) return false;
        MateSolveOptions mo;
        mo.drives = own;
        solveMates(k, el, vars, units, st, std::nullopt, nullptr, mo);
        return !conflict(st);
    }
};

}

MotionResult solveMotion(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                         const AssemblyState& st0, const doc::MotionStudy& study, const MotionOptions& o) {
    MotionResult res;
    std::vector<MotionDrive> drives = motionDrives(study, res.driveErrors);
    const doc::Element el = withServiceMates(asmEl, drives);
    const CollisionSettings cs = motionCollisionSettings(study);
    const double duration = study.def().value("duration", 1.0);
    const int fps = study.def().value("fps", MOTION_DEFAULT_FPS);
    AssemblyState st = st0;
    Solver S{k, el, vars, units, scaleOf(st0, k), &o};
    S.solve(st, {});
    struct Active {
        MotionDrive d;
        std::string key;
        bool turn = false;
        double q0 = 0;
        std::optional<double> lo, hi;
    };
    std::vector<Active> act;
    for (const auto& d : drives) {
        if (d.mate.find('/') != std::string::npos) {
            const std::string coord = d.coordinate.empty() ? std::string("angle") : d.coordinate;
            std::optional<double> q0;
            if (const auto it = st.nestedCoordinates.find(d.mate); it != st.nestedCoordinates.end()) {
                if (const auto c = it->second.find(coord); c != it->second.end()) q0 = c->second;
            } else {
                q0 = S.nestedCoordinate(st, d.mate, coord);
            }
            if (!q0) {
                res.driveErrors.push_back(Error("MOTION_DRIVE_MATE").with("id", study.id()).with("mate", d.mate));
                continue;
            }
            bool turn = coord == "angle" || coord == "angle2" || coord == "angle3";
            if (o.nested) {
                const auto slash = d.mate.find('/');
                if (const NestedAssembly na = o.nested(d.mate.substr(0, slash)); na.element)
                    if (const doc::Mate* nm = findMate(*na.element, d.mate.substr(slash + 1))) turn = turnCoordinate(*nm, coord);
            }
            Active a{d, d.mate + "#" + coord, turn, *q0, {}, {}};
            a.d.coordinate = coord;
            act.push_back(a);
            continue;
        }
        const doc::Mate* m = findMate(el, d.mate);
        const std::string coord = d.coordinate.empty() && m ? mainCoordinate(*m) : d.coordinate;
        const MateStatus* ms = st.mate(d.mate);
        if (!m || m->suppressed() || !ms || ms->error) {
            res.driveErrors.push_back(Error("MOTION_DRIVE_MATE").with("id", study.id()).with("mate", d.mate));
            continue;
        }
        const auto c = ms->coordinates.find(coord);
        if (c == ms->coordinates.end()) {
            res.driveErrors.push_back(Error("MOTION_DRIVE_COORD").with("id", study.id()).with("mate", d.mate).with("coordinate", coord));
            continue;
        }
        Active a{d, d.mate + "#" + coord, turnCoordinate(*m, coord), c->second, {}, {}};
        a.d.coordinate = coord;
        if (m->limits() && m->limits()->contains(coord)) {
            const Json& lim = (*m->limits())[coord];
            for (int side = 0; side < 2; ++side)
                if (lim[size_t(side)].is_string())
                    if (auto q = expr::evaluateField(lim[size_t(side)].get<std::string>(), a.turn ? expr::Expected(expr::ANGLE) : expr::Expected(expr::LENGTH),
                                                     vars.env(), units))
                        (side == 0 ? a.lo : a.hi) = q->value;
        }
        if (auto v0 = motionDriveValue(a.d, 0, a.q0, a.turn, duration, vars, units); !v0) {
            Error e = v0.error();
            e.with("id", study.id());
            res.driveErrors.push_back(e);
            continue;
        }
        act.push_back(a);
    }
    auto valuesAt = [&](double t, std::map<std::string, double>& v) {
        v.clear();
        for (const auto& a : act)
            if (auto q = motionDriveValue(a.d, t, a.q0, a.turn, duration, vars, units)) v[a.key] = *q;
    };
    auto keysTo = [&](AssemblyState& s, double t) {
        for (const auto& [path, m] : motionKeysAt(study, t).placements)
            if (auto* e = const_cast<InstanceEntry*>(s.find(path)); e && !e->fixed) e->world = m;
    };
    const int N = std::max(1, int(std::lround(duration * fps)));
    std::map<std::string, double> prev;
    valuesAt(0, prev);
    keysTo(st, 0);
    S.solve(st, prev);
    std::set<std::pair<std::string, std::string>> colliding;
    auto pushFrame = [&](double t, const AssemblyState& s, const std::map<std::string, double>& v) {
        res.frames.push_back({t, placementsOf(s), v});
    };
    auto collisionEvent = [&](double t, const CollisionPair& c, const std::map<std::string, double>& v) {
        MotionEvent e;
        e.kind = MotionEvent::Kind::Collision;
        e.t = t;
        e.collision = c;
        e.drives = v;
        res.events.push_back(e);
    };
    for (const auto& c : findCollisions(k, st, cs)) {
        colliding.insert({c.pair[0], c.pair[1]});
        collisionEvent(0, c, prev);
    }
    pushFrame(0, st, prev);
    if (!colliding.empty() && !o.continueAfterCollision) {
        res.stopped = true;
        return res;
    }
    double tPrev = 0;
    for (int f = 1; f < N; ++f) {
        const double t = double(f) / fps;
        std::map<std::string, double> target;
        valuesAt(t, target);
        int subs = 1;
        for (const auto& a : act) {
            const double step = a.turn ? MOTION_MAX_STEP : MOTION_MAX_STEP * S.L;
            subs = std::max(subs, int(std::ceil(std::abs(target[a.key] - prev[a.key]) / step - 1e-12)));
        }
        for (int j = 1; j <= subs; ++j) {
            if (o.cancelled && o.cancelled()) {
                res.cancelled = true;
                return res;
            }
            const double s = double(j) / subs, ts = tPrev + (t - tPrev) * s;
            std::map<std::string, double> v;
            for (const auto& a : act) v[a.key] = prev[a.key] + (target[a.key] - prev[a.key]) * s;
            const Active* stop = nullptr;
            double stopAt = 0;
            for (const auto& a : act) {
                if (a.hi && v[a.key] > *a.hi) v[a.key] = *a.hi, stop = &a, stopAt = *a.hi;
                if (a.lo && v[a.key] < *a.lo) v[a.key] = *a.lo, stop = &a, stopAt = *a.lo;
            }
            AssemblyState next = st;
            keysTo(next, ts);
            const bool ok = S.solve(next, v);
            if (!ok) {
                MotionEvent e;
                e.t = ts;
                e.drives = v;
                std::string limited;
                for (const auto& ms : next.mates)
                    if (ms.error && ms.error->code == "ASM_MATE_CONFLICT") {
                        e.mates.push_back(ms.id);
                        if (const auto* m = findMate(el, ms.id); m && m->limits() && limited.empty()) limited = ms.id;
                    }
                if (!limited.empty()) {
                    e.kind = MotionEvent::Kind::Limit;
                    e.mate = limited;
                    if (const auto* pm = st.mate(limited); pm && !pm->atLimit.empty()) {
                        e.coordinate = pm->atLimit.front();
                        e.value = pm->coordinates.at(e.coordinate);
                    }
                } else {
                    e.kind = MotionEvent::Kind::Jam;
                }
                res.events.push_back(e);
                pushFrame(ts, st, prev);
                res.stopped = true;
                return res;
            }
            auto found = findCollisions(k, next, cs);
            std::vector<CollisionPair> fresh;
            for (const auto& c : found)
                if (!colliding.count({c.pair[0], c.pair[1]})) fresh.push_back(c);
            if (!fresh.empty()) {
                AssemblyState lo = st, hi = next;
                std::map<std::string, double> vlo = prev, vhi = v;
                double tlo = tPrev + (t - tPrev) * double(j - 1) / subs, thi = ts;
                for (int b = 0; b < COLLISION_BISECTIONS && movement(lo, hi, S.L) > COLLISION_TOL; ++b) {
                    std::map<std::string, double> vm;
                    for (const auto& a : act) vm[a.key] = (vlo[a.key] + vhi[a.key]) / 2;
                    AssemblyState mid = lo;
                    if (!S.solve(mid, vm)) break;
                    bool hit = false;
                    for (const auto& c : findCollisions(k, mid, cs)) hit = hit || !colliding.count({c.pair[0], c.pair[1]});
                    (hit ? hi : lo) = mid;
                    (hit ? vhi : vlo) = vm;
                    (hit ? thi : tlo) = (tlo + thi) / 2;
                }
                for (const auto& c : findCollisions(k, hi, cs))
                    if (!colliding.count({c.pair[0], c.pair[1]})) {
                        colliding.insert({c.pair[0], c.pair[1]});
                        collisionEvent(thi, c, vhi);
                    }
                if (!o.continueAfterCollision) {
                    pushFrame(thi, hi, vhi);
                    res.stopped = true;
                    return res;
                }
            }
            std::set<std::pair<std::string, std::string>> now;
            for (const auto& c : found) now.insert({c.pair[0], c.pair[1]});
            colliding = now;
            st = std::move(next);
            prev = v;
            if (stop) {
                MotionEvent e;
                e.kind = MotionEvent::Kind::Limit;
                e.t = ts;
                e.mate = stop->d.mate;
                e.coordinate = stop->d.coordinate;
                e.value = stopAt;
                e.drives = v;
                res.events.push_back(e);
                pushFrame(ts, st, v);
                res.stopped = true;
                return res;
            }
        }
        tPrev = t;
        pushFrame(t, st, prev);
        if (o.progress) o.progress(double(f) / N);
    }
    return res;
}

DrivePreview previewDrive(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                          AssemblyState& st, const std::string& mate, const std::string& coordinate, double value, const CollisionSettings& cs) {
    DrivePreview r;
    const doc::Mate* m = findMate(asmEl, mate);
    if (!m) return r;
    const std::string coord = coordinate.empty() ? mainCoordinate(*m) : coordinate;
    const bool turn = turnCoordinate(*m, coord);
    r.value = value;
    if (m->limits() && m->limits()->contains(coord)) {
        const Json& lim = (*m->limits())[coord];
        for (int side = 0; side < 2; ++side)
            if (lim[size_t(side)].is_string())
                if (auto q = expr::evaluateField(lim[size_t(side)].get<std::string>(), turn ? expr::Expected(expr::ANGLE) : expr::Expected(expr::LENGTH),
                                                 vars.env(), units)) {
                    if (side == 0 && r.value < q->value) r.value = q->value, r.atLimit = true;
                    if (side == 1 && r.value > q->value) r.value = q->value, r.atLimit = true;
                }
    }
    Solver S{k, asmEl, vars, units, 1.0};
    AssemblyState next = st;
    r.solved = S.solve(next, {{mate + "#" + coord, r.value}});
    if (!r.solved) return r;
    st = std::move(next);
    r.collisions = findCollisions(k, st, cs);
    for (const auto& e : st.instances) r.placements[e.path] = e.world;
    return r;
}

ExtremeResult checkExtremePositions(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                    const expr::DocumentUnits& units, const AssemblyState& st0, const CollisionSettings& cs) {
    ExtremeResult out;
    struct C {
        std::string key;
        double lo, hi;
    };
    std::vector<C> coords;
    AssemblyState st = st0;
    Solver S{k, asmEl, vars, units, 1.0};
    S.solve(st, {});
    for (const auto& m : asmEl.mates()) {
        if (m.suppressed() || !m.limits()) continue;
        for (auto it = m.limits()->begin(); it != m.limits()->end(); ++it) {
            if (!it.value()[0].is_string() || !it.value()[1].is_string()) continue;
            const bool turn = turnCoordinate(m, it.key());
            auto lo = expr::evaluateField(it.value()[0].get<std::string>(), turn ? expr::Expected(expr::ANGLE) : expr::Expected(expr::LENGTH), vars.env(), units);
            auto hi = expr::evaluateField(it.value()[1].get<std::string>(), turn ? expr::Expected(expr::ANGLE) : expr::Expected(expr::LENGTH), vars.env(), units);
            if (lo && hi) coords.push_back({m.id() + "#" + it.key(), lo->value, hi->value});
        }
    }
    auto row = [&](const std::map<std::string, double>& drives) {
        ExtremeRow r;
        AssemblyState s = st;
        r.solved = S.solve(s, drives);
        for (const auto& [key, v] : drives) r.coordinates[key] = v;
        if (!r.solved) return r;
        r.pairs = findCollisions(k, s, cs);
        for (const auto& p : r.pairs) {
            double v = 0;
            const auto *a = s.find(p.pair[0]), *b = s.find(p.pair[1]);
            if (a && b && a->state && b->state)
                for (const auto& ba : a->state->bodies)
                    for (const auto& bb : b->state->bodies) {
                        auto sa = kernel::build(k).transform(ba.shape, toKernel(a->world));
                        auto sb = kernel::build(k).transform(bb.shape, toKernel(b->world));
                        if (!sa || !sb) continue;
                        if (auto in = kernel::booleans(k).boolean(kernel::BoolKind::Intersect, sa->shape, sb->shape)) v += kernel::mass(k).volume(in->shape);
                    }
            r.volumes.push_back(v);
        }
        return r;
    };
    const size_t n = coords.size();
    if (n == 0) return out;
    if (n < 31 && (size_t(1) << n) <= size_t(EXTREME_MAX_COMBINATIONS)) {
        for (size_t mask = 0; mask < (size_t(1) << n); ++mask) {
            std::map<std::string, double> d;
            for (size_t i = 0; i < n; ++i) d[coords[i].key] = (mask >> i) & 1 ? coords[i].hi : coords[i].lo;
            out.rows.push_back(row(d));
        }
        return out;
    }
    out.combined = false;
    for (const auto& c : coords)
        for (double v : {c.lo, c.hi}) out.rows.push_back(row({{c.key, v}}));
    return out;
}

std::vector<TracePoint> motionTrace(const kernel::Kernel& k, const AssemblyState& st0, const MotionResult& motion, const std::string& point,
                                    const std::string& relative) {
    std::vector<TracePoint> out;
    AssemblyState st = st0;
    for (const auto& f : motion.frames) {
        for (auto& e : st.instances)
            if (auto it = f.placements.find(e.path); it != f.placements.end()) e.world = it->second;
        std::optional<Vec3> p;
        if (point.size() > 7 && point.compare(point.size() - 7, 7, "/origin") == 0) {
            if (const auto* e = st.find(point.substr(0, point.size() - 7))) p = e->world.t;
        } else if (auto prim = worldMatePrimitive(k, st, point)) {
            p = prim->p;
        }
        if (!p) continue;
        if (!relative.empty())
            if (const auto* r = st.find(relative)) p = Vec3(r->world.R.transpose() * (*p - r->world.t));
        out.push_back({f.t, *p});
    }
    return out;
}

}
