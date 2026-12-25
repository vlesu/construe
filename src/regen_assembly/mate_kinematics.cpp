// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen_assembly/mate_detail.h"
#include "doc/model.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>

namespace construe::regen::mate_detail {

namespace {

std::vector<int> mateParams(const MateSystem& S, const RM& r, int& offA, int& offB) {
    std::vector<int> params;
    offA = -1, offB = -1;
    const auto& unk = S.unk;
    if (r.ia >= 0 && unk[size_t(r.ia)].free) {
        offA = int(params.size());
        for (int i = 0; i < 6; ++i) params.push_back(unk[size_t(r.ia)].first + i);
    }
    if (r.ib >= 0 && unk[size_t(r.ib)].free && r.ib != r.ia) {
        offB = int(params.size());
        for (int i = 0; i < 6; ++i) params.push_back(unk[size_t(r.ib)].first + i);
    } else if (r.ib >= 0 && r.ib == r.ia) {
        offB = offA;
    }
    return params;
}

bool isAxis(const Prim& p) { return p.kind == Prim::Kind::Axis || p.kind == Prim::Kind::Line; }

struct Sides {
    const MateSystem* S;
    Ref A, B;
    int ia, ib, oa, ob;
    void prim(const Ref& r, int ui, int off, const D* x, V& p, V& w) const { S->worldPrim(r, ui, x, std::max(off, 0), p, w); }
    V dirA(const Vec3& local, const D* x) const {
        Ref r = A;
        r.prim.w = local;
        V p, w;
        prim(r, ia, oa, x, p, w);
        return w;
    }
    V dirB(const Vec3& local, const D* x) const {
        Ref r = B;
        r.prim.w = local;
        V p, w;
        prim(r, ib, ob, x, p, w);
        return w;
    }
};

Vec3 turnReference(const Vec3& w) {
    const Vec3 n = w.normalized();
    double least = 2;
    for (int i = 0; i < 3; ++i) least = std::min(least, std::abs(n[i]));
    int k = 0;
    while (std::abs(n[k]) > least + KIN_REF_TIE) ++k;
    return n.cross(Vec3::Unit(k)).normalized();
}

D turnAbout(const V& W, const V& U, const V& Q) { return datan2(dot(cross(U, Q), W), dot(U, Q)); }

std::array<D, 3> relativeRotation(const Sides& s, const D* x) {
    std::array<V, 3> a, b;
    for (int i = 0; i < 3; ++i) {
        a[size_t(i)] = s.dirA(Vec3::Unit(i), x);
        b[size_t(i)] = s.dirB(Vec3::Unit(i), x);
    }
    auto M = [&](int i, int j) { return dot(a[size_t(i)], b[size_t(j)]); };
    const V v{(M(2, 1) - M(1, 2)) * D(0.5), (M(0, 2) - M(2, 0)) * D(0.5), (M(1, 0) - M(0, 1)) * D(0.5)};
    const D sn = norm(v), cs = (M(0, 0) + M(1, 1) + M(2, 2) - D(1.0)) * D(0.5);
    const D th = datan2(sn, cs);
    const D k = sn.v > 1e-12 ? th / sn : D(1.0);
    return {v[0] * k, v[1] * k, v[2] * k};
}

}

bool isTurnCoordinate(const std::string& name) { return name == "angle" || name == "angle2" || name == "angle3" || name == "value#angle"; }

std::vector<std::string> mateDriveCoordinates(const doc::Mate& m) {
    std::vector<std::string> c = doc::mateCoordinates(m.type(), m.kind());
    if (m.type() == "gear" || m.type() == "screw") c.push_back("angle");
    return c;
}

std::optional<CoordFn> coordinateFn(const MateSystem& S, const RM& r, const std::string& name) {
    int offA = -1, offB = -1;
    const std::vector<int> params = mateParams(S, r, offA, offB);
    const doc::Mate& m = r.orig ? *r.orig : *r.m;
    const std::string& t = m.type();
    Sides sd{&S, r.a, r.b, r.ia, r.ib, offA, offB};
    const double L = S.L;
    CoordFn c;
    c.params = params;
    c.length = !(name == "angle" || name == "angle2" || name == "angle3" || (t == "angle" && name == "value"));
    const Prim pa = r.a.prim, pb = r.b.prim;
    auto PW = [sd](const D* x, V& PA, V& WA, V& PB, V& WB) {
        sd.prim(sd.A, sd.ia, sd.oa, x, PA, WA);
        sd.prim(sd.B, sd.ib, sd.ob, x, PB, WB);
    };
    const Vec3 uA = turnReference(pa.w), uB = turnReference(pb.w);
    if (t == "distance" && name == "value") {
        const bool planeA = pa.kind == Prim::Kind::Plane, planeB = pb.kind == Prim::Kind::Plane;
        const double sigma = r.sigma != 0 ? r.sigma : 1.0;
        if (planeA || planeB) {
            const bool swap = !planeA;
            c.f = [PW, sigma, swap](const D* x) {
                V PA, WA, PB, WB;
                PW(x, PA, WA, PB, WB);
                return swap ? D(sigma) * dot(sub(PA, PB), WB) : D(sigma) * dot(sub(PB, PA), WA);
            };
        } else if (isAxis(pa) || isAxis(pb)) {
            const bool swap = !isAxis(pa);
            c.f = [PW, swap](const D* x) {
                V PA, WA, PB, WB;
                PW(x, PA, WA, PB, WB);
                return swap ? norm(cross(sub(PA, PB), WB)) : norm(cross(sub(PB, PA), WA));
            };
        } else {
            c.f = [PW](const D* x) {
                V PA, WA, PB, WB;
                PW(x, PA, WA, PB, WB);
                return norm(sub(PB, PA));
            };
        }
        return c;
    }
    if (t == "angle" && name == "value") {
        const bool supplement = m.angleBranch() == "supplement";
        c.f = [PW, supplement](const D* x) {
            V PA, WA, PB, WB;
            PW(x, PA, WA, PB, WB);
            const D phi = datan2(norm(cross(WA, WB)), dot(WA, WB));
            return supplement ? D(PI) - phi : phi;
        };
        return c;
    }
    const bool ball = t == "joint" && m.kind() == "ball";
    const bool planar = t == "joint" && m.kind() == "planar";
    if (ball && (name == "angle" || name == "angle2" || name == "angle3")) {
        const int i = name == "angle" ? 0 : name == "angle2" ? 1 : 2;
        c.f = [sd, i](const D* x) { return relativeRotation(sd, x)[size_t(i)]; };
        c.turn = false;
        return c;
    }
    if (planar && (name == "x" || name == "y")) {
        const auto [u, v] = orthoPair(pa.w);
        const Vec3 dir = name == "x" ? u : v;
        c.f = [PW, sd, dir](const D* x) {
            V PA, WA, PB, WB;
            PW(x, PA, WA, PB, WB);
            return dot(sub(PB, PA), sd.dirA(dir, x));
        };
        return c;
    }
    if ((t == "concentric" || t == "joint" || t == "screw" || planar) && (name == "angle" || name == "axial" || name == "stroke")) {
        if (name != "angle") {
            c.f = [PW](const D* x) {
                V PA, WA, PB, WB;
                PW(x, PA, WA, PB, WB);
                return dot(sub(PB, PA), WA);
            };
            return c;
        }
        const double ref = m.angles() ? (*m.angles())[0] : 0.0;
        c.turn = true;
        c.f = [PW, sd, uA, uB, ref](const D* x) {
            V PA, WA, PB, WB;
            PW(x, PA, WA, PB, WB);
            return turnAbout(WA, sd.dirA(uA, x), sd.dirB(uB, x)) - D(ref);
        };
        return c;
    }
    if (t == "slot" && (name == "stroke" || name == "angle")) {
        if (name == "angle") {
            if (!isAxis(pb) || pa.kind != Prim::Kind::Plane) return std::nullopt;
            c.turn = true;
            const Vec3 nA = pa.w, qB = uB;
            c.f = [PW, sd, nA, qB](const D* x) {
                V PA, WA, PB, WB;
                PW(x, PA, WA, PB, WB);
                return turnAbout(WB, sd.dirA(nA, x), sd.dirB(qB, x));
            };
            return c;
        }
        if (pa.kind == Prim::Kind::Plane) {
            const Vec3 along = isAxis(pb) ? Vec3(pa.w.cross(Vec3(r.b.top.empty() ? pb.w : Vec3(S.unk[size_t(r.ib)].base.R * pb.w)))) : orthoPair(pa.w).first;
            if (along.norm() < 1e-9) return std::nullopt;
            const Vec3 aLocal = r.a.top.empty() ? along.normalized() : Vec3(S.unk[size_t(r.ia)].base.R.transpose() * along.normalized());
            c.f = [PW, sd, aLocal](const D* x) {
                V PA, WA, PB, WB;
                PW(x, PA, WA, PB, WB);
                return dot(sub(PB, PA), sd.dirA(aLocal, x));
            };
            return c;
        }
        if (isAxis(pa)) {
            c.f = [PW](const D* x) {
                V PA, WA, PB, WB;
                PW(x, PA, WA, PB, WB);
                return dot(sub(PB, PA), WA);
            };
            return c;
        }
        return std::nullopt;
    }
    if (t == "universal" && name == "angle") {
        c.turn = true;
        c.f = [PW, sd, uA](const D* x) {
            V PA, WA, PB, WB;
            PW(x, PA, WA, PB, WB);
            const V cp = cross(WA, WB);
            return turnAbout(WA, cp, sd.dirA(uA, x));
        };
        return c;
    }
    if (t == "gear" && name == "angle") {
        const GearPlan gp = gearPlan(m, pa, pb, m.value() ? std::optional<double>(r.value) : std::nullopt);
        if (gp.kind == GearPlan::Kind::None) return std::nullopt;
        const Vec3 qA = gearSideVector(pa), qB = gearSideVector(pb);
        const double ref = m.angles() ? (*m.angles())[0] : 0.0;
        c.turn = true;
        c.f = [PW, sd, gp, qA, qB, ref](const D* x) {
            V PA, WA, PB, WB;
            PW(x, PA, WA, PB, WB);
            const auto a = gearPairAnglesD(gp, PA, WA, sd.dirA(qA, x), PB, WB, sd.dirB(qB, x));
            return (gp.kind == GearPlan::Kind::Rack && gp.rackFirst ? a[1] : a[0]) - D(ref);
        };
        return c;
    }
    (void)L;
    return std::nullopt;
}

double coordinateAt(const CoordFn& c, const std::vector<double>& x) {
    std::vector<D> a;
    a.reserve(c.params.size());
    for (int p : c.params) a.push_back(D(x[size_t(p)]));
    return c.f(a.data()).v;
}

void startCoordinates(MateSystem& S) {
    for (auto& r : S.rms) {
        const doc::Mate& m = r.orig ? *r.orig : *r.m;
        for (const std::string& name : mateDriveCoordinates(m)) {
            auto c = coordinateFn(S, r, name);
            if (!c) continue;
            double v = coordinateAt(*c, S.sys.x0);
            if (c->turn) {
                const auto p = r.prevCoord.find(name);
                const double raw = v;
                v = p != r.prevCoord.end() ? p->second + wrapPi(D(raw - p->second)).v : wrapPi(D(raw)).v;
                c->rawStart = raw;
                c->start = v;
            }
            r.coords[name] = *c;
        }
    }
}

D continuous(const CoordFn& c, const D* x) {
    const D raw = c.f(x);
    return c.turn ? D(c.start) + wrapPi(raw - D(c.rawStart)) : raw;
}

void addCoordinateEquations(MateSystem& S) {
    const double L = S.L;
    for (size_t ri = 0; ri < S.rms.size(); ++ri) {
        RM& r = S.rms[ri];
        const doc::Mate& m = r.orig ? *r.orig : *r.m;
        auto eq = [&](const CoordFn& c, std::function<D(const D&)> g, bool ineq) {
            if (c.params.empty()) return;
            auto fn = std::make_shared<MateFn>();
            fn->n = int(c.params.size());
            const CoordFn cc = c;
            fn->f = [cc, g](const D* x) { return g(continuous(cc, x)); };
            S.sys.equations.push_back({uint64_t(ri + 1), c.params, fn, false, ineq});
        };
        const std::string key = m.id();
        for (const auto& [name, c] : r.coords) {
            const double sc = c.length ? L : 1.0;
            if (const auto d = S.opts.drives.find(key + "#" + name); d != S.opts.drives.end()) {
                const double v = d->second;
                eq(c, [v, sc](const D& q) { return (q - D(v)) / D(sc); }, false);
            }
            const auto lim = r.limits.find(name);
            if (lim == r.limits.end()) continue;
            if (lim->second.lo) {
                const double lo = *lim->second.lo;
                eq(c, [lo, sc](const D& q) { return (q - D(lo)) / D(sc); }, true);
            }
            if (lim->second.hi) {
                const double hi = *lim->second.hi;
                eq(c, [hi, sc](const D& q) { return (D(hi) - q) / D(sc); }, true);
            }
        }
    }
}

void finishCoordinates(MateSystem& S, const std::vector<double>& x) {
    S.st.nestedCoordinates.clear();
    for (const auto& r : S.rms) {
        if (r.coords.empty()) continue;
        const doc::Mate& m = r.orig ? *r.orig : *r.m;
        if (r.sub) {
            for (const auto& [name, c] : r.coords) {
                std::vector<D> a;
                for (int p : c.params) a.push_back(D(x[size_t(p)]));
                S.st.nestedCoordinates[m.id()][name] = c.params.empty() ? c.start : continuous(c, a.data()).v;
            }
            continue;
        }
        MateStatus* ms = nullptr;
        for (auto& s : S.st.mates)
            if (s.id == m.id()) ms = &s;
        if (!ms) continue;
        for (const auto& [name, c] : r.coords) {
            std::vector<D> a;
            for (int p : c.params) a.push_back(D(x[size_t(p)]));
            const double v = c.params.empty() ? c.start : continuous(c, a.data()).v;
            ms->coordinates[name] = v;
            const auto lim = r.limits.find(name);
            if (lim == r.limits.end()) continue;
            const double tol = c.length ? MATE_TOL : MATE_TOL / std::max(1.0, S.L);
            if ((lim->second.lo && v <= *lim->second.lo + tol) || (lim->second.hi && v >= *lim->second.hi - tol)) ms->atLimit.push_back(name);
        }
    }
}

std::optional<doc::Mate> kinematicDerived(const doc::Mate& m) {
    doc::Mate d = m;
    const std::string& t = m.type();
    if (t == "joint") {
        const std::string& k = m.kind();
        d.type() = k == "planar" || k == "ball" ? "coincident" : "concentric";
        d.refModes() = {"axis", "axis"};
        return d;
    }
    if (t == "universal") return d;
    if (t == "slot") {
        const auto& r = m.refs();
        if (r.size() == 3) d.type() = "width", d.refs() = {r[1], r[2], r[0]};
        else if (r.size() == 2) d.type() = "path", d.refs() = {r[1], r[0]};
        return d;
    }
    if ((t == "distance" || t == "angle") && m.limits() && m.limits()->contains("value") && !m.value()) {
        d.type() = "free";
        return d;
    }
    return std::nullopt;
}

bool addKinematicEquations(MateSystem& S, size_t ri, const std::vector<int>& params, int offA, int offB) {
    RM& r = S.rms[ri];
    if (!r.orig) return false;
    const doc::Mate& m = *r.orig;
    if (r.m->type() == "free") {
        const bool planes = r.a.prim.kind == Prim::Kind::Plane && r.b.prim.kind == Prim::Kind::Plane;
        if (m.type() == "distance" && (planes || (isAxis(r.a.prim) && isAxis(r.b.prim)))) {
            Sides sd0{&S, r.a, r.b, r.ia, r.ib, offA, offB};
            const auto [u, v] = orthoPair(r.a.prim.w);
            for (const Vec3& q : {u, v}) {
                auto fn = std::make_shared<MateFn>();
                fn->n = int(params.size());
                fn->f = [sd0, q](const D* x) {
                    V PB, WB;
                    sd0.prim(sd0.B, sd0.ib, sd0.ob, x, PB, WB);
                    return dot(WB, sd0.dirA(q, x));
                };
                S.sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
            }
        }
        return true;
    }
    const double L = S.L;
    Sides sd{&S, r.a, r.b, r.ia, r.ib, offA, offB};
    auto add = [&](std::function<D(const D*)> f) {
        auto fn = std::make_shared<MateFn>();
        fn->n = int(params.size());
        fn->f = std::move(f);
        S.sys.equations.push_back({uint64_t(ri + 1), params, fn, false});
    };
    auto PW = [sd](const D* x, V& PA, V& WA, V& PB, V& WB) {
        sd.prim(sd.A, sd.ia, sd.oa, x, PA, WA);
        sd.prim(sd.B, sd.ib, sd.ob, x, PB, WB);
    };
    std::vector<D> x0;
    for (int pi : params) x0.push_back(D(S.sys.x0[size_t(pi)]));
    if (m.type() == "joint" && (m.kind() == "revolute" || m.kind() == "slider")) {
        if (m.kind() == "revolute") {
            V PA, WA, PB, WB;
            PW(x0.data(), PA, WA, PB, WB);
            const double s0 = m.angles() ? (*m.angles())[1] : dot(sub(PB, PA), WA).v;
            add([PW, s0, L](const D* x) {
                V PA, WA, PB, WB;
                PW(x, PA, WA, PB, WB);
                return (dot(sub(PB, PA), WA) - D(s0)) / D(L);
            });
        } else if (!S.opts.translationOnly) {
            const Vec3 uA = turnReference(r.a.prim.w), uB = turnReference(r.b.prim.w);
            V PA, WA, PB, WB;
            PW(x0.data(), PA, WA, PB, WB);
            const double f0 = m.angles() ? (*m.angles())[0] : turnAbout(WA, sd.dirA(uA, x0.data()), sd.dirB(uB, x0.data())).v;
            add([PW, sd, uA, uB, f0](const D* x) {
                V PA, WA, PB, WB;
                PW(x, PA, WA, PB, WB);
                return wrapPi(turnAbout(WA, sd.dirA(uA, x), sd.dirB(uB, x)) - D(f0));
            });
        }
        return false;
    }
    if (m.type() == "universal") {
        if (!isAxis(r.a.prim) || !isAxis(r.b.prim)) {
            for (auto& ms : S.st.mates)
                if (ms.id == m.id()) ms.error = Error("ASM_MATE_BAD_REF").with("id", m.id()).with("ref", m.refs()[isAxis(r.a.prim) ? 1 : 0]);
            return true;
        }
        if (S.opts.translationOnly) return true;
        const Vec3 uA = turnReference(r.a.prim.w), uB = turnReference(r.b.prim.w);
        auto angles = [PW, sd, uA, uB](const D* x) {
            V PA, WA, PB, WB;
            PW(x, PA, WA, PB, WB);
            const V cp = cross(WA, WB);
            return std::array<D, 3>{turnAbout(WA, cp, sd.dirA(uA, x)), turnAbout(WB, cp, sd.dirB(uB, x)), dot(WA, WB)};
        };
        const auto a0 = angles(x0.data());
        const double f0 = std::atan2(std::sin(a0[0].v), std::cos(a0[0].v) * a0[2].v);
        const std::array<double, 2> ref = m.angles() ? *m.angles() : std::array<double, 2>{0.0, a0[1].v - f0};
        add([angles, ref](const D* x) {
            const auto a = angles(x);
            const D t1 = a[0] - D(ref[0]);
            return wrapPi(a[1] - D(ref[1]) - datan2(dsin(t1), dcos(t1) * a[2]));
        });
        return true;
    }
    return false;
}

}
