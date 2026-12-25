// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/import.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <numeric>
#include <set>
#include <unordered_map>

namespace construe::sketch {

namespace {

constexpr double IMPORT_DUPLICATE_QUANTUM = 1e-6;

long long q(double v) { return std::llround(v / IMPORT_DUPLICATE_QUANTUM); }

std::string key2(const Point2& p) { return std::to_string(q(p.x())) + "," + std::to_string(q(p.y())); }

std::string keyOf(const Entity& e, const std::map<std::string, Point2>& pts) {
    auto P = [&](const std::string& id) {
        const auto it = pts.find(id);
        return it == pts.end() ? std::string("?") : key2(it->second);
    };
    const std::string t = entityTypeName(e.type);
    switch (e.type) {
        case EntityType::Line: {
            const std::string a = P(e.p1), b = P(e.p2);
            return t + ":" + std::min(a, b) + "|" + std::max(a, b);
        }
        case EntityType::Circle: return t + ":" + P(e.center) + "|" + std::to_string(q(e.r));
        case EntityType::Arc: return t + ":" + P(e.center) + "|" + P(e.start) + "|" + P(e.end);
        case EntityType::Ellipse:
        case EntityType::EllipseArc: {
            char buf[96];
            std::snprintf(buf, sizeof buf, "%lld,%lld,%lld", q(e.rx), q(e.ry), std::llround(e.angle * 1e9));
            std::string k = t + ":" + P(e.center) + "|" + buf;
            if (e.type == EntityType::EllipseArc) k += "|" + P(e.start) + "|" + P(e.end);
            return k;
        }
        case EntityType::Bezier:
        case EntityType::BSpline: {
            std::string k = t + ":" + std::to_string(e.degree) + (e.periodic ? "p" : "");
            for (const auto& p : e.poles) k += "|" + P(p);
            for (double w : e.weights) k += "|w" + std::to_string(std::llround(w * 1e9));
            for (double u : e.knots) k += "|k" + std::to_string(std::llround(u * 1e9));
            for (int m : e.mults) k += "|m" + std::to_string(m);
            return k;
        }
        case EntityType::Text:
            return t + ":" + P(e.center) + "|" + e.text + "|" + std::to_string(q(e.height)) + "|" + std::to_string(std::llround(e.angle * 1e9));
        default: return std::string();
    }
}

std::vector<std::string> ownedBy(const Entity& e) {
    switch (e.type) {
        case EntityType::Line: return {e.p1, e.p2};
        case EntityType::Circle:
        case EntityType::Ellipse:
        case EntityType::Text: return {e.center};
        case EntityType::Arc:
        case EntityType::EllipseArc: return {e.center, e.start, e.end};
        case EntityType::Bezier:
        case EntityType::BSpline: return e.poles;
        default: return {};
    }
}
std::vector<std::string> endsOf(const Entity& e) {
    switch (e.type) {
        case EntityType::Line: return {e.p1, e.p2};
        case EntityType::Arc:
        case EntityType::EllipseArc: return {e.start, e.end};
        case EntityType::Bezier: return {e.poles.front(), e.poles.back()};
        case EntityType::BSpline: return e.periodic ? std::vector<std::string>{} : std::vector<std::string>{e.poles.front(), e.poles.back()};
        default: return {};
    }
}

}

ImportGlue glueImport(std::vector<Entity> entities, const std::vector<std::pair<std::string, std::string>>& tangents, double tol) {
    ImportGlue out;
    std::map<std::string, Point2> pts;
    for (const auto& e : entities)
        if (e.type == EntityType::Point) pts[e.id] = Point2(e.x, e.y);
    std::unordered_map<std::string, std::string> seen;
    std::map<std::string, std::string> replaced;
    std::set<std::string> dropPoints;
    for (const auto& e : entities) {
        if (e.type == EntityType::Point) continue;
        const std::string k = keyOf(e, pts);
        if (k.empty()) continue;
        const auto [it, fresh] = seen.emplace(k, e.id);
        if (fresh) continue;
        replaced[e.id] = it->second;
        for (const auto& p : ownedBy(e)) dropPoints.insert(p);
        ++out.duplicates;
    }
    std::vector<Entity> kept;
    kept.reserve(entities.size());
    for (auto& e : entities) {
        if (replaced.count(e.id) || (e.type == EntityType::Point && dropPoints.count(e.id))) continue;
        kept.push_back(std::move(e));
    }
    std::vector<std::string> ends;
    for (const auto& e : kept)
        for (const auto& p : endsOf(e)) ends.push_back(p);
    std::vector<size_t> parent(ends.size());
    std::iota(parent.begin(), parent.end(), size_t(0));
    std::function<size_t(size_t)> find = [&](size_t i) { return parent[i] == i ? i : parent[i] = find(parent[i]); };
    std::unordered_map<long long, std::vector<size_t>> grid;
    auto cell = [&](long long cx, long long cy) { return cx * 73856093LL ^ cy * 19349663LL; };
    const double cellSize = tol > 0 ? tol : 1e-9;
    for (size_t i = 0; i < ends.size(); ++i) {
        const Point2 p = pts.at(ends[i]);
        const long long cx = std::llround(std::floor(p.x() / cellSize)), cy = std::llround(std::floor(p.y() / cellSize));
        for (long long dx = -1; dx <= 1; ++dx)
            for (long long dy = -1; dy <= 1; ++dy) {
                const auto it = grid.find(cell(cx + dx, cy + dy));
                if (it == grid.end()) continue;
                for (size_t j : it->second)
                    if ((pts.at(ends[j]) - p).norm() <= tol) {
                        const size_t a = find(i), b = find(j);
                        if (a != b) parent[std::max(a, b)] = std::min(a, b);
                    }
            }
        grid[cell(cx, cy)].push_back(i);
    }
    std::map<std::string, Point2> moved;
    for (size_t i = 0; i < ends.size(); ++i) {
        const size_t r = find(i);
        if (r == i) continue;
        out.coincident.emplace_back(ends[r], ends[i]);
        moved[ends[i]] = pts.at(ends[r]);
    }
    for (auto& e : kept)
        if (e.type == EntityType::Point)
            if (const auto it = moved.find(e.id); it != moved.end()) e.x = it->second.x(), e.y = it->second.y();
    std::set<std::pair<std::string, std::string>> done;
    auto alive = [&](std::string id) {
        if (const auto r = replaced.find(id); r != replaced.end()) id = r->second;
        return id;
    };
    for (const auto& [a0, b0] : tangents) {
        const std::string a = alive(a0), b = alive(b0);
        if (a == b || !done.insert({std::min(a, b), std::max(a, b)}).second) continue;
        out.tangent.emplace_back(a, b);
    }
    out.entities = std::move(kept);
    return out;
}

}
