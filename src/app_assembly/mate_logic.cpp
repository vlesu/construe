// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/mate_logic.h"

#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "api_assembly/assembly_state.h"
#include "regen/assembly_model.h"

#include <QStringList>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::app {

std::vector<std::string> mateTypeFallbacks(const std::string& type, bool surfaces) {
    if (type == "coincident" || type == "concentric" || type == "tangent") {
        std::vector<std::string> out;
        if (surfaces && type != "tangent") out.push_back("tangent");
        for (const char* t : {"parallel", "distance", "angle"}) out.push_back(t);
        return out;
    }
    return {};
}

using Surf = regen::MatePrimitive::Surface;

bool mateIsSurface(const MatePrim& p) { return p && p->surface != Surf::None && p->surface != Surf::Circle && p->surface != Surf::FreeCurve; }

bool mateIsRevolution(const MatePrim& p) {
    return p && (p->surface == Surf::Cylinder || p->surface == Surf::Cone || p->surface == Surf::Torus || p->surface == Surf::Revolution);
}

std::string suggestMateType(const MatePrim& a, const MatePrim& b) {
    if (a && b && a->frame && b->frame) return "csys";
    auto point = [](const MatePrim& p) { return p && p->kind == regen::MatePrimitive::Kind::Point && p->surface == Surf::None; };
    for (const auto* q : {&a, &b}) {
        const MatePrim& o = q == &a ? b : a;
        if (*q && ((*q)->surface == Surf::Freeform || (*q)->surface == Surf::FreeCurve))
            return point(o) ? "coincident" : (*q)->surface == Surf::Freeform ? "tangent" : "distance";
    }
    if (mateIsRevolution(a) && mateIsRevolution(b)) return "concentric";
    auto axis = [](const MatePrim& p) { return p && p->kind == regen::MatePrimitive::Kind::Axis && p->surface == Surf::None; };
    if ((axis(a) && mateIsRevolution(b)) || (mateIsRevolution(a) && axis(b))) return "concentric";
    auto sphere = [](const MatePrim& p) { return p && p->surface == Surf::Sphere; };
    auto plane = [](const MatePrim& p) { return p && p->kind == regen::MatePrimitive::Kind::Plane && p->surface == Surf::None; };
    auto surfaceKind = [](const MatePrim& p) {
        return p && (p->surface == Surf::Cylinder || p->surface == Surf::Cone || p->surface == Surf::Sphere || p->surface == Surf::Torus ||
                     p->surface == Surf::Revolution);
    };
    if ((surfaceKind(a) && plane(b)) || (plane(a) && surfaceKind(b))) return "tangent";
    if (sphere(a) && sphere(b)) return "tangent";
    auto seat = [](const MatePrim& p) { return p && (p->surface == Surf::Cylinder || p->surface == Surf::Cone); };
    if ((sphere(a) && seat(b)) || (seat(a) && sphere(b))) return "tangent";
    return "coincident";
}

std::string suggestMateType3(const MatePrim& a, const MatePrim& b, const MatePrim& c) {
    using K = regen::MatePrimitive::Kind;
    if (!a || !b || !c) return {};
    auto general = [](const MatePrim& p) { return p->surface == Surf::Freeform || p->surface == Surf::FreeCurve || p->frame; };
    if (general(a) || general(b) || general(c)) return {};
    if (a->kind == K::Plane && b->kind == K::Plane && std::abs(a->w.normalized().dot(b->w.normalized())) >= 1.0 - 1e-6) return "width";
    auto axial = [](K k) { return k == K::Axis || k == K::Line; };
    if (c->kind == K::Plane && (a->kind == b->kind || (axial(a->kind) && axial(b->kind)))) return "symmetric";
    return {};
}

bool mateReadsSurface(const std::string& type, const MatePrim& p, const std::string& mode) {
    if (!p || p->surface == Surf::None) return false;
    if (type == "tangent" || p->surface == Surf::Freeform || p->surface == Surf::FreeCurve) return true;
    return (type == "coincident" || type == "distance") && mode == "surface";
}

RefModeLabels refModeLabelsOf(const std::string& type, const MatePrim& p) {
    if (!p || p->surface == Surf::None || p->surface == Surf::Freeform || p->surface == Surf::FreeCurve || (type != "coincident" && type != "distance"))
        return RefModeLabels::None;
    if (p->surface == Surf::Sphere) return RefModeLabels::Center;
    if (p->surface == Surf::Circle) return type == "coincident" ? RefModeLabels::CircleCentre : RefModeLabels::Circle;
    return RefModeLabels::Axis;
}

QString mateReadingText(const MatePrim& p, bool fromSurface, const QString& diameter) {
    if (!p) return {};
    using K = regen::MatePrimitive::Kind;
    const char* kind = nullptr;
    switch (p->surface) {
        case Surf::Cylinder: kind = "cylinder"; break;
        case Surf::Cone: kind = "cone"; break;
        case Surf::Sphere: kind = "sphere"; break;
        case Surf::Torus: kind = "torus"; break;
        case Surf::Revolution: kind = "revolution"; break;
        case Surf::Circle: kind = "circle"; break;
        case Surf::Freeform: return txt("ui.mate.surface.freeform");
        case Surf::FreeCurve: return txt("ui.mate.surface.freecurve");
        case Surf::None: break;
    }
    if (kind) {
        const std::string key = std::string(fromSurface ? "ui.mate.surface." : "ui.mate.axisOf.") + kind;
        return text(key.c_str(), {{"d", diameter}});
    }
    switch (p->kind) {
        case K::Plane: return txt("ui.mate.readPlane");
        case K::Axis: return txt("ui.mate.readAxis");
        case K::Line: return txt("ui.mate.readLine");
        case K::Point: return txt("ui.mate.readPoint");
    }
    return {};
}

QString mateReadingTextOf(const std::string& type, const MatePrim& p, const std::string& mode, const QString& diameter) {
    if (p && p->surface == Surf::Circle && type == "coincident" && mode == "center") return text("ui.mate.centerOf.circle", {{"d", diameter}});
    return mateReadingText(p, mateReadsSurface(type, p, mode), diameter);
}

QString mateTurnLabel(api::MateTurnKind k) {
    using T = api::MateTurnKind;
    switch (k) {
        case T::Turn: return txt("ui.mate.flip");
        case T::OtherSide: return txt("ui.mate.otherSide");
        case T::InsideOutside: return txt("ui.mate.insideOutside");
        case T::None: break;
    }
    return {};
}

QString joinChoices(const std::vector<QString>& items) {
    if (items.empty()) return {};
    if (items.size() == 1) return items.front();
    QStringList head;
    for (size_t i = 0; i + 1 < items.size(); ++i) head << items[i];
    return text("ui.mate.orJoin", {{"a", head.join(", ")}, {"b", items.back()}});
}

api::Json retypedMateDefinition(const api::Json& def, const std::string& to) {
    api::Json alt = def;
    alt["type"] = to;
    if (to != "coincident" && to != "distance") alt.erase("refModes");
    if (to != "distance" && to != "tangent") alt.erase("nonParallel"), alt.erase("side");
    if (to != "tangent") alt.erase("contact");
    if (to != "concentric") alt.erase("noRotation");
    if (to != "distance" && to != "angle") alt.erase("value");
    return alt;
}

std::pair<std::string, std::string> splitPartConstructionId(const std::string& id) {
    for (const char* fn : {"/axis(", "/center(", "/apex("})
        if (const auto at = id.find(fn); at != std::string::npos) return {id.substr(0, at), id.substr(at + 1)};
    const auto colon = id.find(':');
    const auto slash = id.rfind('/', colon == std::string::npos ? std::string::npos : colon);
    if (slash == std::string::npos) return {};
    return {id.substr(0, slash), id.substr(slash + 1)};
}

std::string topInstanceOf(const std::string& path) { return path.substr(0, path.find('/')); }

std::string matedInstanceOf(const std::vector<std::string>& refs, const std::string& series, const std::vector<std::string>& order,
                            const std::function<bool(const std::string&)>& fixed,
                            const std::function<std::string(const std::string&)>& unitOf) {
    if (!series.empty()) return series;
    int best = -1;
    std::string out;
    for (const auto& ref : refs) {
        const std::string unit = unitOf ? unitOf(ref) : api_assembly::AssemblyState::refTopInstance(ref);
        if (unit.empty()) continue;
        if (fixed(unit)) continue;
        const auto it = std::find(order.begin(), order.end(), topInstanceOf(unit));
        if (it != order.end() && int(it - order.begin()) >= best) best = int(it - order.begin()), out = unit;
    }
    return out;
}

bool movableEntry(const regen::InstanceEntry* e) {
    return e && e->depth == 0 && !e->fixed && e->freeDof != 0 && e->pattern.empty() && e->connection.empty() && !e->error &&
           (e->state || e->kind == "assembly");
}

std::string nestedManipUnit(const regen::AssemblyState& st, const std::string& path) {
    if (st.exploded) return {};
    const std::string u = api_assembly::AssemblyState::mateUnitOf(st, path);
    if (u == topInstanceOf(path)) return {};
    const auto* e = st.find(u);
    return e && !e->fixed && e->freeDof > 0 && !e->error ? u : std::string();
}

ManipGrip manipGripAt(const QPointF& off, double px) {
    ManipGrip g;
    const double r = std::hypot(off.x(), off.y());
    if (r > FREE_MANIP_RING_FRACTION * px) {
        g.kind = ManipGrip::Kind::Ring;
    } else if (r > FREE_MANIP_CENTER_FRACTION * px) {
        g.kind = ManipGrip::Kind::Arrow;
        g.axis = std::abs(off.x()) >= std::abs(off.y()) ? QPointF(1, 0) : QPointF(0, 1);
    }
    return g;
}

double screenTurnAngle(const QPointF& centre, const QPointF& press, const QPointF& cur) {
    const QPointF a0 = press - centre, a1 = cur - centre;
    double phi = std::atan2(-a1.y(), a1.x()) - std::atan2(-a0.y(), a0.x());
    while (phi > std::numbers::pi) phi -= 2 * std::numbers::pi;
    while (phi < -std::numbers::pi) phi += 2 * std::numbers::pi;
    return phi;
}

void ScreenTurn::start(const QPointF& centre, const QPointF& press) {
    c_ = centre;
    acc_ = 0;
    const QPointF a = press - centre;
    valid_ = std::hypot(a.x(), a.y()) >= 1;
    last_ = valid_ ? std::atan2(-a.y(), a.x()) : 0;
}

double ScreenTurn::update(const QPointF& cur) {
    const QPointF a = cur - c_;
    if (std::hypot(a.x(), a.y()) < 1) return acc_;
    const double raw = std::atan2(-a.y(), a.x());
    if (!valid_) {
        valid_ = true;
        last_ = raw;
        return acc_;
    }
    double d = raw - last_;
    while (d > std::numbers::pi) d -= 2 * std::numbers::pi;
    while (d < -std::numbers::pi) d += 2 * std::numbers::pi;
    last_ = raw;
    acc_ += d;
    return acc_;
}

std::vector<std::string> instancesInBox(const QRectF& box, bool window, const std::map<std::string, std::vector<QPointF>>& projected) {
    const QRectF r = box.normalized();
    auto inside = [&](const QPointF& q) { return q.x() >= r.left() && q.x() <= r.right() && q.y() >= r.top() && q.y() <= r.bottom(); };
    std::vector<std::string> out;
    for (const auto& [id, pts] : projected) {
        if (pts.empty()) continue;
        const bool hit = window ? std::all_of(pts.begin(), pts.end(), inside) : std::any_of(pts.begin(), pts.end(), inside);
        if (hit) out.push_back(id);
    }
    return out;
}

std::vector<std::string> manipGroupOf(const std::vector<std::string>& tops, const std::function<bool(const std::string&)>& movable) {
    std::vector<std::string> g;
    for (const auto& t : tops)
        if (std::find(g.begin(), g.end(), t) == g.end()) g.push_back(t);
    if (g.size() < 2) return {};
    for (const auto& t : g)
        if (!movable(t)) return {};
    return g;
}

std::map<std::string, regen::Motion3> groupMoved(const std::map<std::string, regen::Motion3>& start, const regen::Motion3& delta) {
    std::map<std::string, regen::Motion3> out;
    for (const auto& [id, m] : start) out[id] = delta * m;
    return out;
}

DragUnit dragUnitOf(const regen::AssemblyState& st, const std::string& body, bool subassemblySelected) {
    const size_t sl = body.rfind('/');
    if (sl == std::string::npos) return {};
    const std::string entry = body.substr(0, sl), top = topInstanceOf(entry);
    for (std::string p = entry;;) {
        if (const auto* e = st.find(p); e && !e->pattern.empty()) return {p, true};
        const size_t s2 = p.rfind('/');
        if (s2 == std::string::npos) break;
        p.resize(s2);
    }
    if (st.exploded)
        return {moveUnitOf(st, entry)};
    const std::string u = nestedManipUnit(st, entry);
    const auto* te = st.find(top);
    if (!u.empty() && ((te && te->fixed) || subassemblySelected)) return {u};
    return {top};
}

std::string mateRefUnitOf(const regen::AssemblyState& st, const std::string& ref) {
    const regen::AssemblyRef r = api_assembly::AssemblyState::parseAssemblyRef(st, ref);
    if (r.kind == regen::AssemblyRef::Kind::Own) return {};
    if (r.entry && r.kind != regen::AssemblyRef::Kind::Invalid) return api_assembly::AssemblyState::mateUnitOf(st, r.entry->path);
    return api_assembly::AssemblyState::refTopInstance(ref);
}

bool mateRefIsCopy(const regen::AssemblyState& st, const std::string& ref) {
    const regen::AssemblyRef r = api_assembly::AssemblyState::parseAssemblyRef(st, ref);
    if (r.path.empty()) return false;
    for (std::string p = r.path;;) {
        if (const auto* e = st.find(p); e && !e->connection.empty()) return true;
        const size_t sl = p.rfind('/');
        if (sl == std::string::npos) return false;
        p.resize(sl);
    }
}

std::string moveUnitOf(const regen::AssemblyState& st, const std::string& path) {
    if (st.exploded)
        for (std::string p = path;;) {
            if (const auto* e = st.find(p); e && !e->connection.empty()) return p;
            const size_t sl = p.rfind('/');
            if (sl == std::string::npos) break;
            p.resize(sl);
        }
    return topInstanceOf(path);
}

bool movableUnit(const regen::AssemblyState& st, const std::string& id) {
    const auto* e = st.find(id);
    if (movableEntry(e)) return true;
    return st.exploded && e && !e->connection.empty() && e->state && !e->error && !e->suppressed;
}

}
