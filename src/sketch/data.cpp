// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/data.h"
#include "sketch/hole_points.h"

#include "base_ids/ids.h"

#include <algorithm>
#include <set>

namespace construe::sketch {

bool isAxisOfSource(const std::string& s) { return s.size() > 7 && s.rfind(AXISOF_SOURCE_PREFIX, 0) == 0; }

std::string projectionSourceRef(const std::string& source) {
    for (const char* p : PROJECTION_SOURCE_PREFIXES)
        if (source.rfind(p, 0) == 0) return source.substr(std::char_traits<char>::length(p));
    if (isAxisOfSource(source)) return source.substr(7);
    return source;
}

bool isSilhouetteSource(const std::string& s) { return s.rfind("silhouette+:", 0) == 0 || s.rfind("silhouette-:", 0) == 0; }

bool isExtremeSource(const std::string& s) {
    for (const char* p : {"extreme+far:", "extreme-far:", "extreme+near:", "extreme-near:"})
        if (s.rfind(p, 0) == 0) return true;
    return false;
}

bool isRefAxisSource(const std::string& s) { return s.size() > 8 && s.rfind(REFAXIS_SOURCE_PREFIX, 0) == 0; }

std::string refAxisFeature(const std::string& s) { return isRefAxisSource(s) ? s.substr(8) : std::string(); }

bool isRefPointSource(const std::string& s) { return s.size() > 9 && s.rfind(REFPOINT_SOURCE_PREFIX, 0) == 0; }

std::string refPointFeature(const std::string& s) { return isRefPointSource(s) ? s.substr(9) : std::string(); }

bool isAxisProjectionSource(const std::string& s) {
    return s == "sketch:x" || s == "sketch:y" || isRefAxisSource(s) || isAxisOfSource(s);
}

bool isSketchCurveSource(const std::string& s) {
    const size_t slash = s.find('/', 6);
    return s.rfind(CURVE_SOURCE_PREFIX, 0) == 0 && slash != std::string::npos && slash > 6 && slash + 1 < s.size();
}

std::pair<std::string, std::string> sketchCurveRef(const std::string& s) {
    if (!isSketchCurveSource(s)) return {};
    const size_t slash = s.find('/', 6);
    return {s.substr(6, slash - 6), s.substr(slash + 1)};
}

int codePointCount(const std::string& s) {
    int n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

std::vector<font::FontPtr> textFallbackFonts(const Entity& e) { return font::fallbackFonts(e.fallbackFonts); }

font::LayoutOptions textLayoutOptions(const Entity& e) {
    font::LayoutOptions o;
    o.kerning = e.kerning;
    o.styleFiles = e.styleFiles;
    o.exactCurves = e.exactCurves;
    o.ligatures = e.ligatures;
    o.align = e.align == "center" ? font::TextAlign::Center
              : e.align == "right" ? font::TextAlign::Right
                                   : font::TextAlign::Left;
    return o;
}

bool isTextAlign(const std::string& a) { return a.empty() || a == "left" || a == "center" || a == "right"; }

const GroupMember* Group::member(const std::string& role) const {
    for (const auto& m : members)
        if (m.role == role) return &m;
    return nullptr;
}

bool Group::hasMember(const std::string& objectId) const {
    for (const auto& m : members)
        if (m.id == objectId) return true;
    return false;
}

const Entity* SketchData::findEntity(const std::string& id) const {
    for (const auto& e : entities)
        if (e.id == id) return &e;
    return nullptr;
}

const Constraint* SketchData::findConstraint(const std::string& id) const {
    for (const auto& c : constraints)
        if (c.id == id) return &c;
    return nullptr;
}

const Group* SketchData::findGroup(const std::string& id) const {
    for (const auto& g : groups)
        if (g.id == id) return &g;
    return nullptr;
}

const Group* SketchData::groupOfMember(const std::string& id) const {
    for (const auto& g : groups)
        if (g.hasMember(id)) return &g;
    return nullptr;
}

const char* entityTypeName(EntityType t) {
    switch (t) {
        case EntityType::Point: return "point";
        case EntityType::Line: return "line";
        case EntityType::Circle: return "circle";
        case EntityType::Arc: return "arc";
        case EntityType::Projected: return "projected";
        case EntityType::Text: return "text";
        case EntityType::Ellipse: return "ellipse";
        case EntityType::EllipseArc: return "ellipseArc";
        case EntityType::Bezier: return "bezier";
        case EntityType::BSpline: return "bspline";
    }
    return "?";
}

std::vector<std::string> splineEnds(const Entity& e) {
    if (!isSplineType(e.type) || e.periodic || e.poles.empty()) return {};
    return {e.poles.front(), e.poles.back()};
}

std::set<std::string> formulaPoles(const SketchData& sketch, bool innerOnly) {
    std::set<std::string> out;
    for (const auto& e : sketch.entities) {
        if (!isFormulaCurve(e)) continue;
        for (size_t i = 0; i < e.poles.size(); ++i)
            if (!innerOnly || (i > 0 && i + 1 < e.poles.size())) out.insert(e.poles[i]);
    }
    return out;
}

const Entity* formulaCurveOfPole(const SketchData& sketch, const std::string& pointId) {
    for (const auto& e : sketch.entities)
        if (isFormulaCurve(e) && std::find(e.poles.begin(), e.poles.end(), pointId) != e.poles.end()) return &e;
    return nullptr;
}

bool isDimensionType(const std::string& t) {
    return t == "distance" || t == "distanceX" || t == "distanceY" || t == "length" || t == "radius" ||
           t == "diameter" || t == "angle" || t == "arcLength" || t == "arcAngle" || t == "pathLength" ||
           t == "semiMajor" || t == "semiMinor" || t == "ellipseAngle" || t == "weight";
}

bool isAngleDimension(const std::string& t) { return t == "angle" || t == "arcAngle" || t == "ellipseAngle"; }

bool isNumberDimension(const std::string& t) { return t == "weight"; }

std::set<std::string> ownedPoints(const SketchData& sketch) {
    std::set<std::string> owned;
    for (const auto& e : sketch.entities) {
        for (const std::string* r : {&e.p1, &e.p2, &e.center, &e.start, &e.end})
            if (!r->empty()) owned.insert(*r);
        for (const auto& q : e.poles) owned.insert(q);
    }
    return owned;
}

std::vector<std::string> holePointCandidates(const SketchData& sketch) {
    const std::set<std::string> owned = ownedPoints(sketch);
    std::set<std::string> vertices;
    for (const auto& e : sketch.entities) {
        if (!e.construction) continue;
        if (e.type == EntityType::Line) vertices.insert(e.p1), vertices.insert(e.p2);
        if (e.type == EntityType::Arc) vertices.insert(e.start), vertices.insert(e.end);
    }
    std::vector<std::string> out;
    for (const auto& e : sketch.entities)
        if (e.type == EntityType::Point && (!owned.count(e.id) || vertices.count(e.id))) out.push_back(e.id);
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return compareIds(a, b) < 0; });
    return out;
}

std::vector<std::pair<std::string, Point2>> holePointPositions(const SketchData& sketch, const std::map<std::string, Point2>& points,
                                                               const std::map<std::string, Projection>* projections) {
    std::vector<std::pair<std::string, Point2>> out;
    for (const auto& id : holePointCandidates(sketch))
        if (const auto it = points.find(id); it != points.end()) out.push_back({id, it->second});
    std::set<std::string> anchors;
    if (projections)
        for (const auto& c : sketch.constraints)
            if (isDimensionType(c.type)) anchors.insert(c.refs.begin(), c.refs.end());
    if (projections)
        for (const auto& e : sketch.entities) {
            if (e.type != EntityType::Projected || anchors.count(e.id)) continue;
            const auto it = projections->find(e.id);
            if (it == projections->end()) continue;
            const Projection& g = it->second;
            if (g.kind == Projection::Kind::Point) out.push_back({e.id, Point2(g.px, g.py)});
            else if (g.kind == Projection::Kind::Circle || g.kind == Projection::Kind::Arc) out.push_back({e.id, Point2(g.cx, g.cy)});
        }
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return compareIds(a.first, b.first) < 0; });
    return out;
}

bool underlayBytesMatch(const std::string& mime, const std::string& bytes) {
    if (mime == "image/png") return bytes.rfind(std::string("\x89PNG\r\n\x1a\n", 8), 0) == 0;
    if (mime == "image/jpeg") return bytes.size() >= 3 && bytes.compare(0, 3, "\xFF\xD8\xFF") == 0;
    return false;
}

}
