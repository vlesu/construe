// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "appearance/shading.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>

namespace construe::appearance {

namespace {

double wrap01(double x) { return x - std::floor(x); }

PlaneCoord finish(const Projection& pr, double s, double t, const Vec3& a, const Vec3& b) {
    const double th = pr.rotation * PI / 180.0, c = std::cos(th), sn = std::sin(th);
    PlaneCoord pc;
    const double s2 = s * c + t * sn, t2 = -s * sn + t * c;
    pc.U = (s2 + pr.du) / pr.scale;
    pc.V = (t2 + pr.dv) / pr.scale;
    pc.tangent = (a * c + b * sn).normalized();
    pc.bitangent = (-a * sn + b * c).normalized();
    return pc;
}

std::array<double, 4> texel(const Image& im, int x, int y) {
    x = ((x % im.width) + im.width) % im.width;
    y = ((y % im.height) + im.height) % im.height;
    const uint8_t* p = im.rgba.data() + 4 * (size_t(y) * size_t(im.width) + size_t(x));
    return {p[0] / 255.0, p[1] / 255.0, p[2] / 255.0, p[3] / 255.0};
}

std::array<double, 4> bilinear(const Image& im, double U, double V) {
    const double x = wrap01(U) * im.width - 0.5, y = (1.0 - wrap01(V)) * im.height - 0.5;
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const double fx = x - x0, fy = y - y0;
    const auto a = texel(im, x0, y0), b = texel(im, x0 + 1, y0), c = texel(im, x0, y0 + 1), d = texel(im, x0 + 1, y0 + 1);
    std::array<double, 4> r{};
    for (size_t i = 0; i < 4; ++i) r[i] = (a[i] * (1 - fx) + b[i] * fx) * (1 - fy) + (c[i] * (1 - fx) + d[i] * fx) * fy;
    return r;
}

}

double srgbToLinear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
double linearToSrgb(double c) { return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055; }

std::shared_ptr<const Texture> makeTexture(Image img, bool srgb) {
    auto t = std::make_shared<Texture>();
    t->srgb = srgb;
    t->levels.push_back(std::move(img));
    while (t->levels.back().width > 1 || t->levels.back().height > 1) {
        const Image& a = t->levels.back();
        Image b;
        b.width = std::max(1, a.width / 2), b.height = std::max(1, a.height / 2);
        b.rgba.resize(size_t(b.width) * size_t(b.height) * 4);
        for (int y = 0; y < b.height; ++y)
            for (int x = 0; x < b.width; ++x)
                for (int c = 0; c < 4; ++c) {
                    int sum = 0;
                    for (int dy = 0; dy < 2; ++dy)
                        for (int dx = 0; dx < 2; ++dx) {
                            const int sx = std::min(a.width - 1, 2 * x + dx), sy = std::min(a.height - 1, 2 * y + dy);
                            sum += a.rgba[4 * (size_t(sy) * size_t(a.width) + size_t(sx)) + size_t(c)];
                        }
                    b.rgba[4 * (size_t(y) * size_t(b.width) + size_t(x)) + size_t(c)] = uint8_t((sum + 2) / 4);
                }
        t->levels.push_back(std::move(b));
    }
    return t;
}

std::array<double, 4> sample(const Texture& t, double U, double V, double lod) {
    lod = std::clamp(lod, 0.0, double(t.levels.size() - 1));
    const int l0 = int(std::floor(lod)), l1 = std::min(int(t.levels.size()) - 1, l0 + 1);
    const double f = lod - l0;
    const auto a = bilinear(t.levels[size_t(l0)], U, V);
    const auto b = bilinear(t.levels[size_t(l1)], U, V);
    std::array<double, 4> r{};
    for (size_t i = 0; i < 4; ++i) r[i] = a[i] * (1 - f) + b[i] * f;
    if (t.srgb)
        for (size_t i = 0; i < 3; ++i) r[i] = srgbToLinear(r[i]);
    return r;
}

std::vector<PlaneCoord> project(const Projection& pr, const Point3& p, const Vec3& n) {
    const Vec3 u = pr.u.normalized(), v = pr.v.normalized(), w = u.cross(v).normalized();
    const Vec3 d = p - pr.origin;
    std::vector<PlaneCoord> out;
    switch (pr.kind) {
    case Projection::Kind::Planar: out.push_back(finish(pr, d.dot(u), d.dot(v), u, v)); break;
    case Projection::Kind::Cylindrical: out.push_back(cylinderCoord(pr, p, cylinderAngle(pr, p))); break;
    case Projection::Kind::Box: {
        const Vec3 axes[3] = {w, u, v};
        double wt[3], sum = 0;
        for (int i = 0; i < 3; ++i) wt[i] = std::pow(std::abs(n.dot(axes[i])), 4), sum += wt[i];
        if (!(sum > 0)) wt[0] = 1, wt[1] = wt[2] = 0, sum = 1;
        for (int i = 0; i < 3; ++i) {
            if (wt[i] / sum <= 0) continue;
            PlaneCoord pc = planeCoord(pr, p, i);
            pc.weight = wt[i] / sum;
            out.push_back(pc);
        }
        break;
    }
    }
    return out;
}

int dominantPlane(const Projection& pr, const Vec3& tn) {
    const Vec3 u = pr.u.normalized(), v = pr.v.normalized(), w = u.cross(v).normalized();
    const Vec3 axes[3] = {w, u, v};
    int best = 0;
    for (int i = 1; i < 3; ++i)
        if (std::abs(tn.dot(axes[i])) > std::abs(tn.dot(axes[best]))) best = i;
    return best;
}

PlaneCoord planeCoord(const Projection& pr, const Point3& p, int plane) {
    const Vec3 u = pr.u.normalized(), v = pr.v.normalized(), w = u.cross(v).normalized();
    const Vec3 d = p - pr.origin;
    if (pr.kind == Projection::Kind::Planar) return finish(pr, d.dot(u), d.dot(v), u, v);
    if (pr.kind == Projection::Kind::Cylindrical) return cylinderCoord(pr, p, cylinderAngle(pr, p));
    switch (plane) {
    case 1: return finish(pr, d.dot(v), d.dot(w), v, w);
    case 2: return finish(pr, d.dot(w), d.dot(u), w, u);
    default: return finish(pr, d.dot(u), d.dot(v), u, v);
    }
}

double cylinderAngle(const Projection& pr, const Point3& p) {
    const Vec3 u = pr.u.normalized(), v = pr.v.normalized(), w = u.cross(v).normalized();
    const Vec3 d = p - pr.origin;
    const Vec3 r = d - d.dot(w) * w;
    return std::atan2(r.dot(v), r.dot(u));
}

PlaneCoord cylinderCoord(const Projection& pr, const Point3& p, double phi) {
    const Vec3 u = pr.u.normalized(), v = pr.v.normalized(), w = u.cross(v).normalized();
    const Vec3 d = p - pr.origin;
    const double radius = pr.radius ? *pr.radius : pr.scale / (2 * PI);
    const double N = std::max(1.0, std::round(2 * PI * radius / pr.scale));
    const Vec3 r = d - d.dot(w) * w;
    const Vec3 rhat = r.norm() > 0 ? Vec3(r.normalized()) : u;
    const Vec3 tdir = w.cross(rhat);
    return finish(pr, phi / (2 * PI) * N * pr.scale, d.dot(w), tdir, w);
}

std::array<double, 4> shade(const ShadeInput& in) {
    const Appearance& a = *in.appearance;
    std::array<double, 3> B{srgbToLinear(a.baseColor[0] / 255.0), srgbToLinear(a.baseColor[1] / 255.0), srgbToLinear(a.baseColor[2] / 255.0)};
    double rough = a.roughness, alpha = a.opacity;
    Vec3 n = in.n.normalized();
    const Textures* tx = in.textures;
    if (a.projection && tx && (tx->base || tx->normal || tx->roughness)) {
        const auto planes = project(*a.projection, in.p, n);
        std::array<double, 4> base{0, 0, 0, 0};
        double rsum = 0;
        Vec3 nsum = Vec3::Zero();
        for (const auto& pc : planes) {
            auto lodOf = [&](const Texture& t) {
                if (!(in.mmPerPixel > 0)) return 0.0;
                const double texelsPerPixel = in.mmPerPixel / a.projection->scale * t.levels[0].width;
                return texelsPerPixel > 1 ? std::log2(texelsPerPixel) : 0.0;
            };
            if (tx->base) {
                const auto c = sample(*tx->base, pc.U, pc.V, lodOf(*tx->base));
                for (size_t i = 0; i < 4; ++i) base[i] += pc.weight * c[i];
            }
            if (tx->roughness) rsum += pc.weight * sample(*tx->roughness, pc.U, pc.V, lodOf(*tx->roughness))[1];
            if (tx->normal) {
                const auto m = sample(*tx->normal, pc.U, pc.V, lodOf(*tx->normal));
                const double nx = 2 * m[0] - 1, ny = 2 * m[1] - 1;
                Vec3 T = pc.tangent - pc.tangent.dot(n) * n, Bt = pc.bitangent - pc.bitangent.dot(n) * n;
                if (T.norm() > 0) T.normalize();
                if (Bt.norm() > 0) Bt.normalize();
                const double k = a.normalStrength ? *a.normalStrength : 1.0;
                nsum += pc.weight * Vec3(n + k * (nx * T + ny * Bt)).normalized();
            } else {
                nsum += pc.weight * n;
            }
        }
        if (tx->base) {
            for (size_t i = 0; i < 3; ++i) B[i] *= base[i];
            alpha *= base[3];
        }
        if (tx->roughness) rough *= rsum;
        if (tx->normal && nsum.norm() > 0) n = nsum.normalized();
    }
    rough = std::clamp(rough, 0.04, 1.0);
    const double m = a.metallic, al = rough * rough;
    const double c = std::max(n.dot(in.view.normalized()), 0.0);
    const double D = al * al / (PI * std::pow(c * c * (al * al - 1) + 1, 2));
    const double k = al / 2, g1 = c / (c * (1 - k) + k), G = g1 * g1;
    std::array<double, 4> out{};
    for (size_t i = 0; i < 3; ++i) {
        const double F0 = 0.04 * (1 - m) + B[i] * m;
        const double S = F0 * D * G / (4 * std::max(c, 1e-4)) * c;
        const double Dif = B[i] * (1 - m) * c;
        const double L = std::clamp(AMBIENT * B[i] + (1 - AMBIENT) * (Dif + S), 0.0, 1.0);
        out[i] = linearToSrgb(L);
    }
    out[3] = std::clamp(alpha, 0.0, 1.0);
    return out;
}

}
