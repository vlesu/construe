// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "femesh/predicates.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace construe::femesh::detail {

namespace {

constexpr double FILTER_EPS = 1e-12;

struct Big {
    bool neg = false;
    std::vector<uint32_t> m;

    bool zero() const { return m.empty(); }
    void trim() {
        while (!m.empty() && m.back() == 0) m.pop_back();
        if (m.empty()) neg = false;
    }
    int sign() const { return zero() ? 0 : neg ? -1 : 1; }
};

int cmpMag(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
    for (size_t i = a.size(); i-- > 0;)
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return 0;
}

std::vector<uint32_t> addMag(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    std::vector<uint32_t> r(std::max(a.size(), b.size()) + 1, 0);
    uint64_t carry = 0;
    for (size_t i = 0; i < r.size(); ++i) {
        uint64_t s = carry;
        if (i < a.size()) s += a[i];
        if (i < b.size()) s += b[i];
        r[i] = uint32_t(s);
        carry = s >> 32;
    }
    return r;
}

std::vector<uint32_t> subMag(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    std::vector<uint32_t> r(a.size(), 0);
    int64_t borrow = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        int64_t d = int64_t(a[i]) - borrow - (i < b.size() ? int64_t(b[i]) : 0);
        borrow = d < 0 ? 1 : 0;
        if (d < 0) d += (int64_t(1) << 32);
        r[i] = uint32_t(d);
    }
    return r;
}

Big add(const Big& a, const Big& b) {
    Big r;
    if (a.neg == b.neg) {
        r.m = addMag(a.m, b.m);
        r.neg = a.neg;
    } else if (cmpMag(a.m, b.m) >= 0) {
        r.m = subMag(a.m, b.m);
        r.neg = a.neg;
    } else {
        r.m = subMag(b.m, a.m);
        r.neg = b.neg;
    }
    r.trim();
    return r;
}

Big neg(Big a) {
    if (!a.zero()) a.neg = !a.neg;
    return a;
}

Big sub(const Big& a, const Big& b) { return add(a, neg(b)); }

Big mul(const Big& a, const Big& b) {
    Big r;
    if (a.zero() || b.zero()) return r;
    r.m.assign(a.m.size() + b.m.size(), 0);
    for (size_t i = 0; i < a.m.size(); ++i) {
        uint64_t carry = 0;
        for (size_t j = 0; j < b.m.size(); ++j) {
            const uint64_t t = uint64_t(a.m[i]) * b.m[j] + r.m[i + j] + carry;
            r.m[i + j] = uint32_t(t);
            carry = t >> 32;
        }
        for (size_t k = i + b.m.size(); carry; ++k) {
            const uint64_t t = uint64_t(r.m[k]) + carry;
            r.m[k] = uint32_t(t);
            carry = t >> 32;
        }
    }
    r.neg = a.neg != b.neg;
    r.trim();
    return r;
}

Big fromDouble(double x, int e0) {
    Big r;
    if (x == 0) return r;
    int e = 0;
    const double f = std::frexp(std::fabs(x), &e);
    const uint64_t mant = uint64_t(std::ldexp(f, 53));
    const int shift = e - 53 - e0;
    r.m = {uint32_t(mant), uint32_t(mant >> 32)};
    const int words = shift / 32, bits = shift % 32;
    if (bits) {
        std::vector<uint32_t> s(r.m.size() + 1, 0);
        for (size_t i = 0; i < r.m.size(); ++i) {
            s[i] |= r.m[i] << bits;
            s[i + 1] |= uint32_t(uint64_t(r.m[i]) >> (32 - bits));
        }
        r.m = std::move(s);
    }
    r.m.insert(r.m.begin(), size_t(words), 0u);
    r.neg = x < 0;
    r.trim();
    return r;
}

int lowExponent(const double* v, int n) {
    int lo = 0;
    bool any = false;
    for (int i = 0; i < n; ++i) {
        if (v[i] == 0) continue;
        int e = 0;
        std::frexp(v[i], &e);
        lo = any ? std::min(lo, e - 53) : e - 53;
        any = true;
    }
    return lo;
}

Big det3(const Big& a, const Big& b, const Big& c, const Big& d, const Big& e, const Big& f, const Big& g, const Big& h, const Big& i) {
    return add(add(mul(a, sub(mul(e, i), mul(f, h))), neg(mul(b, sub(mul(d, i), mul(f, g))))), mul(c, sub(mul(d, h), mul(e, g))));
}

int orientExact(const Point3& a, const Point3& b, const Point3& c, const Point3& d) {
    const double v[12] = {a.x(), a.y(), a.z(), b.x(), b.y(), b.z(), c.x(), c.y(), c.z(), d.x(), d.y(), d.z()};
    const int e0 = lowExponent(v, 12);
    Big B[12];
    for (int i = 0; i < 12; ++i) B[i] = fromDouble(v[i], e0);
    Big r[9];
    for (int k = 0; k < 3; ++k)
        for (int j = 0; j < 3; ++j) r[3 * k + j] = sub(B[3 * (k + 1) + j], B[j]);
    return det3(r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8]).sign();
}

int insphereExactRaw(const Point3& a, const Point3& b, const Point3& c, const Point3& d, const Point3& e) {
    const double v[15] = {a.x(), a.y(), a.z(), b.x(), b.y(), b.z(), c.x(), c.y(), c.z(), d.x(), d.y(), d.z(), e.x(), e.y(), e.z()};
    const int e0 = lowExponent(v, 15);
    Big B[15];
    for (int i = 0; i < 15; ++i) B[i] = fromDouble(v[i], e0);
    Big R[4][4];
    for (int k = 0; k < 4; ++k) {
        for (int j = 0; j < 3; ++j) R[k][j] = sub(B[3 * k + j], B[12 + j]);
        R[k][3] = add(add(mul(R[k][0], R[k][0]), mul(R[k][1], R[k][1])), mul(R[k][2], R[k][2]));
    }
    Big det;
    for (int k = 0; k < 4; ++k) {
        int rows[3], n = 0;
        for (int q = 0; q < 4; ++q)
            if (q != k) rows[n++] = q;
        Big minor = det3(R[rows[0]][0], R[rows[0]][1], R[rows[0]][2], R[rows[1]][0], R[rows[1]][1], R[rows[1]][2], R[rows[2]][0],
                         R[rows[2]][1], R[rows[2]][2]);
        Big term = mul(R[k][3], minor);
        det = ((k + 3) % 2) ? sub(det, term) : add(det, term);
    }
    return det.sign();
}

}

int orient3d(const Point3& a, const Point3& b, const Point3& c, const Point3& d) {
    const double bx = b.x() - a.x(), by = b.y() - a.y(), bz = b.z() - a.z();
    const double cx = c.x() - a.x(), cy = c.y() - a.y(), cz = c.z() - a.z();
    const double dx = d.x() - a.x(), dy = d.y() - a.y(), dz = d.z() - a.z();
    const double m1 = cy * dz - cz * dy, m2 = cz * dx - cx * dz, m3 = cx * dy - cy * dx;
    const double det = bx * m1 + by * m2 + bz * m3;
    const double perm = std::fabs(bx) * (std::fabs(cy * dz) + std::fabs(cz * dy)) + std::fabs(by) * (std::fabs(cz * dx) + std::fabs(cx * dz)) +
                        std::fabs(bz) * (std::fabs(cx * dy) + std::fabs(cy * dx));
    if (det > FILTER_EPS * perm) return 1;
    if (-det > FILTER_EPS * perm) return -1;
    return orientExact(a, b, c, d);
}

int insphere(const Point3& a, const Point3& b, const Point3& c, const Point3& d, const Point3& e) {
    double R[4][4];
    const Point3* p[4] = {&a, &b, &c, &d};
    for (int k = 0; k < 4; ++k) {
        R[k][0] = p[k]->x() - e.x(), R[k][1] = p[k]->y() - e.y(), R[k][2] = p[k]->z() - e.z();
        R[k][3] = R[k][0] * R[k][0] + R[k][1] * R[k][1] + R[k][2] * R[k][2];
    }
    double det = 0, perm = 0;
    for (int k = 0; k < 4; ++k) {
        int r[3], n = 0;
        for (int q = 0; q < 4; ++q)
            if (q != k) r[n++] = q;
        const double* A = R[r[0]];
        const double* B = R[r[1]];
        const double* C = R[r[2]];
        const double minor = A[0] * (B[1] * C[2] - B[2] * C[1]) - A[1] * (B[0] * C[2] - B[2] * C[0]) + A[2] * (B[0] * C[1] - B[1] * C[0]);
        const double pm = std::fabs(A[0]) * (std::fabs(B[1] * C[2]) + std::fabs(B[2] * C[1])) +
                          std::fabs(A[1]) * (std::fabs(B[0] * C[2]) + std::fabs(B[2] * C[0])) +
                          std::fabs(A[2]) * (std::fabs(B[0] * C[1]) + std::fabs(B[1] * C[0]));
        const double term = R[k][3] * minor;
        det += ((k + 3) % 2) ? -term : term;
        perm += R[k][3] * pm;
    }
    if (det > FILTER_EPS * perm) return -1;
    if (-det > FILTER_EPS * perm) return 1;
    return -insphereExactRaw(a, b, c, d, e);
}

}
