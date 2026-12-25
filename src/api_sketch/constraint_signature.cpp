// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sketch/constraint_signature.h"

#include "api_sketch/sketch_ops.h"

#include <algorithm>
#include <map>

namespace construe::api::sketchops {

namespace {

enum : unsigned { P = 1, L = 2, C = 4, A = 8, E = 16, S = 32 };
constexpr unsigned CURVE = L | C | A | E | S;
constexpr unsigned ROUND = C | A;

struct Signature {
    std::vector<unsigned> slots;
    bool open = false;
};

const std::vector<Signature>& signaturesOf(const std::string& type) {
    static const std::map<std::string, std::vector<Signature>> table = {
        {"coincident", {{{P, P}}, {{P, CURVE}}}},
        {"horizontal", {{{L}}, {{P, P}}, {{P, L}}}},
        {"vertical", {{{L}}, {{P, P}}, {{P, L}}}},
        {"parallel", {{{L, L}}}},
        {"perpendicular", {{{L, L}}}},
        {"collinear", {{{L, L}}}},
        {"tangent", {{{CURVE, S}}, {{L, ROUND}}, {{ROUND, ROUND}}, {{L, E}}, {{ROUND, E}}, {{E, E}}}},
        {"curvature", {{{CURVE, S}}}},
        {"equal", {{{L, L}}, {{ROUND, ROUND}}, {{E, E}}}},
        {"concentric", {{{ROUND | E, ROUND | E}}}},
        {"coradial", {{{ROUND, ROUND}}}},
        {"midpoint", {{{P, L | A}}}},
        {"symmetric", {{{P, P, L}}, {{E, E, L}}, {{L, L, L}}, {{C, C, L}}, {{A, A, L}}}},
        {"intersection", {{{P, L | ROUND | E, L | ROUND | E}}}},
        {"pathLength", {{{L | A | E | S, L | A | E | S}, true}}},
        {"fix", {{{P | CURVE}}}},
    };
    static const std::vector<Signature> none;
    const auto it = table.find(type);
    return it == table.end() ? none : it->second;
}

unsigned classOf(const sketch::SketchData& d, const std::string& id) {
    if (id == "origin" || id.rfind("srcv:", 0) == 0) return P;
    if (id.rfind("srce:sketch:", 0) == 0 || id.rfind("srce:refaxis:", 0) == 0) return L;
    if (id.rfind("srce:", 0) == 0) return CURVE;
    const auto* e = d.findEntity(id);
    if (!e) return 0;
    sketch::EntityType t = e->type;
    if (t == sketch::EntityType::Projected) {
        const auto it = d.projections.find(id);
        if (it == d.projections.end()) return 0;
        switch (it->second.kind) {
            case sketch::Projection::Kind::Point: return P;
            case sketch::Projection::Kind::Line: return L;
            case sketch::Projection::Kind::Circle: return C;
            case sketch::Projection::Kind::Arc: return A;
            case sketch::Projection::Kind::Ellipse:
            case sketch::Projection::Kind::EllipseArc: return E;
            case sketch::Projection::Kind::Spline: return S;
        }
        return 0;
    }
    if (t == sketch::EntityType::Point) return P;
    if (t == sketch::EntityType::Line) return L;
    if (t == sketch::EntityType::Circle) return C;
    if (t == sketch::EntityType::Arc) return A;
    if (sketch::isEllipseType(t)) return E;
    if (sketch::isSplineType(t)) return S;
    return 0;
}

bool fills(const std::vector<unsigned>& objects, size_t i, const std::vector<unsigned>& slots, std::vector<bool>& used) {
    if (i == objects.size()) return true;
    for (size_t k = 0; k < slots.size(); ++k)
        if (!used[k] && (objects[i] & slots[k])) {
            used[k] = true;
            if (fills(objects, i + 1, slots, used)) return true;
            used[k] = false;
        }
    return false;
}

}

SignatureFit constraintSignatureFit(const sketch::SketchData& d, const std::string& type, const std::vector<std::string>& ids) {
    std::vector<unsigned> objects;
    for (const auto& id : textAsAnchor(d, ids)) {
        const unsigned c = classOf(d, id);
        if (!c) return {};
        objects.push_back(c);
    }
    SignatureFit best;
    for (const auto& sig : signaturesOf(type)) {
        std::vector<unsigned> slots = sig.slots;
        if (sig.open)
            while (slots.size() < objects.size()) slots.push_back(sig.slots.back());
        std::vector<bool> used(slots.size(), false);
        if (objects.size() > slots.size() || !fills(objects, 0, slots, used)) continue;
        const int more = int(sig.slots.size()) - int(objects.size());
        if (more <= 0) return {sig.open ? SignatureFit::Kind::Open : SignatureFit::Kind::Complete, 0};
        if (best.kind == SignatureFit::Kind::None || more < best.more) best = {SignatureFit::Kind::Prefix, more};
    }
    return best;
}

}
