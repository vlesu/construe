// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cutsim/cutsim_internal.h"
#include "cutsim/stock.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>

namespace construe::cutsim {

namespace {

std::vector<std::pair<double, double>> bodyProfile(const toolpath::ToolShape& t, double dh) {
    std::vector<std::pair<double, double>> out;
    const double L = toolpath::totalLength(t);
    const int n = std::max(2, int(std::ceil(L / std::max(dh, 0.05))));
    for (int k = 0; k <= n; ++k) {
        const double h = L * k / n;
        out.emplace_back(h, toolpath::bodyRadiusAt(t, h));
    }
    return out;
}

bool touches(const Stock& s, const std::vector<std::pair<double, double>>& prof, double R, const Point3& q, bool rapid, Point3& at) {
    double rMax = 0;
    for (const auto& [h, r] : prof) rMax = std::max(rMax, r);
    const auto rr = s.rays(2);
    const double st = s.step();
    const int i0 = std::max(0, int(std::floor((q.x() - rMax - s.bounds().min().x()) / st - 0.5)));
    const int i1 = std::min(rr[0] - 1, int(std::ceil((q.x() + rMax - s.bounds().min().x()) / st - 0.5)));
    const int j0 = std::max(0, int(std::floor((q.y() - rMax - s.bounds().min().y()) / st - 0.5)));
    const int j1 = std::min(rr[1] - 1, int(std::ceil((q.y() + rMax - s.bounds().min().y()) / st - 0.5)));
    for (int i = i0; i <= i1; ++i)
        for (int j = j0; j <= j1; ++j) {
            const Intervals& iv = s.ray(2, i, j);
            if (iv.empty()) continue;
            const Point2 c = s.rayCentre(2, i, j);
            const double d = std::hypot(c.x() - q.x(), c.y() - q.y());
            if (d > rMax || (!rapid && d <= R)) continue;
            for (size_t k = 0; k + 1 < prof.size(); ++k) {
                if (prof[k].second + 1e-12 < d && prof[k + 1].second + 1e-12 < d) continue;
                const double z0 = q.z() + prof[k].first + CUTSIM_COLLISION_CLEAR, z1 = q.z() + prof[k + 1].first;
                for (const auto& [a, b] : iv)
                    if (a < z1 && b > z0) {
                        at = Point3(c.x(), c.y(), std::max(a, z0));
                        return true;
                    }
            }
        }
    return false;
}

}

Simulation::Simulation(Stock stock, const toolpath::Toolpath& path, const toolpath::ToolShape& tool, const Point3& start, double chord)
    : stock_(std::move(stock)), tool_(tool), segments_(toolpath::expand(path, start, chord)), start_(start) {}

bool Simulation::advance(size_t count) {
    const auto prof = bodyProfile(tool_, stock_.step() / 2);
    const double R = tool_.diameter / 2;
    for (size_t n = 0; n < count && next_ < segments_.size(); ++n, ++next_) {
        const toolpath::Segment& sg = segments_[next_];
        const bool known = std::any_of(collisions_.begin(), collisions_.end(), [&](const Collision& c) { return c.move == sg.move; });
        if (!known) {
            const double len = (sg.b - sg.a).norm();
            const int ns = std::max(1, int(std::ceil(len / (stock_.step() * CUTSIM_SAMPLE_SHARE * 4))));
            for (int k = 0; k <= ns; ++k) {
                Point3 at;
                if (touches(stock_, prof, R, sg.a + (sg.b - sg.a) * (double(k) / ns), sg.rapid, at)) {
                    collisions_.push_back({sg.move, sg.rapid ? "rapid" : "holder", at});
                    break;
                }
            }
        }
        if (!sg.rapid) stock_.cut(tool_, sg.a, sg.b);
    }
    return next_ < segments_.size();
}

void Simulation::run(const Cancel* cancel) {
    while (!cancelled(cancel) && advance(CUTSIM_BATCH)) {
    }
}

size_t Simulation::currentMove() const { return next_ < segments_.size() ? segments_[next_].move : segments_.empty() ? 0 : segments_.back().move + 1; }

Point3 Simulation::tool() const { return next_ == 0 ? start_ : segments_[next_ - 1].b; }

TurnStock TurnStock::bar(double z0, double z1, double ro, double ri, double dz) {
    TurnStock t;
    if (z1 < z0) std::swap(z0, z1);
    t.z0_ = z0;
    t.dz_ = dz;
    const size_t n = size_t(std::max(1.0, std::ceil((z1 - z0) / dz - 1e-9)));
    t.dz_ = (z1 - z0) / double(n);
    t.outer_.assign(n, ro);
    t.inner_.assign(n, ri);
    return t;
}

TurnStock TurnStock::fromProfile(const std::vector<Point2>& outer, const std::vector<Point2>& bore, double z0, double z1, double dz) {
    TurnStock t = bar(z0, z1, 0, 0, dz);
    auto at = [](const std::vector<Point2>& p, double z) {
        double best = 0;
        bool any = false;
        for (size_t i = 0; i + 1 < p.size(); ++i) {
            const double lo = std::min(p[i].x(), p[i + 1].x()), hi = std::max(p[i].x(), p[i + 1].x());
            if (z < lo || z > hi) continue;
            const double r = hi - lo < 1e-12 ? std::max(p[i].y(), p[i + 1].y()) : p[i].y() + (z - p[i].x()) / (p[i + 1].x() - p[i].x()) * (p[i + 1].y() - p[i].y());
            best = any ? std::max(best, r) : r;
            any = true;
        }
        return any ? best : 0.0;
    };
    for (size_t i = 0; i < t.outer_.size(); ++i) {
        t.outer_[i] = at(outer, t.z(i));
        t.inner_[i] = bore.empty() ? 0 : at(bore, t.z(i));
    }
    return t;
}

void TurnStock::cut(double noseRadius, const Point3& a, const Point3& b, bool internal) {
    const double rn = std::max(noseRadius, 0.0);
    const double span = std::max(std::abs(b.z() - a.z()), std::abs(b.x() - a.x()));
    const int ns = std::max(1, int(std::ceil(span / (dz_ / 2))));
    for (int k = 0; k <= ns; ++k) {
        const Point3 q = a + (b - a) * (double(k) / ns);
        const double zc = q.z(), rc = q.x();
        const long i0 = std::max(0L, long(std::floor((zc - rn - z0_) / dz_ - 0.5)));
        const long iEnd = long(outer_.size()) - 1;
        for (long i = i0; i <= iEnd; ++i) {
            const double dzz = z(size_t(i)) - zc;
            if (dzz < -rn) continue;
            const double h = dzz >= 0 ? rn : std::sqrt(std::max(0.0, rn * rn - dzz * dzz));
            if (internal) {
                inner_[size_t(i)] = std::max(inner_[size_t(i)], rc + h);
            } else {
                outer_[size_t(i)] = std::min(outer_[size_t(i)], rc - h);
            }
        }
    }
}

void TurnStock::cutGroove(double width, double noseRadius, const Point3& a, const Point3& b) {
    const double rn = std::max(noseRadius, 0.0), half = std::max(width, 0.0) / 2;
    const double span = std::max(std::abs(b.z() - a.z()), std::abs(b.x() - a.x()));
    const int ns = std::max(1, int(std::ceil(span / (dz_ / 2))));
    for (int k = 0; k <= ns; ++k) {
        const Point3 q = a + (b - a) * (double(k) / ns);
        for (size_t i = 0; i < outer_.size(); ++i)
            if (std::abs(z(i) - q.z()) <= half + 1e-9) outer_[i] = std::min(outer_[i], q.x() - rn);
    }
}

double TurnStock::volume() const {
    double v = 0;
    for (size_t i = 0; i < outer_.size(); ++i) {
        const double ro = std::max(outer_[i], 0.0), ri = std::clamp(inner_[i], 0.0, ro);
        v += PI * (ro * ro - ri * ri) * dz_;
    }
    return v;
}

Comparison compareTurn(const TurnStock& rest, const TurnStock& part, double tolerance) {
    Comparison c;
    const size_t n = std::min(rest.size(), part.size());
    for (size_t i = 0; i < n; ++i) {
        const double z = rest.z(i);
        const bool solid = part.outer(i) > part.inner(i) + 1e-9;
        const double dOut = solid ? rest.outer(i) - part.outer(i) : std::max(0.0, rest.outer(i) - rest.inner(i));
        const double dIn = solid ? part.inner(i) - rest.inner(i) : 0;
        for (const auto& [dv, r] : {std::pair{dOut, rest.outer(i)}, std::pair{dIn, rest.inner(i)}}) {
            const Point3 at(r, 0, z);
            if (dv > c.maxUndercut) c.maxUndercut = dv, c.undercutAt = at;
            if (-dv > c.maxGouge) c.maxGouge = -dv, c.gougeAt = at;
            if (std::abs(dv) > tolerance) c.points.push_back({at, dv});
        }
    }
    return c;
}

SurfaceMesh turnSurface(const TurnStock& rest, const TurnStock* part, double tolerance, int segments) {
    SurfaceMesh m;
    segments = std::max(8, segments);
    for (int side = 0; side < 2; ++side) {
        const int base = int(m.vertices.size());
        for (size_t i = 0; i < rest.size(); ++i) {
            const double r = side == 0 ? std::max(rest.outer(i), 0.0) : rest.inner(i);
            double dv = 0;
            if (part && i < part->size()) dv = side == 0 ? rest.outer(i) - part->outer(i) : part->inner(i) - rest.inner(i);
            const auto col = part ? deviationColor(dv, tolerance) : std::array<float, 3>{0.6f, 0.6f, 0.62f};
            for (int k = 0; k < segments; ++k) {
                const double ang = TWO_PI * k / segments;
                m.vertices.push_back({float(r * std::cos(ang)), float(r * std::sin(ang)), float(rest.z(i))});
                m.colors.push_back(col);
            }
        }
        if (side == 1 && std::all_of(m.vertices.begin() + base, m.vertices.end(), [](const auto& v) { return v[0] == 0 && v[1] == 0; })) {
            m.vertices.resize(size_t(base));
            m.colors.resize(size_t(base));
            break;
        }
        for (size_t i = 0; i + 1 < rest.size(); ++i)
            for (int k = 0; k < segments; ++k) {
                const int a = base + int(i) * segments + k, b = base + int(i) * segments + (k + 1) % segments;
                const int c = a + segments, d = b + segments;
                m.triangles.push_back({a, b, d});
                m.triangles.push_back({a, d, c});
            }
    }
    return m;
}

}
