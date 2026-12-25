// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "gear/gear.h"

#include <cctype>

#include "base_geom/geom2.h"

#include <Eigen/Dense>

#include <algorithm>
#include <cmath>

namespace construe::gear {

namespace {

Point2 polar(double R, double a) { return Point2(R * std::cos(a), R * std::sin(a)); }
Point2 rotate(const Point2& p, double a) {
    const double c = std::cos(a), s = std::sin(a);
    return Point2(c * p.x() - s * p.y(), s * p.x() + c * p.y());
}
using geom2::angleOf;
using geom2::cross2;

Error badValue(const char* name) { return Error("GEAR_BAD_VALUE").with("name", std::string(name)); }

struct Side {
    std::vector<Seg> segs;
    double rootHalf = 0;
    double tipHalf = 0;
    double rRoot = 0, rTip = 0;
};

Seg lineSeg(const std::string& id, const Point2& a, const Point2& b) {
    Seg s;
    s.kind = Seg::Kind::Line;
    s.id = id;
    s.a = a, s.b = b;
    return s;
}
Seg arcSeg(const std::string& id, const Point2& c, double r, const Point2& a, const Point2& b, bool ccw) {
    Seg s;
    s.kind = Seg::Kind::Arc;
    s.id = id;
    s.center = c, s.radius = r, s.a = a, s.b = b, s.ccw = ccw;
    return s;
}
template <class F>
Seg bezierSeg(const std::string& id, F&& f, double t0, double t1, const Point2& a, const Point2& b, double m) {
    auto at = [&](double u) { return Point2(f(t0 + (t1 - t0) * u)); };
    std::vector<Point2> best;
    double bestDev = 1e300;
    for (int n = GEAR_BEZIER_DEGREE; n <= GEAR_BEZIER_MAX_DEGREE; ++n) {
        const int N = 4 * n;
        Eigen::MatrixXd A(N, n - 1);
        Eigen::MatrixXd rhs(N, 2);
        auto bern = [n](int i, double u) {
            double c = 1;
            for (int k = 1; k <= i; ++k) c = c * double(n - i + k) / double(k);
            return c * std::pow(u, i) * std::pow(1 - u, n - i);
        };
        for (int r = 0; r < N; ++r) {
            const double u = 0.5 - 0.5 * std::cos(PI * (r + 0.5) / N);
            for (int i = 1; i < n; ++i) A(r, i - 1) = bern(i, u);
            const Point2 q = at(u) - bern(0, u) * a - bern(n, u) * b;
            rhs(r, 0) = q.x(), rhs(r, 1) = q.y();
        }
        const Eigen::MatrixXd X = A.colPivHouseholderQr().solve(rhs);
        std::vector<Point2> poles{a};
        for (int i = 0; i < n - 1; ++i) poles.push_back(Point2(X(i, 0), X(i, 1)));
        poles.push_back(b);
        const spline::Flat fl = spline::expand(spline::bezier(poles));
        double dev = 0;
        for (int k = 1; k < GEAR_FIT_SAMPLES; ++k) {
            const double u = double(k) / GEAR_FIT_SAMPLES;
            dev = std::max(dev, (spline::eval(fl, fl.a + (fl.b - fl.a) * u) - at(u)).norm());
        }
        if (dev < bestDev) bestDev = dev, best = poles;
        if (dev <= GEAR_FIT_TOL * m) break;
    }
    Seg s;
    s.kind = Seg::Kind::Spline;
    s.id = id;
    s.curve = spline::bezier(best);
    s.a = a, s.b = b;
    return s;
}

bool symmetricRack(const Params& p) {
    const BasicRack& k = p.rack;
    return !(k.undercut > 0 && !p.internal) && (!(k.alphaN > 0) || k.alphaN == k.alpha);
}

double sideBase(const Params& p, bool minus) { return p.m * p.z * std::cos(sideAlpha(p, minus)) / 2; }
double rollAngle(double R, double rb) { return std::sqrt(std::max(0.0, (R / rb) * (R / rb) - 1)); }
double reliefStart(const Params& p, const Geometry& g, bool minus = false) {
    const double rb = sideBase(p, minus), hq = p.relief.height / std::sin(sideAlpha(p, minus));
    if (p.internal) return rb * rollAngle(std::max(g.da / 2, rb), rb) + hq;
    return rb * rollAngle(g.da / 2, rb) - hq;
}
double rootReliefAngle(const Params& p, double rb, double alpha, double qL, double q) {
    const Relief& rr = p.rootRelief;
    if (!(rr.depth > 0) || !(rr.height > 0)) return 0;
    const double hq = rr.height / std::sin(alpha);
    const double u = 1 - (p.internal ? qL - q : q - qL) / hq;
    if (u <= 0) return 0;
    return rr.depth * std::cos(alpha) * (rr.parabolic ? u * u : u) / rb;
}

Seg transformed(const Seg& s, double angle, bool mirror) {
    auto t = [&](const Point2& p) { return rotate(mirror ? Point2(p.x(), -p.y()) : p, angle); };
    Seg o = s;
    o.a = t(s.a), o.b = t(s.b), o.center = t(s.center);
    if (mirror) o.ccw = !s.ccw;
    for (auto& q : o.curve.poles) q = t(q);
    return o;
}
Seg reversedSeg(const Seg& s) {
    Seg o = s;
    std::swap(o.a, o.b);
    o.ccw = !s.ccw;
    if (s.kind == Seg::Kind::Spline) o.curve = spline::compress(spline::reversed(spline::expand(s.curve)));
    return o;
}

Point2 toTemplate(const Point2& g) { return Point2(g.y(), g.x()); }
Point2 rotateBack(const Point2& w, double phi) {
    const double c = std::cos(phi), s = std::sin(phi);
    return Point2(w.x() * c + w.y() * s, -w.x() * s + w.y() * c);
}

struct RackSide {
    double alpha = 0;
    double w0 = 0;
    double vt = 0;
    double rho = 0;
    double vc = 0, uc = 0;
    double aL = 0, uL0 = 0;
    bool undercut = false;
    double cu = 0, cv = 0;
    double rhoK = 0;
    double vr = 0;
    double lineU(double v) const { return uL0 + v * std::tan(aL); }
    double mainU(double v) const { return w0 + v * std::tan(alpha); }
};

void placeFillet(RackSide& s, double rho, double a) {
    s.rho = rho, s.aL = a;
    s.uL0 = s.undercut ? s.cu - s.cv * std::tan(a) : s.w0;
    s.vc = s.vt + rho;
    s.uc = s.lineU(s.vc) - rho / std::cos(a);
}

bool placeUndercut(RackSide& s, double rho, double U) {
    const double t = std::tan(s.alpha) - U / ((s.cv - s.vt) * std::cos(s.alpha));
    placeFillet(s, rho, std::atan(t));
    return s.vc - rho * std::sin(s.aL) < s.cv;
}

Result<std::pair<RackSide, RackSide>> rackSides(const Params& p) {
    const BasicRack& k = p.rack;
    const double m = p.m;
    const bool modified = k.rhoK > 0 || k.undercut > 0 || k.alphaN > 0;
    auto failed = [] { return Error("GEAR_PROFILE_FAILED").with("detail", std::string("rack")); };
    auto make = [&](bool minus, double rho) -> std::optional<RackSide> {
        RackSide s;
        s.alpha = sideAlpha(p, minus);
        s.w0 = PI * m / 4;
        s.vt = -(k.ha + k.c) * m;
        s.rhoK = k.rhoK * m;
        s.vr = k.ha * m;
        const bool main = minus == p.mainLeft;
        if (main && k.undercut > 0) {
            s.undercut = true;
            s.cv = -(k.ha - k.rhoK * (1 - std::sin(s.alpha)) + k.g) * m;
            s.cu = s.mainU(s.cv);
            if (!placeUndercut(s, rho, k.undercut * m)) return std::nullopt;
        } else {
            placeFillet(s, rho, s.alpha);
        }
        return s;
    };
    double rho = k.rho * m;
    auto plus = make(false, rho), minus = make(true, rho);
    if (!plus || !minus) return failed();
    if (!modified) {
        for (RackSide* s : {&*plus, &*minus}) {
            if (s->uc < 0 && s->uc > -GEAR_RACK_TOL * m) s->uc = 0;
            if (s->uc < 0) return failed();
        }
        return std::make_pair(*plus, *minus);
    }
    if (plus->uc + minus->uc < 0) {
        double lo = 0, hi = rho;
        for (int it = 0; it < 100; ++it) {
            const double mid = 0.5 * (lo + hi);
            auto a = make(false, mid), b = make(true, mid);
            (a && b && a->uc + b->uc >= 0 ? lo : hi) = mid;
        }
        plus = make(false, lo), minus = make(true, lo);
        if (!plus || !minus || !(lo > GEAR_RACK_TOL * m)) return failed();
    }
    return std::make_pair(*plus, *minus);
}

double lineFlank(const Params& p, double u0, double a, double R) {
    const double r = p.m * p.z / 2, rb = r * std::cos(a);
    const double t = std::acos(std::clamp(rb / R, -1.0, 1.0));
    return (u0 - p.x * p.m * std::tan(a)) / r - involute(a) + involute(t);
}

struct Rack {
    double r, xm;
    RackSide s;
    double b() const { return xm + s.vc; }
    Point2 rounding(double phi) const {
        const Point2 C(s.uc - r * phi, r + b());
        const Point2 d = Point2(0, r) - C;
        return toTemplate(rotateBack(C - (b() < 0 ? 1.0 : -1.0) * s.rho * d / d.norm(), phi));
    }
    Point2 point(double u, double v, double phi) const { return toTemplate(rotateBack(Point2(u - r * phi, r + xm + v), phi)); }
    Point2 corner(double phi) const {
        return toTemplate(rotateBack(Point2(s.uc + s.rho * std::cos(s.aL) - r * phi, r + b() - s.rho * std::sin(s.aL)), phi));
    }
    double contactAt(double u, double v, double a) const { return (u + (xm + v) / std::tan(a)) / r; }
    Point2 tipRounding(double phi) const {
        const double vk = s.vr - s.rhoK, uk = s.mainU(vk) + s.rhoK / std::cos(s.alpha);
        const Point2 C(uk - r * phi, r + xm + vk);
        const Point2 d = (Point2(0, r) - C).normalized();
        const Point2 P = d.y() > 0 ? Point2(C + s.rhoK * d) : Point2(C - s.rhoK * d);
        return toTemplate(rotateBack(P, phi));
    }
};

struct ExternalSide {
    Side side;
    double rForm = 0;
    bool undercut = false;
};

Result<ExternalSide> externalSide(const Params& p, const Geometry& g, const RackSide& rs, bool minus, double tipShift = 0) {
    const double m = p.m, r = g.d / 2, alpha = rs.alpha, rb = sideBase(p, minus), ra = g.da / 2, rf = g.df / 2;
    const Rack rack{r, p.x * m, rs};
    const double b = rack.b();
    if (std::abs(b) < GEAR_RACK_TOL * m) return Error("GEAR_PROFILE_FAILED").with("detail", std::string("rack"));
    const double aL = rs.aL, rbL = rs.undercut ? r * std::cos(aL) : rb;
    auto flank = [&](double R) { return flankAngle(p, R, minus); };
    auto flankL = [&](double R) { return rs.undercut ? lineFlank(p, rs.uL0, aL, R) : flank(R); };
    const double phi0 = rs.uc / r;
    const double phi1 = (rs.uc + b / std::tan(aL)) / r;
    ExternalSide out;
    const double sigma = b < 0 ? 1.0 : -1.0;
    auto beforeEnd = [&](double phi) { return sigma * (phi - phi1) >= 0; };
    auto L = [&](double phi) { return beforeEnd(phi) ? rack.rounding(phi) : rack.corner(phi); };
    struct Junction {
        double phi = 0;
        bool outside = false, found = false;
    };
    auto junction = [&](auto&& ref, double refRb) {
        auto gap = [&](const Point2& q) {
            const double R = q.norm();
            return R < refRb ? -1.0 : angleOf(q) - ref(R);
        };
        const double step = (phi0 - phi1) / GEAR_SCAN_POINTS;
        Junction j;
        j.phi = phi1;
        double prev = phi0;
        for (int i = 1; i <= 20 * GEAR_SCAN_POINTS && !j.found; ++i) {
            const double phi = phi0 - step * i;
            const Point2 q = L(phi);
            const double gq = gap(q);
            if (gq > GEAR_JOIN_TOL) {
                j.outside = true;
            } else if (j.outside && q.norm() >= refRb) {
                double lo = phi, hi = prev;
                for (int it = 0; it < 80; ++it) {
                    const double mid = 0.5 * (lo + hi);
                    (gap(L(mid)) > 0 ? hi : lo) = mid;
                }
                j.phi = 0.5 * (lo + hi);
                j.found = true;
            }
            if (q.norm() > ra) break;
            prev = phi;
        }
        return j;
    };
    auto rootPieces = [&](const Junction& j) -> Result<Point2> {
        if (j.outside && !j.found) return Error("GEAR_PROFILE_FAILED").with("detail", std::string("undercut"));
        out.undercut = j.outside;
        const bool onCorner = !beforeEnd(j.phi);
        const Point2 J = onCorner ? rack.corner(j.phi) : rack.rounding(j.phi);
        out.rForm = J.norm();
        if (out.rForm >= ra) return Error("GEAR_PROFILE_FAILED").with("detail", std::string("no involute"));
        out.side.segs.clear();
        const double phiF = onCorner ? phi1 : j.phi;
        auto rounding = [&](double t) { return rack.rounding(t); };
        out.side.segs.push_back(bezierSeg("f", rounding, phi0, phiF, rack.rounding(phi0), onCorner ? rack.rounding(phi1) : J, m));
        if (onCorner) {
            auto corner = [&](double t) { return rack.corner(t); };
            out.side.segs.push_back(bezierSeg("u", corner, phi1, j.phi, rack.rounding(phi1), J, m));
        }
        return J;
    };
    const Junction j0 = junction(flankL, rbL);
    if (!j0.outside && rack.rounding(phi1).norm() < rbL) return Error("GEAR_PROFILE_FAILED").with("detail", std::string("form"));
    auto J0 = rootPieces(j0);
    if (!J0) return J0.error();
    const Point2 J = *J0;
    double rStart = out.rForm;
    double qStart = rb * rollAngle(out.rForm, rb);
    Point2 S = J;
    if (rs.undercut) {
        const double qL = r * std::sin(aL) + (p.x * m + rs.cv) / std::sin(aL);
        const double qM = r * std::sin(alpha) + (p.x * m + rs.cv) / std::sin(alpha);
        const double RL = std::hypot(rbL, qL), RM = std::hypot(rb, qM);
        if (!(qL > 0) || !(qM > 0)) return Error("GEAR_PROFILE_FAILED").with("detail", std::string("undercut"));
        qStart = qM;
        auto invL = [&](double xi) {
            const double R = rbL * std::sqrt(1 + xi * xi);
            return polar(R, flankL(R));
        };
        auto mainAngle = [&](double R) { return flank(R); };
        auto cross = [&](double R) { return flankL(R) - mainAngle(R); };
        const bool crosses = RL > RM && cross(RM) > 0 && cross(RL) < 0;
        double Rx = 0;
        if (crosses) {
            double lo = RM, hi = RL;
            for (int it = 0; it < 100; ++it) {
                const double mid = 0.5 * (lo + hi);
                (cross(mid) > 0 ? lo : hi) = mid;
            }
            Rx = 0.5 * (lo + hi);
        }
        if (crosses && Rx > out.rForm + GEAR_RACK_TOL * m) {
            rStart = Rx;
            S = polar(rStart, mainAngle(rStart));
            out.side.segs.push_back(bezierSeg("v", invL, rollAngle(out.rForm, rbL), rollAngle(rStart, rbL), J, S, m));
        } else if (crosses || !(RL > out.rForm + GEAR_RACK_TOL * m)) {
            const Junction j1 = junction(mainAngle, rb);
            auto J1 = rootPieces(j1);
            if (!J1) return J1.error();
            S = *J1;
            rStart = out.rForm;
        } else {
            const Point2 E = invL(qL / rbL);
            out.side.segs.push_back(bezierSeg("v", invL, rollAngle(out.rForm, rbL), qL / rbL, J, E, m));
            const double phiA = rack.contactAt(rs.cu, rs.cv, aL), phiB = rack.contactAt(rs.cu, rs.cv, alpha);
            auto cornerL = [&](double t) { return rack.point(rs.cu, rs.cv, t); };
            rStart = RM;
            S = polar(rStart, mainAngle(rStart));
            out.side.segs.push_back(bezierSeg("l", cornerL, phiA, phiB, E, S, m));
        }
    }
    const double turn = rootReliefAngle(p, rb, alpha, qStart, qStart);
    if (turn != 0) {
        for (Seg& sg : out.side.segs) sg = transformed(sg, turn, false);
        S = rotate(S, turn);
    }
    const double rTip = ra + tipShift;
    double rEnd = rTip;
    const double vk = rs.vr - rs.rhoK, uk = rs.mainU(vk) + rs.rhoK / std::cos(alpha);
    const double vK = rs.vr - rs.rhoK * (1 - std::sin(alpha));
    const double phiK = rack.contactAt(rs.mainU(vK), vK, alpha), phiR = uk / r;
    bool rounded = false;
    double phiC = phiK;
    if (rs.rhoK > 0) {
        auto gapT = [&](double phi) {
            const Point2 e = rack.tipRounding(phi);
            const double R = e.norm();
            return R < rb ? -1.0 : angleOf(e) - flank(R) - reliefAngle(p, g, R, minus);
        };
        double prevPhi = phiK;
        for (int i = 1; i <= GEAR_SCAN_POINTS && !rounded; ++i) {
            const double phi = phiK + (phiR - phiK) * i / GEAR_SCAN_POINTS;
            if (gapT(phi) > GEAR_JOIN_TOL) {
                double lo = prevPhi, hi = phi;
                for (int it = 0; it < 80; ++it) {
                    const double mid = 0.5 * (lo + hi);
                    (gapT(mid) > 0 ? hi : lo) = mid;
                }
                phiC = 0.5 * (lo + hi);
                rounded = true;
            }
            prevPhi = phi;
        }
        const double Rc = rack.tipRounding(phiC).norm();
        if (rounded && !(Rc < rTip && Rc > rStart)) rounded = false;
        if (rounded) rEnd = Rc;
    }
    const double qEnd = rb * rollAngle(rEnd, rb);
    auto angleAt = [&](double R) {
        const double q = rb * rollAngle(R, rb);
        return flank(R) + reliefAngle(p, g, R, minus) + rootReliefAngle(p, rb, alpha, qStart, q);
    };
    auto inv = [&](double xi) {
        const double R = rb * std::sqrt(1 + xi * xi);
        return polar(R, angleAt(R));
    };
    std::vector<std::pair<std::string, double>> cuts;
    const double xStart = rollAngle(rStart, rb), xEnd = rollAngle(rEnd, rb);
    if (p.rootRelief.depth > 0) {
        const double qe = qStart + p.rootRelief.height / std::sin(alpha);
        const double limit = p.relief.depth > 0 ? std::min(reliefStart(p, g, minus), qEnd) : qEnd;
        if (!(qe < limit - GEAR_RACK_TOL * m)) return badValue("rootRelief");
        if (qe / rb > xStart) cuts.push_back({"q", qe / rb});
    }
    if (p.relief.depth > 0) {
        const double qs = reliefStart(p, g, minus);
        if (!(qs > rb * xStart + GEAR_RACK_TOL * m) || !(qs < qEnd)) return badValue("relief");
        cuts.push_back({"i", qs / rb});
        cuts.push_back({"k", xEnd});
    } else {
        cuts.push_back({"i", xEnd});
    }
    double x0 = xStart;
    Point2 a0 = S;
    for (size_t i = 0; i < cuts.size(); ++i) {
        const double x1 = cuts[i].second;
        const double R1 = rb * std::sqrt(1 + x1 * x1);
        const Point2 a1 = i + 1 == cuts.size() && !(p.relief.depth > 0) ? polar(rEnd, angleAt(rEnd))
                          : cuts[i].first == "i"                         ? polar(R1, flank(R1))
                                                                         : inv(x1);
        out.side.segs.push_back(bezierSeg(cuts[i].first, inv, x0, x1, a0, a1, m));
        x0 = x1, a0 = a1;
    }
    double tipHalf = angleAt(rEnd);
    if (rounded) {
        double phiE = phiR;
        if (rack.tipRounding(phiR).norm() > rTip) {
            double lo = phiC, hi = phiR;
            for (int it = 0; it < 100; ++it) {
                const double mid = 0.5 * (lo + hi);
                (rack.tipRounding(mid).norm() < rTip ? lo : hi) = mid;
            }
            phiE = 0.5 * (lo + hi);
        }
        auto tipR = [&](double t) { return rack.tipRounding(t); };
        const Point2 E = rack.tipRounding(phiE);
        out.side.segs.push_back(bezierSeg("h", tipR, phiC, phiE, a0, E, m));
        tipHalf = angleOf(E);
        if (E.norm() < rTip - GEAR_RACK_TOL * m) out.side.segs.push_back(lineSeg("e", E, polar(rTip, tipHalf)));
    }
    out.side.rootHalf = phi0 + turn;
    out.side.tipHalf = tipHalf;
    out.side.rRoot = rf, out.side.rTip = rTip;
    return out;
}

bool shaperRack(const BasicRack& k) {
    return !k.spline && std::abs(k.alpha - 20.0 * PI / 180.0) < 1e-12 && std::abs(k.ha - 1) < 1e-12 && std::abs(k.c - 0.25) < 1e-12;
}

std::optional<ShaperMesh> machineMesh(const Params& p, const Shaper& t) {
    const double al = p.rack.alpha, m = p.m;
    const int dz = p.z - t.z0;
    if (std::abs(t.m - m) > 1e-9 * m || dz < 1) return std::nullopt;
    const double v = 2 * (p.x - t.x0) * std::tan(al) / dz + involute(al);
    if (!(v > 0)) return std::nullopt;
    ShaperMesh s;
    s.tool = t;
    s.d0 = m * t.z0;
    s.da0 = s.d0 + 2 * (GEAR_SHAPER_HA + t.x0) * m;
    s.alphaTw02 = arcInvolute(v);
    s.aw02 = dz * m * std::cos(al) / (2 * std::cos(s.alphaTw02));
    s.dy02 = p.x - t.x0 - (s.aw02 / m - dz / 2.0);
    return s;
}

std::vector<std::string> shaperCuts(const Params& p, double da, const ShaperMesh& s) {
    const double al = p.rack.alpha, db = p.m * p.z * std::cos(al);
    const double aa2 = da > db ? std::acos(db / da) : 0.0;
    std::vector<std::string> out;
    if (da > db) {
        const double rhoA = 0.5 * da * std::sin(aa2), L02 = s.aw02 * std::sin(s.alphaTw02), rb0 = 0.5 * s.d0 * std::cos(al);
        if (L02 + rb0 * s.tool.nuL >= rhoA) out.push_back("fillet");
        else if (s.tool.nuQ >= 0 && L02 + rb0 * s.tool.nuQ > rhoA) out.push_back("thickening");
    }
    const double z0 = s.tool.z0, z2 = p.z, aa0 = std::acos(s.d0 * std::cos(al) / s.da0);
    const double g02 = z0 / z2 * involute(aa0) - involute(aa2) + (1 - z0 / z2) * involute(s.alphaTw02);
    auto delta = [&](double mu) { return z0 / z2 * mu - std::asin(std::clamp(s.da0 / da * std::sin(mu), -1.0, 1.0)) + g02; };
    const double muMax = std::acos(std::clamp((da * da - s.da0 * s.da0 - 4 * s.aw02 * s.aw02) / (4 * s.aw02 * s.da0), -1.0, 1.0));
    bool radial = delta(muMax) < 0;
    if (!radial) {
        const double q = ((da / s.da0) * (da / s.da0) - 1) / ((z2 / z0) * (z2 / z0) - 1);
        const double mu1 = std::acos(std::sqrt(std::clamp(q, 0.0, 1.0)));
        radial = mu1 < muMax && delta(mu1) < 0;
    }
    if (radial) out.push_back("radial");
    return out;
}

struct ShaperPick {
    std::optional<ShaperMesh> mesh;
    std::vector<std::string> cuts;
};
ShaperPick pickShaper(const Params& p, double da) {
    ShaperPick out;
    if (!p.internal || !shaperRack(p.rack)) return out;
    std::vector<ShaperMesh> fit;
    for (const Shaper& t : shaperCatalogue())
        if (auto s = machineMesh(p, t)) fit.push_back(*s);
    std::stable_sort(fit.begin(), fit.end(), [](const ShaperMesh& a, const ShaperMesh& b) {
        return a.d0 != b.d0 ? a.d0 > b.d0 : a.tool.nominal > b.tool.nominal;
    });
    for (const ShaperMesh& s : fit)
        if (shaperCuts(p, da, s).empty()) {
            out.mesh = s;
            return out;
        }
    if (!fit.empty()) out.mesh = fit.back(), out.cuts = shaperCuts(p, da, fit.back());
    return out;
}

struct Fillet {
    Seg seg;
    double rForm = 0, rootHalf = 0;
    double radius = 0;
};
Result<Fillet> shaperFillet(const Params& p, const Geometry& g, const ShaperMesh& s) {
    const double al = p.rack.alpha, m = p.m, z0 = s.tool.z0, z2 = p.z, ra0 = s.da0 / 2, aw = s.aw02;
    const double rb = g.db / 2, Rf = g.df / 2, rLow = std::max(g.da / 2, rb);
    const double aa0 = std::acos(s.d0 * std::cos(al) / s.da0);
    const double psi = m * (PI / 2 + 2 * s.tool.x0 * std::tan(al)) / s.d0 + involute(al) - involute(aa0);
    auto failed = [](const char* d) { return Error("GEAR_PROFILE_FAILED").with("detail", std::string(d)); };
    if (!(psi > 0)) return failed("shaper");
    auto corner = [&](double phi) {
        const double q = psi + phi * (z2 / z0 - 1);
        return Point2(aw * std::cos(phi) + ra0 * std::cos(q), -aw * std::sin(phi) + ra0 * std::sin(q));
    };
    const double phiA = -psi * z0 / z2;
    const double rhoL = 0.5 * s.da0 * std::sin(aa0) + aw * std::sin(s.alphaTw02);
    Fillet out;
    out.rForm = std::hypot(rhoL, rb);
    out.rootHalf = psi * z0 / z2;
    if (!(out.rForm < Rf) || !(out.rForm > std::abs(ra0 - aw))) return failed("form");
    if (!(out.rForm > rLow)) return failed("no involute");
    auto reach = [&](double sg) {
        double lo = 0, hi = PI * z0 / z2;
        for (int it = 0; it < 100; ++it) {
            const double mid = 0.5 * (lo + hi);
            (corner(phiA + sg * mid).norm() > out.rForm ? lo : hi) = mid;
        }
        return phiA + sg * 0.5 * (lo + hi);
    };
    const double phiP = reach(1), phiM = reach(-1);
    const double phiJ = angleOf(corner(phiP)) > angleOf(corner(phiM)) ? phiP : phiM;
    const Point2 J = polar(out.rForm, flankAngle(p, out.rForm));
    if ((corner(phiJ) - J).norm() > 1e-6 * m) return failed("form");
    out.seg = bezierSeg("f", corner, phiA, phiJ, polar(Rf, out.rootHalf), J, m);
    return out;
}

Result<Fillet> arcFillet(const Params& p, const Geometry& g, bool minus) {
    const BasicRack& k = p.rack;
    const double rb = sideBase(p, minus), Rf = g.df / 2, rLow = std::max(g.da / 2, rb);
    double rho = k.rho * p.m;
    auto center = [&](double R) {
        const double beta = flankAngle(p, R, minus);
        const double dBeta = -std::sqrt(std::max(0.0, R * R - rb * rb)) / (R * rb);
        const Point2 radial(std::cos(beta), std::sin(beta)), tang(-std::sin(beta), std::cos(beta));
        const Point2 T = (radial + R * dBeta * tang).normalized();
        Point2 n(-T.y(), T.x());
        if (n.dot(-tang) < 0) n = -n;
        return Point2(polar(R, beta) + rho * n);
    };
    auto h = [&](double R) { return center(R).norm() - (Rf - rho); };
    double Rt = 0, gamma = 0;
    Point2 C = Point2::Zero();
    bool fits = false;
    for (int step = 0; step <= GEAR_FILLET_STEPS && !fits; ++step, rho *= GEAR_FILLET_SHRINK) {
        if (!(h(rLow) < 0 && h(Rf) > 0)) continue;
        double lo = rLow, hi = Rf;
        for (int it = 0; it < 100; ++it) {
            const double mid = 0.5 * (lo + hi);
            (h(mid) > 0 ? hi : lo) = mid;
        }
        Rt = 0.5 * (lo + hi);
        C = center(Rt);
        gamma = angleOf(C);
        fits = symmetricRack(p) ? gamma > 0 : gamma > -PI / p.z;
        if (fits) break;
    }
    if (!fits) return Error("GEAR_FILLET");
    Fillet out;
    out.radius = rho, out.rForm = Rt, out.rootHalf = gamma;
    const Point2 Pa = polar(Rt, flankAngle(p, Rt, minus)), Q = polar(Rf, gamma);
    const bool ccw = cross2(Q - C, Pa - C) > 0;
    out.seg = arcSeg("f", C, rho, Q, Pa, ccw);
    return out;
}

struct InternalSide {
    Side side;
    double rForm = 0;
    double filletRadius = 0;
    bool tipBelowBase = false;
};

Result<InternalSide> internalSide(const Params& p, const Geometry& g, bool minus, double tipShift = 0) {
    const double rb = sideBase(p, minus), Ra = g.da / 2, Rf = g.df / 2, alpha = sideAlpha(p, minus);
    InternalSide out;
    const double rTip = Ra - tipShift;
    out.tipBelowBase = Ra < rb;
    auto f = g.shaper ? shaperFillet(p, g, *g.shaper) : arcFillet(p, g, minus);
    if (!f) return f.error();
    const double Rt = f->rForm, gamma = f->rootHalf;
    out.filletRadius = f->radius;
    out.rForm = Rt;
    const double rInv = std::max(rTip, rb);
    const double xt = rollAngle(Rt, rb), xe = rollAngle(rInv, rb), qt = xt * rb;
    const double turn = rootReliefAngle(p, rb, alpha, qt, qt);
    out.side.segs.push_back(turn != 0 ? transformed(f->seg, turn, false) : f->seg);
    const Point2 Pt = polar(Rt, flankAngle(p, Rt, minus) + turn);
    auto angleAt = [&](double R) {
        return flankAngle(p, R, minus) + reliefAngle(p, g, R, minus) + rootReliefAngle(p, rb, alpha, qt, rb * rollAngle(R, rb));
    };
    auto inv = [&](double xi) {
        const double R = rb * std::sqrt(1 + xi * xi);
        return polar(R, angleAt(R));
    };
    std::vector<std::pair<std::string, double>> cuts;
    if (p.rootRelief.depth > 0) {
        const double qe = qt - p.rootRelief.height / std::sin(alpha);
        const double limit = p.relief.depth > 0 ? std::max(reliefStart(p, g, minus), xe * rb) : xe * rb;
        if (Ra < rb || !(qe > limit + GEAR_RACK_TOL * p.m)) return badValue("rootRelief");
        cuts.push_back({"q", qe / rb});
    }
    if (p.relief.depth > 0) {
        if (Ra < rb) return badValue("relief");
        const double qs = reliefStart(p, g, minus);
        if (!(qs < qt - GEAR_RACK_TOL * p.m)) return badValue("relief");
        cuts.push_back({"i", qs / rb});
        cuts.push_back({"k", xe});
    } else {
        cuts.push_back({"i", xe});
    }
    double x0 = xt;
    Point2 a0 = Pt;
    for (size_t i = 0; i < cuts.size(); ++i) {
        const double x1 = cuts[i].second;
        const double R1 = rb * std::sqrt(1 + x1 * x1);
        const Point2 a1 = i + 1 == cuts.size() && !(p.relief.depth > 0) ? polar(rInv, angleAt(rInv))
                          : cuts[i].first == "i"                         ? polar(R1, flankAngle(p, R1, minus))
                                                                         : inv(x1);
        out.side.segs.push_back(bezierSeg(cuts[i].first, inv, x0, x1, a0, a1, p.m));
        x0 = x1, a0 = a1;
    }
    const double tipAngle = angleAt(rInv);
    if (rTip < rb) out.side.segs.push_back(lineSeg("e", polar(rb, tipAngle), polar(rTip, tipAngle)));
    out.side.rootHalf = gamma + turn;
    out.side.tipHalf = tipAngle;
    out.side.rRoot = Rf, out.side.rTip = rTip;
    return out;
}

struct Built {
    Geometry geo;
    Side plus, minus;
};

Result<std::pair<Side, Side>> sidesOf(const Params& p, const Geometry& g, double tipShift) {
    std::optional<std::pair<RackSide, RackSide>> racks;
    if (!p.internal) {
        auto rk = rackSides(p);
        if (!rk) return rk.error();
        racks = *rk;
    }
    auto one = [&](const Params& q, bool minus) -> Result<Side> {
        if (q.internal) {
            auto s = internalSide(q, g, minus, tipShift);
            if (!s) return s.error();
            return s->side;
        }
        auto s = externalSide(q, g, minus ? racks->second : racks->first, minus, tipShift);
        if (!s) return s.error();
        return s->side;
    };
    auto plus = one(p, false);
    if (!plus) return plus.error();
    if (symmetricRack(p)) return std::make_pair(*plus, *plus);
    Params q = p;
    for (int step = 0; step <= GEAR_FILLET_STEPS; ++step, q.rack.rho *= GEAR_FILLET_SHRINK) {
        auto a = step == 0 ? plus : one(q, false);
        if (!a) return a.error();
        auto b = one(q, true);
        if (!b) return b.error();
        if (!p.internal || a->rootHalf + b->rootHalf >= 0) return std::make_pair(*a, *b);
    }
    return Error("GEAR_FILLET");
}

Result<Geometry> geometryOf(const Params& p, bool checks);

Result<Built> build(const Params& p, double tipShift = 0) {
    auto g = geometryOf(p, true);
    if (!g) return g.error();
    Built b;
    b.geo = *g;
    const double tau = 2 * PI / p.z;
    for (int halving = 0;; ++halving) {
        const double shift = halving > GEAR_TIP_SHIFT_HALVINGS ? 0.0 : tipShift / double(1 << halving);
        auto s = sidesOf(p, *g, shift);
        if (!s) return s.error();
        b.plus = s->first, b.minus = s->second;
        if (shift == 0 || tau - b.plus.tipHalf - b.minus.tipHalf > GEAR_ANGLE_TOL) break;
    }
    return b;
}

void appendMinus(const Side& s, double theta, int k, Loop& out) {
    for (auto it = s.segs.rbegin(); it != s.segs.rend(); ++it) {
        Seg q = reversedSeg(transformed(*it, theta, true));
        q.id = it->id + "m" + std::to_string(k);
        out.push_back(std::move(q));
    }
}
void appendPlus(const Side& s, double theta, int k, Loop& out) {
    for (const auto& seg : s.segs) {
        Seg q = transformed(seg, theta, false);
        q.id = seg.id + "p" + std::to_string(k);
        out.push_back(std::move(q));
    }
}
Seg circleArc(const std::string& id, double R, double from, double to) {
    return arcSeg(id, Point2::Zero(), R, polar(R, from), polar(R, to), to > from);
}

}

namespace {

BasicRack modifiedRack(double aDeg, double aNDeg, double ha, double c, double rho, double sk, double rhoK, double U,
                       const char* designation) {
    const double a = aDeg * PI / 180.0, aN = aNDeg * PI / 180.0;
    if (!(ha > 0)) {
        const double sharp = sk + rhoK * (std::tan(PI / 4 - a / 2) + std::tan(PI / 4 - aN / 2));
        ha = (PI / 2 - sharp) / (std::tan(a) + std::tan(aN));
    }
    BasicRack r{a, ha, c, rho, ha - rhoK * (1 - std::sin(a)) + GEAR_RACK_G, designation};
    r.alphaN = aN, r.rhoK = rhoK, r.undercut = U, r.g = GEAR_RACK_G;
    return r;
}

}

const BasicRack& basicRack(RackType t) {
    static const double a20 = 20.0 * PI / 180.0, k = 1 - std::sin(a20);
    static const BasicRack racks[] = {
        {a20, 1.0, 0.25, 0.38, 1.0, "ГОСТ 13755-2015"},
        {a20, 1.0, 0.25, 0.30, 1.25 - 0.30 * k, "B ГОСТ 13755-2015"},
        {a20, 1.0, 0.25, 0.25, 1.25 - 0.25 * k, "C ГОСТ 13755-2015"},
        {a20, 1.0, 0.40, 0.39, 1.40 - 0.39 * k, "D ГОСТ 13755-2015"},
        modifiedRack(25, 25, 1.0, 0.20328, 0.35208, 0, 0.25, 0.02, "1 ГОСТ 13755-2015"),
        modifiedRack(28, 28, 0.9, 0.18438, 0.34754, 0, 0.25, 0.02, "2 ГОСТ 13755-2015"),
        modifiedRack(22, 22, 0, 0.25, 0.37, 0.35, 0.2, 0, "3 ГОСТ 13755-2015"),
        modifiedRack(33, 20, 0, 0.3, 0.3, 0.35, 0.25, 0.02, "4 ГОСТ 13755-2015"),
    };
    return racks[int(t)];
}

BasicRack splineRack(bool internal, const Spline& s) {
    const double a = 30.0 * PI / 180.0;
    const double ha = internal ? 0.45 : (s.diameterCentring ? 0.55 : 0.45);
    const double hf = internal ? (s.roundRoot ? 0.77 : 0.55) : s.innerCentring ? 0.45 : (s.roundRoot ? 0.83 : 0.55);
    const double full = (PI / 4 * std::cos(a) - hf * std::sin(a)) / (1 - std::sin(a));
    const double rho = s.roundRoot ? std::min(internal ? 0.48 : 0.64, full) : 0.15;
    return {a, ha, hf - ha, rho, hf - rho * (1 - std::sin(a)), "ГОСТ 6033-80", true};
}

double splineShift(double D, double m, int z) { return (D - m * z - 1.1 * m) / (2 * m); }

double involute(double a) { return std::tan(a) - a; }

double sideAlpha(const Params& p, bool minus) {
    const BasicRack& k = p.rack;
    const bool main = minus == p.mainLeft;
    return main || !(k.alphaN > 0) ? k.alpha : k.alphaN;
}

double flankAngle(const Params& p, double R, bool minus) {
    const double al = sideAlpha(p, minus);
    const double d = p.m * p.z, rb = d / 2 * std::cos(al);
    const double t = std::acos(std::clamp(rb / R, -1.0, 1.0));
    const double w = p.m * (PI / 2 + 2 * p.x * std::tan(al));
    if (p.internal) return w / d + involute(al) - involute(t);
    return PI / p.z - (w / d + involute(al) - involute(t));
}

double reliefAngle(const Params& p, const Geometry& g, double R, bool minus) {
    if (!(p.relief.depth > 0) || !(p.relief.height > 0)) return 0;
    const double al = sideAlpha(p, minus);
    const double rb = sideBase(p, minus), hq = p.relief.height / std::sin(al);
    const double q = rb * rollAngle(R, rb), qs = reliefStart(p, g, minus);
    const double u = (p.internal ? qs - q : q - qs) / hq;
    if (u <= 0) return 0;
    return p.relief.depth * std::cos(al) * (p.relief.parabolic ? u * u : u) / rb;
}

double arcInvolute(double v) {
    double a = std::cbrt(3 * v);
    for (int i = 0; i < 60; ++i) {
        const double t = std::tan(a);
        a -= (t - a - v) / (t * t);
        a = std::clamp(a, 1e-9, PI / 2 - 1e-9);
    }
    return a;
}

const std::vector<Shaper>& shaperCatalogue() {
    auto dm = [](int deg, int min) { return (deg + min / 60.0) * PI / 180.0; };
    static const std::vector<Shaper> rows = {
        {25, 4, 1, 26, 0.15, -1, dm(5, 10)}, {25, 4, 1.125, 23, 0.13, -1, dm(3, 30)},
        {25, 4, 1.25, 20, 0.10, -1, dm(0, 21)}, {25, 4, 1.375, 18, 0.08, -1, dm(0, 0)},
        {25, 4, 1.5, 18, 0.08, -1, dm(0, 0)}, {25, 4, 1.75, 14, 0.04, -1, dm(0, 0)},
        {25, 4, 2, 12, 0.02, -1, dm(0, 0)}, {25, 4, 2.25, 12, 0.02, -1, dm(0, 0)},
        {25, 4, 2.5, 10, 0, -1, dm(0, 0)}, {25, 4, 2.75, 10, 0, -1, dm(0, 0)},
        {25, 4, 3, 9, -0.01, -1, dm(0, 0)},
        {38, 4, 1, 38, 0.28, -1, dm(11, 45)}, {38, 4, 1.125, 34, 0.24, -1, dm(10, 16)},
        {38, 4, 1.25, 30, 0.20, -1, dm(8, 22)}, {38, 4, 1.375, 28, 0.18, -1, dm(7, 14)},
        {38, 4, 1.5, 25, 0.15, -1, dm(5, 10)}, {38, 4, 1.75, 22, 0.12, -1, dm(2, 32)},
        {38, 4, 2, 19, 0.09, -1, dm(0, 0)}, {38, 4, 2.25, 16, 0.06, -1, dm(0, 0)},
        {38, 4, 2.5, 15, 0.05, -1, dm(0, 0)}, {38, 4, 2.75, 14, 0.04, -1, dm(0, 0)},
        {38, 4, 3, 12, 0.02, -1, dm(0, 0)}, {38, 4, 3.25, 12, 0.02, -1, dm(0, 0)},
        {38, 4, 3.5, 11, 0.01, -1, dm(0, 0)}, {38, 4, 3.75, 10, 0, -1, dm(0, 0)},
        {38, 4, 4, 10, 0, -1, dm(0, 0)},
        {50, 3, 1, 50, 0.40, -1, dm(14, 47)}, {50, 3, 1.125, 44, 0.34, -1, dm(13, 29)},
        {50, 3, 1.25, 40, 0.30, -1, dm(12, 23)}, {50, 3, 1.375, 36, 0.26, -1, dm(11, 3)},
        {50, 3, 1.5, 34, 0.24, -1, dm(10, 16)}, {50, 3, 1.75, 29, 0.19, -1, dm(7, 49)},
        {50, 3, 2, 25, 0.15, -1, dm(5, 10)}, {50, 3, 2.25, 22, 0.12, -1, dm(2, 32)},
        {50, 3, 2.5, 20, 0.10, -1, dm(0, 21)}, {50, 3, 2.75, 18, 0.08, -1, dm(0, 0)},
        {50, 3, 3, 17, 0.07, -1, dm(0, 0)}, {50, 3, 3.25, 15, 0.05, -1, dm(0, 0)},
        {50, 3, 3.5, 14, 0.04, -1, dm(0, 0)},
        {80, 1, 1, 76, 0.66, dm(21, 22), dm(18, 5)}, {80, 1, 1.125, 67, 0.57, dm(20, 58), dm(17, 14)},
        {80, 1, 1.25, 60, 0.50, dm(20, 33), dm(16, 24)}, {80, 1, 1.375, 56, 0.46, dm(20, 17), dm(15, 49)},
        {80, 1, 1.5, 50, 0.40, dm(19, 47), dm(14, 48)}, {80, 1, 1.75, 43, 0.33, dm(19, 2), dm(13, 14)},
        {80, 1, 2, 38, 0.28, dm(18, 19), dm(11, 45)}, {80, 1, 2.25, 34, 0.24, dm(17, 36), dm(10, 16)},
        {80, 1, 2.5, 30, 0.20, dm(16, 42), dm(8, 22)}, {80, 1, 2.75, 28, 0.18, dm(16, 9), dm(7, 14)},
        {80, 1, 3, 25, 0.15, dm(15, 9), dm(5, 10)}, {80, 1, 3.25, 24, 0.14, dm(14, 46), dm(4, 22)},
        {80, 1, 3.5, 22, 0.12, dm(13, 53), dm(2, 32)}, {80, 1, 3.75, 20, 0.10, dm(12, 50), dm(0, 21)},
        {80, 1, 4, 19, 0.09, dm(12, 13), dm(0, 0)}, {80, 1, 4.25, 18, 0.08, dm(11, 33), dm(0, 0)},
        {80, 1, 4.5, 17, 0.07, dm(10, 47), dm(0, 0)}, {80, 1, 5, 16, 0.06, dm(9, 56), dm(0, 0)},
        {100, 1, 1, 100, 0.90, dm(22, 6), dm(19, 36)}, {100, 1, 1.125, 90, 0.80, dm(21, 51), dm(19, 4)},
        {100, 1, 1.25, 80, 0.70, dm(21, 31), dm(18, 24)}, {100, 1, 1.375, 73, 0.63, dm(21, 15), dm(17, 50)},
        {100, 1, 1.5, 68, 0.58, dm(21, 1), dm(17, 20)}, {100, 1, 1.75, 58, 0.48, dm(20, 25), dm(16, 7)},
        {100, 1, 2, 50, 0.40, dm(19, 47), dm(14, 48)}, {100, 1, 2.25, 45, 0.35, dm(19, 16), dm(13, 43)},
        {100, 1, 2.5, 40, 0.30, dm(18, 38), dm(12, 23)}, {100, 1, 2.75, 36, 0.26, dm(17, 59), dm(11, 3)},
        {100, 1, 3, 34, 0.24, dm(17, 36), dm(10, 16)}, {100, 1, 3.25, 31, 0.21, dm(16, 57), dm(8, 54)},
        {100, 1, 3.5, 28, 0.18, dm(16, 9), dm(7, 14)}, {100, 1, 3.75, 27, 0.17, dm(15, 50), dm(6, 36)},
        {100, 1, 4, 25, 0.15, dm(15, 9), dm(5, 10)}, {100, 1, 4.25, 24, 0.14, dm(14, 46), dm(4, 22)},
        {100, 1, 4.5, 22, 0.12, dm(13, 53), dm(2, 32)}, {100, 1, 5, 20, 0.10, dm(12, 50), dm(0, 21)},
        {100, 1, 5.5, 18, 0.08, dm(11, 33), dm(0, 0)}, {100, 1, 6, 17, 0.07, dm(10, 47), dm(0, 0)},
        {100, 1, 6.5, 16, 0.06, dm(9, 56), dm(0, 0)}, {100, 1, 7, 16, 0.06, dm(9, 56), dm(0, 0)},
        {100, 1, 8, 14, 0.04, dm(7, 52), dm(0, 0)},
        {125, 1, 2, 62, 0.52, dm(20, 41), dm(16, 39)}, {125, 1, 2.25, 56, 0.46, dm(20, 17), dm(15, 49)},
        {125, 1, 2.5, 50, 0.40, dm(19, 47), dm(14, 48)}, {125, 1, 2.75, 46, 0.36, dm(19, 23), dm(13, 57)},
        {125, 1, 3, 42, 0.32, dm(18, 54), dm(12, 58)}, {125, 1, 3.25, 38, 0.28, dm(18, 19), dm(11, 45)},
        {125, 1, 3.5, 36, 0.26, dm(17, 59), dm(11, 3)}, {125, 1, 3.75, 34, 0.24, dm(17, 36), dm(10, 16)},
        {125, 1, 4, 31, 0.21, dm(16, 57), dm(8, 54)}, {125, 1, 4.5, 28, 0.18, dm(16, 9), dm(7, 14)},
        {125, 1, 5, 25, 0.15, dm(15, 9), dm(5, 10)}, {125, 1, 5.5, 23, 0.13, dm(14, 21), dm(3, 30)},
        {125, 1, 6, 21, 0.11, dm(13, 23), dm(1, 30)}, {125, 1, 6.5, 19, 0.09, dm(12, 13), dm(0, 0)},
        {125, 1, 7, 18, 0.08, dm(11, 33), dm(0, 0)}, {125, 1, 8, 16, 0.06, dm(9, 56), dm(0, 0)},
        {125, 1, 9, 14, 0.04, dm(7, 52), dm(0, 0)}, {125, 1, 10, 14, 0.04, dm(7, 52), dm(0, 0)},
        {160, 1, 6, 27, 0.17, dm(15, 50), dm(6, 36)}, {160, 1, 6.5, 25, 0.15, dm(15, 9), dm(5, 10)},
        {160, 1, 7, 23, 0.13, dm(14, 21), dm(3, 30)}, {160, 1, 8, 20, 0.10, dm(12, 50), dm(0, 21)},
        {160, 1, 9, 18, 0.08, dm(11, 33), dm(0, 0)}, {160, 1, 10, 16, 0.06, dm(9, 56), dm(0, 0)},
        {200, 1, 8, 25, 0.15, dm(15, 9), dm(5, 10)}, {200, 1, 9, 22, 0.12, dm(13, 53), dm(2, 32)},
        {200, 1, 10, 20, 0.10, dm(12, 50), dm(0, 21)}, {200, 1, 11, 18, 0.08, dm(11, 33), dm(0, 0)},
        {200, 1, 12, 17, 0.07, dm(10, 47), dm(0, 0)},
    };
    return rows;
}

namespace {

struct Mesh {
    double alphaW = 0, aw = 0, dy = 0;
};
Result<Mesh> meshOf(const Params& p) {
    const Mate& q = *p.mate;
    const double al = p.rack.alpha, m = p.m;
    Mesh out;
    if (p.internal && q.internal) return badValue("mate");
    if (!p.internal && !q.internal) {
        const double xs = p.x + q.x, zs = double(p.z + q.z);
        const double v = 2 * xs * std::tan(al) / zs + involute(al);
        if (!(v > 0) || zs <= 0) return badValue("mate");
        out.alphaW = arcInvolute(v);
        const double a = zs * m / 2;
        out.aw = a * std::cos(al) / std::cos(out.alphaW);
        out.dy = xs - (out.aw - a) / m;
        return out;
    }
    const int zW = p.internal ? p.z : q.z, zP = p.internal ? q.z : p.z;
    const double xW = p.internal ? p.x : q.x, xP = p.internal ? q.x : p.x;
    if (zW - zP < 1) return badValue("mate");
    const double v = 2 * (xW - xP) * std::tan(al) / double(zW - zP) + involute(al);
    if (!(v > 0)) return badValue("mate");
    out.alphaW = arcInvolute(v);
    out.aw = double(zW - zP) * m * std::cos(al) / (2 * std::cos(out.alphaW));
    return out;
}

struct InternalTip {
    double da = 0, df = 0, dy = 0;
    std::optional<ShaperMesh> shaper;
    std::vector<std::string> cuts;
};
InternalTip internalTip(const Params& p, double aw) {
    const BasicRack& k = p.rack;
    const double m = p.m, d = m * p.z;
    InternalTip t;
    double da = d - 2 * m * (k.ha - p.x);
    if (p.mate) {
        t.dy = (p.x - p.mate->x) - (aw - (p.z - p.mate->z) * m / 2) / m;
        da = d - 2 * m * (k.ha - p.x + t.dy - (0.25 - 0.125 * p.x));
    }
    ShaperPick pick = pickShaper(p, da);
    if (pick.mesh) {
        t.shaper = pick.mesh, t.cuts = std::move(pick.cuts);
        t.da = da;
        t.df = 2 * pick.mesh->aw02 + pick.mesh->da0;
        return t;
    }
    t.dy = 0;
    t.da = d - 2 * m * (k.ha - p.x - (p.mate ? GEAR_INTERNAL_TIP_REDUCTION : 0.0));
    t.df = d + 2 * m * (k.ha + k.c + p.x);
    return t;
}

Result<Geometry> geometryOf(const Params& p, bool checks) {
    const BasicRack& k = p.rack;
    if (!(p.m > 0) || !std::isfinite(p.m)) return badValue("module");
    const int zMinAllowed = k.spline ? GEAR_MIN_TEETH_SPLINE : p.internal ? GEAR_MIN_TEETH_INTERNAL : GEAR_MIN_TEETH;
    if (p.z < zMinAllowed || p.z > GEAR_MAX_TEETH) return badValue("teeth");
    if (!std::isfinite(p.x) || std::abs(p.x) > GEAR_MAX_SHIFT) return badValue("shift");
    const Relief& rl = p.relief;
    if (!std::isfinite(rl.depth) || !std::isfinite(rl.height) || rl.depth < 0 || rl.height < 0 || (rl.depth > 0) != (rl.height > 0))
        return badValue("relief");
    const Relief& rr = p.rootRelief;
    if (!std::isfinite(rr.depth) || !std::isfinite(rr.height) || rr.depth < 0 || rr.height < 0 || (rr.depth > 0) != (rr.height > 0))
        return badValue("rootRelief");
    const bool sym = symmetricRack(p);
    const double xt = sym ? 2 * p.x * std::tan(k.alpha) : p.x * (std::tan(sideAlpha(p, false)) + std::tan(sideAlpha(p, true)));
    Geometry g;
    const double m = p.m;
    if (p.mate) {
        if (p.mate->z < 1) return badValue("mate");
        auto mesh = meshOf(p);
        if (!mesh) return mesh.error();
        g.alphaW = mesh->alphaW, g.aw = mesh->aw, g.dy = mesh->dy;
    }
    g.d = m * p.z;
    g.db = g.d * std::cos(k.alpha);
    g.mt = m, g.alphaT = k.alpha;
    g.p = PI * m;
    std::vector<std::string> cuts;
    if (p.internal) {
        const InternalTip t = internalTip(p, g.aw);
        g.shaper = t.shaper, g.da = t.da, g.df = t.df;
        if (t.shaper) g.dy = t.dy;
        cuts = t.cuts;
        g.e = m * (PI / 2 + xt);
        g.s = g.p - g.e;
        const double Rlow = std::max(g.da / 2, g.db / 2);
        if (sym) g.sa = g.da / 2 * (2 * PI / p.z - 2 * (flankAngle(p, Rlow) + reliefAngle(p, g, Rlow)));
        else {
            double half = 0;
            for (bool minus : {false, true}) {
                const double R = std::max(g.da / 2, sideBase(p, minus));
                half += flankAngle(p, R, minus) + reliefAngle(p, g, R, minus);
            }
            g.sa = g.da / 2 * (2 * PI / p.z - half);
        }
        if (g.da / 2 < g.db / 2) g.warnings.push_back(Error("GEAR_TIP_BELOW_BASE"));
    } else {
        double shorten = g.dy;
        if (p.mate && p.mate->internal) {
            Params w;
            w.m = m, w.z = p.mate->z, w.x = p.mate->x, w.internal = true, w.rack = k, w.mate = Mate{p.z, p.x, false};
            const InternalTip t = internalTip(w, g.aw);
            if (t.shaper) g.dy = t.dy, shorten = t.shaper->dy02 - t.dy;
        }
        g.da = g.d + 2 * m * (k.ha + p.x - shorten);
        g.df = g.d - 2 * m * (k.ha + k.c - p.x);
        g.s = m * (PI / 2 + xt);
        g.e = g.p - g.s;
        if (sym) g.sa = g.da * (PI / p.z - flankAngle(p, g.da / 2) - reliefAngle(p, g, g.da / 2));
        else
            g.sa = g.da / 2 * (2 * PI / p.z - flankAngle(p, g.da / 2, false) - reliefAngle(p, g, g.da / 2, false) -
                               flankAngle(p, g.da / 2, true) - reliefAngle(p, g, g.da / 2, true));
        g.zMin = 2 * (k.hFf - p.x) / (std::sin(k.alpha) * std::sin(k.alpha));
    }
    if (g.sa <= 0) return Error("GEAR_POINTED");
    if (g.sa < GEAR_MIN_TIP_FACTOR * m) g.warnings.push_back(Error("GEAR_THIN_TIP").with("actual", g.sa));
    if (p.internal) {
        auto s = internalSide(p, g, p.mainLeft);
        if (!s) return s.error();
        g.rForm = s->rForm;
        if (!k.spline && !g.shaper && s->filletRadius < k.rho * m * (1 - 1e-12)) g.warnings.push_back(Error("GEAR_FILLET_REDUCED").with("actual", s->filletRadius));
        for (const std::string& c : cuts) g.warnings.push_back(Error("GEAR_SHAPER_CUT").with("detail", c));
    } else {
        auto racks = rackSides(p);
        if (!racks) return racks.error();
        auto s = externalSide(p, g, p.mainLeft ? racks->second : racks->first, p.mainLeft);
        if (!s) return s.error();
        g.rForm = s->rForm;
        g.undercut = s->undercut || p.z < g.zMin * (1 - 1e-12);
        if (g.undercut) g.warnings.insert(g.warnings.begin(), Error("GEAR_UNDERCUT").with("teeth", double(p.z)).with("expected", g.zMin));
    }
    if (!checks || !p.mate) return g;
    Params mp;
    mp.m = p.m, mp.z = p.mate->z, mp.x = p.mate->x, mp.internal = p.mate->internal, mp.rack = p.rack;
    mp.mate = Mate{p.z, p.x, p.internal};
    auto mg = geometryOf(mp, false);
    if (!mg) return Error("GEAR_BAD_VALUE").with("name", std::string("mate")).with("detail", mg.error().code);
    const double L = g.aw * std::sin(g.alphaW);
    auto qa = [](const Geometry& x) {
        const double rb = x.db / 2, ra = std::max(x.da / 2, rb);
        return std::sqrt(std::max(0.0, ra * ra - rb * rb));
    };
    auto ql = [](const Geometry& x) {
        const double rb = x.db / 2;
        return std::sqrt(std::max(0.0, x.rForm * x.rForm - rb * rb));
    };
    const double tol = GEAR_RACK_TOL * m;
    auto interference = [&](const char* who, double rhoP, double rhoL) {
        g.warnings.push_back(Error("GEAR_INTERFERENCE").with("detail", std::string(who)).with("actual", rhoP).with("expected", rhoL));
    };
    double eps = 0;
    if (!p.internal && !mp.internal) {
        const double own = L - qa(*mg), mate = L - qa(g);
        if (own < ql(g) - tol) interference("gear", own, ql(g));
        if (mate < ql(*mg) - tol) interference("mate", mate, ql(*mg));
        eps = qa(g) + qa(*mg) - L;
    } else {
        const Geometry& P = p.internal ? *mg : g;
        const Geometry& W = p.internal ? g : *mg;
        const double onP = qa(W) - L, onW = L + qa(P);
        const bool badP = onP < ql(P) - tol, badW = onW > ql(W) + tol;
        if (p.internal ? badW : badP) interference("gear", p.internal ? onW : onP, ql(p.internal ? W : P));
        if (p.internal ? badP : badW) interference("mate", p.internal ? onP : onW, ql(p.internal ? P : W));
        const double u = double(p.internal ? mp.z : p.z) / double(p.internal ? p.z : mp.z);
        const double aa1 = std::acos(std::min(1.0, P.db / P.da)), aa2 = W.da > W.db ? std::acos(W.db / W.da) : 0.0;
        const double g12 = u * involute(aa1) - involute(aa2) + (1 - u) * involute(g.alphaW);
        const double muMax = std::acos(std::clamp((W.da * W.da - P.da * P.da - 4 * g.aw * g.aw) / (4 * g.aw * P.da), -1.0, 1.0));
        const double delta = u * muMax - std::asin(std::clamp(P.da / W.da * std::sin(muMax), -1.0, 1.0)) + g12;
        if (!(delta > 0)) g.warnings.push_back(Error("GEAR_TIP_INTERFERENCE").with("actual", delta).with("expected", 0.0));
        eps = qa(P) - qa(W) + L;
    }
    g.epsilon = eps / (PI * m * std::cos(k.alpha));
    if (p.beta > 0 && p.width > 0) g.epsilonBeta = p.width * std::sin(p.beta) / (PI * m * std::cos(p.beta));
    g.epsilon += g.epsilonBeta;
    if (g.epsilon < GEAR_MIN_CONTACT_RATIO) g.warnings.push_back(Error("GEAR_CONTACT_RATIO").with("actual", g.epsilon).with("expected", GEAR_MIN_CONTACT_RATIO));
    return g;
}

}

bool badHelix(const Params& p) {
    return !std::isfinite(p.beta) || p.beta < 0 || p.beta >= GEAR_MAX_HELIX || (p.beta > 0 && p.rack.spline);
}

Params transverse(const Params& p) {
    if (p.beta == 0) return p;
    const double c = std::cos(p.beta);
    Params q = p;
    q.m = p.m / c;
    q.x = p.x * c;
    BasicRack& k = q.rack;
    k.alpha = std::atan(std::tan(p.rack.alpha) / c);
    if (p.rack.alphaN > 0) k.alphaN = std::atan(std::tan(p.rack.alphaN) / c);
    k.ha *= c, k.c *= c, k.rho *= c, k.hFf *= c, k.rhoK *= c, k.undercut *= c, k.g *= c;
    if (q.mate) q.mate->x *= c;
    return q;
}

Result<Geometry> geometry(const Params& p) {
    if (badHelix(p)) return badValue("helix");
    return geometryOf(transverse(p), true);
}

int sectorTeeth(int z, double angle) { return int(std::floor(angle * z / (2 * PI) + GEAR_ANGLE_TOL)); }

Result<Loop> outline(const Params& pIn, double phase, double tipShift) {
    if (badHelix(pIn)) return badValue("helix");
    const Params p = transverse(pIn);
    auto b = build(p, tipShift);
    if (!b) return b.error();
    const double tau = 2 * PI / p.z;
    const Side &P = b->plus, &M = b->minus;
    Loop out;
    for (int k = 1; k <= p.z; ++k) {
        const double theta = phase + (k - 0.5) * tau;
        out.push_back(circleArc("t" + std::to_string(k), P.rTip, theta - tau + P.tipHalf, theta - M.tipHalf));
        appendMinus(M, theta, k, out);
        if (P.rootHalf + M.rootHalf > 2 * GEAR_ANGLE_TOL)
            out.push_back(circleArc("r" + std::to_string(k), P.rRoot, theta - M.rootHalf, theta + P.rootHalf));
        appendPlus(P, theta, k, out);
    }
    return out;
}

Result<Section> toolSection(const Params& pIn, const Layout& layout, double aux, double tipShift) {
    if (badHelix(pIn)) return badValue("helix");
    const Params p = transverse(pIn);
    auto b = build(p, tipShift);
    if (!b) return b.error();
    const Side &P = b->plus, &M = b->minus;
    if (!(p.internal ? aux > 0 && aux < P.rTip : aux > P.rTip)) return badValue("aux");
    Section out;
    if (!layout.sector) {
        auto o = outline(pIn, layout.phase, tipShift);
        if (!o) return o.error();
        Seg c;
        c.kind = Seg::Kind::Circle;
        c.id = "w1";
        c.radius = aux;
        c.a = c.b = Point2(aux, 0);
        if (p.internal) out.outer = std::move(*o), out.holes.push_back({c});
        else out.outer = {c}, out.holes.push_back(std::move(*o));
        out.teeth = p.z;
        return out;
    }
    if (!(layout.angle > 0) || layout.angle >= 2 * PI - GEAR_ANGLE_TOL) return badValue("sector");
    const int n = sectorTeeth(p.z, layout.angle);
    if (n < 1) return Error("GEAR_SECTOR_EMPTY").with("teeth", double(p.z));
    const double tau = 2 * PI / p.z, mid = (P.rootHalf - M.rootHalf) / 2, t0 = layout.start, t1 = layout.start + n * tau;
    Loop& L = out.outer;
    const bool land = P.rootHalf + M.rootHalf > 2 * GEAR_ANGLE_TOL;
    if (land) L.push_back(circleArc("r1", P.rRoot, t0 + mid, t0 + P.rootHalf));
    appendPlus(P, t0, 1, L);
    for (int k = 1; k <= n; ++k) {
        const double theta = t0 + k * tau;
        L.push_back(circleArc("t" + std::to_string(k), P.rTip, theta - tau + P.tipHalf, theta - M.tipHalf));
        appendMinus(M, theta, k + 1, L);
        if (k < n) {
            if (land) L.push_back(circleArc("r" + std::to_string(k + 1), P.rRoot, theta - M.rootHalf, theta + P.rootHalf));
            appendPlus(P, theta, k + 1, L);
        }
    }
    if (land) L.push_back(circleArc("r" + std::to_string(n + 1), P.rRoot, t1 - M.rootHalf, t1 + mid));
    L.push_back(lineSeg("w2", polar(P.rRoot, t1 + mid), polar(aux, t1 + mid)));
    L.push_back(circleArc("w1", aux, t1 + mid, t0 + mid));
    L.push_back(lineSeg("w3", polar(aux, t0 + mid), polar(P.rRoot, t0 + mid)));
    out.teeth = n;
    return out;
}

Result<Section> rackSection(const Params& pIn, int n) {
    if (!(pIn.m > 0) || !std::isfinite(pIn.m)) return badValue("module");
    if (badHelix(pIn)) return badValue("helix");
    if (n < 1 || n > GEAR_MAX_TEETH) return badValue("teeth");
    const Params p = transverse(pIn);
    const BasicRack& k = p.rack;
    const double m = p.m, pt = PI * m, ta = std::tan(k.alpha);
    const double hm = pIn.rack.ha * pIn.m, yTip = hm, yRoot = -(pIn.rack.ha + pIn.rack.c) * pIn.m;
    const double yJoin = yTip + pIn.m, yBar = yTip + 2 * pIn.m;
    auto half = [&](double y) { return pt / 4 + y * ta; };
    const double wRoot = half(yRoot);
    if (!(wRoot > GEAR_RACK_TOL * m)) return Error("GEAR_PROFILE_FAILED").with("detail", std::string("rack"));
    const double turn = PI / 2 - k.alpha;
    double rho = pIn.rack.rho * pIn.m;
    double t = rho * std::tan(turn / 2);
    if (t > wRoot * (1 - 1e-9)) t = wRoot * (1 - 1e-9), rho = t / std::tan(turn / 2);
    const Vec2 up(std::sin(k.alpha), std::cos(k.alpha));
    Section out;
    Loop& L = out.outer;
    Point2 prev;
    for (int j = 0; j <= n; ++j) {
        const double c = j * pt;
        const std::string id = std::to_string(j);
        const Point2 a(c - half(yJoin), yJoin), b(c + half(yJoin), yJoin);
        if (j > 0) L.push_back(lineSeg("t" + id, prev, a));
        const Point2 cl(c - wRoot, yRoot), cr(c + wRoot, yRoot);
        const Vec2 upL(-up.x(), up.y());
        const Point2 fl1 = cl + upL * t, fl2 = cl + Vec2(t, 0), fr1 = cr - Vec2(t, 0), fr2 = cr + up * t;
        const bool arc = rho > GEAR_RACK_TOL * m;
        L.push_back(lineSeg("lm" + id, a, arc ? fl1 : cl));
        if (arc) L.push_back(arcSeg("fm" + id, Point2(fl2.x(), yRoot + rho), rho, fl1, fl2, true));
        L.push_back(lineSeg("r" + id, arc ? fl2 : cl, arc ? fr1 : cr));
        if (arc) L.push_back(arcSeg("fp" + id, Point2(fr1.x(), yRoot + rho), rho, fr1, fr2, true));
        L.push_back(lineSeg("lp" + id, arc ? fr2 : cr, b));
        prev = b;
    }
    const Point2 start = L.front().a;
    L.push_back(lineSeg("w2", prev, Point2(prev.x(), yBar)));
    L.push_back(lineSeg("w1", Point2(prev.x(), yBar), Point2(start.x(), yBar)));
    L.push_back(lineSeg("w3", Point2(start.x(), yBar), start));
    out.teeth = n;
    return out;
}

double loopArea(const Loop& loop) {
    double A = 0;
    for (const auto& s : loop) {
        switch (s.kind) {
            case Seg::Kind::Line: A += 0.5 * cross2(s.a, s.b); break;
            case Seg::Kind::Circle: A += PI * s.radius * s.radius; break;
            case Seg::Kind::Arc: {
                const double ta = angleOf(s.a - s.center), tb = angleOf(s.b - s.center);
                const double sweep = s.ccw ? geom2::ccwSweepPositive(ta, tb) : -geom2::ccwSweepPositive(tb, ta);
                const double r = s.radius, cx = s.center.x(), cy = s.center.y();
                A += 0.5 * (r * r * sweep + cx * r * (std::sin(ta + sweep) - std::sin(ta)) - cy * r * (std::cos(ta + sweep) - std::cos(ta)));
                break;
            }
            case Seg::Kind::Spline: {
                const spline::Flat f = spline::expand(s.curve);
                A += spline::greenArea(f, f.a, f.b);
                break;
            }
        }
    }
    return A;
}

Point2 segPoint(const Seg& s, double u) {
    switch (s.kind) {
        case Seg::Kind::Line: return s.a + u * (s.b - s.a);
        case Seg::Kind::Circle: return s.center + polar(s.radius, 2 * PI * u);
        case Seg::Kind::Arc: {
            const double ta = angleOf(s.a - s.center), tb = angleOf(s.b - s.center);
            const double sweep = s.ccw ? geom2::ccwSweepPositive(ta, tb) : -geom2::ccwSweepPositive(tb, ta);
            return s.center + polar(s.radius, ta + u * sweep);
        }
        case Seg::Kind::Spline: {
            const spline::Flat f = spline::expand(s.curve);
            return spline::eval(f, f.a + u * (f.b - f.a));
        }
    }
    return s.a;
}

std::optional<double> moduleFromDiametralPitch(double P) {
    if (!std::isfinite(P) || P <= 0) return std::nullopt;
    return GEAR_INCH_MM / P;
}

std::optional<double> diametralPitchFromModule(double m) {
    if (!std::isfinite(m) || m <= 0) return std::nullopt;
    return GEAR_INCH_MM / m;
}

namespace {
std::string trimmed(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}
bool simpleOperand(const std::string& s) {
    if (s.empty()) return false;
    for (const char ch : s)
        if (!(std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '.' || (static_cast<unsigned char>(ch) >= 0x80))) return false;
    return true;
}
}

std::string diametralPitchModuleExpr(const std::string& P) {
    const std::string p = trimmed(P);
    return simpleOperand(p) ? "25.4 mm / " + p : "25.4 mm / (" + p + ")";
}

std::optional<std::string> diametralPitchOf(const std::string& moduleExpr) {
    const std::string e = trimmed(moduleExpr);
    static const std::string head = "25.4 mm";
    if (e.compare(0, head.size(), head) != 0) return std::nullopt;
    std::string rest = trimmed(e.substr(head.size()));
    if (rest.empty() || rest[0] != '/') return std::nullopt;
    rest = trimmed(rest.substr(1));
    if (simpleOperand(rest)) return rest;
    if (rest.size() >= 2 && rest.front() == '(' && rest.back() == ')') {
        int depth = 0;
        for (size_t i = 0; i < rest.size(); ++i) {
            depth += rest[i] == '(' ? 1 : rest[i] == ')' ? -1 : 0;
            if (depth == 0 && i + 1 < rest.size()) return std::nullopt;
        }
        const std::string inner = trimmed(rest.substr(1, rest.size() - 2));
        if (!inner.empty()) return inner;
    }
    return std::nullopt;
}

}
