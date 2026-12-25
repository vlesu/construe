// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_geom/spline.h"
#include "font/font.h"
#include "sketch/constraint.h"
#include "sketch/projection.h"

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::sketch {

inline constexpr double SKETCH_AXIS_HALF = 1000.0;

enum class EntityType { Point, Line, Circle, Arc, Projected, Text, Ellipse, EllipseArc, Bezier, BSpline };
inline bool isEllipseType(EntityType t) { return t == EntityType::Ellipse || t == EntityType::EllipseArc; }
inline bool isSplineType(EntityType t) { return t == EntityType::Bezier || t == EntityType::BSpline; }

inline const char* const PROJECTION_SOURCE_PREFIXES[] = {"pierce:", "silhouette+:", "silhouette-:", "extreme+far:", "extreme-far:",
                                                         "extreme+near:", "extreme-near:"};
inline constexpr const char AXISOF_SOURCE_PREFIX[] = "axisof:";
CONSTRUE_SKETCH_API bool isAxisOfSource(const std::string& s);
CONSTRUE_SKETCH_API std::string projectionSourceRef(const std::string& source);
CONSTRUE_SKETCH_API bool isSilhouetteSource(const std::string& s);
CONSTRUE_SKETCH_API bool isExtremeSource(const std::string& s);
inline constexpr const char REFAXIS_SOURCE_PREFIX[] = "refaxis:";
CONSTRUE_SKETCH_API bool isRefAxisSource(const std::string& s);
CONSTRUE_SKETCH_API std::string refAxisFeature(const std::string& s);
inline constexpr const char REFPOINT_SOURCE_PREFIX[] = "refpoint:";
CONSTRUE_SKETCH_API bool isRefPointSource(const std::string& s);
CONSTRUE_SKETCH_API std::string refPointFeature(const std::string& s);
CONSTRUE_SKETCH_API bool isAxisProjectionSource(const std::string& s);
inline constexpr const char CURVE_SOURCE_PREFIX[] = "curve:";
CONSTRUE_SKETCH_API bool isSketchCurveSource(const std::string& s);
inline bool isProjectableSketchEntity(EntityType t) {
    return t == EntityType::Line || t == EntityType::Arc || t == EntityType::Circle || t == EntityType::Point;
}
CONSTRUE_SKETCH_API std::pair<std::string, std::string> sketchCurveRef(const std::string& s);

CONSTRUE_SKETCH_API int codePointCount(const std::string& s);

struct FormulaDef {
    std::string curve;
    std::string param = "t";
    std::string from, to, x, y;
    std::optional<std::string> tolerance;
    std::optional<std::array<double, 6>> transform;
    bool operator==(const FormulaDef&) const = default;
};

struct Entity {
    std::string id;
    EntityType type = EntityType::Point;
    double x = 0, y = 0;
    std::string p1, p2;
    std::string center;
    double r = 0;
    double rx = 0, ry = 0;
    std::string start, end;
    std::string source;
    std::string text, font;
    double height = 0, angle = 0;
    std::vector<font::StyleSpan> styles;
    bool kerning = false;
    std::string align;
    bool styleFiles = false;
    bool exactCurves = false;
    int fallbackFonts = 0;
    bool ligatures = false;
    std::string path;
    std::vector<std::string> poles;
    std::vector<double> weights;
    int degree = 0;
    std::vector<double> knots;
    std::vector<int> mults;
    bool periodic = false;
    std::optional<FormulaDef> formula;
    bool construction = false;
};

CONSTRUE_SKETCH_API std::vector<font::FontPtr> textFallbackFonts(const Entity& e);

CONSTRUE_SKETCH_API font::LayoutOptions textLayoutOptions(const Entity& e);

CONSTRUE_SKETCH_API bool isTextAlign(const std::string& a);

struct GroupParam {
    enum class Kind { Number, Text, Flag };
    Kind kind = Kind::Text;
    double number = 0;
    std::string text;
    bool flag = false;
    static GroupParam num(double v) { return {Kind::Number, v, {}, false}; }
    static GroupParam str(std::string s) { return {Kind::Text, 0, std::move(s), false}; }
    static GroupParam boolean(bool b) { return {Kind::Flag, 0, {}, b}; }
    bool operator==(const GroupParam&) const = default;
};

struct GroupMember {
    std::string role;
    std::string id;
    bool operator==(const GroupMember&) const = default;
};

struct CONSTRUE_SKETCH_API Group {
    std::string id;
    std::string type;
    std::vector<std::string> sources;
    std::map<std::string, GroupParam> params;
    std::vector<GroupMember> members;
    bool operator==(const Group&) const = default;

    const GroupMember* member(const std::string& role) const;
    bool hasMember(const std::string& objectId) const;
};

struct Plane {
    std::string datum;
    std::string face;
    std::string feature;
    std::optional<std::array<double, 9>> frame;
    std::string csys;
    std::string csysPlane;
    bool sheetFlat = false;
    bool onFace() const { return !face.empty(); }
    bool onFeature() const { return !feature.empty(); }
    bool onCsys() const { return !csys.empty(); }
};

inline constexpr double UNDERLAY_DEFAULT_OPACITY = 0.5;
inline constexpr size_t UNDERLAY_MAX_BYTES = 32u << 20;
inline constexpr size_t UNDERLAY_WARN_BYTES = 2u << 20;
struct Underlay {
    std::string bytes;
    std::string mime;
    double x = 0, y = 0;
    double width = 0;
    double opacity = UNDERLAY_DEFAULT_OPACITY;
    bool visible = true;
};
CONSTRUE_SKETCH_API bool underlayBytesMatch(const std::string& mime, const std::string& bytes);

struct CONSTRUE_SKETCH_API SketchData {
    Plane plane;
    std::vector<Entity> entities;
    std::vector<Constraint> constraints;
    std::map<std::string, Projection> projections;
    std::vector<Group> groups;
    std::vector<std::string> weakAnchors;
    std::vector<std::string> weakChains;
    std::shared_ptr<const Underlay> underlay;

    const Entity* findEntity(const std::string& id) const;
    const Constraint* findConstraint(const std::string& id) const;
    const Group* findGroup(const std::string& id) const;
    const Group* groupOfMember(const std::string& id) const;
};

CONSTRUE_SKETCH_API const char* entityTypeName(EntityType t);
CONSTRUE_SKETCH_API std::vector<std::string> splineEnds(const Entity& e);
inline bool isFormulaCurve(const Entity& e) { return e.type == EntityType::BSpline && e.formula.has_value(); }
CONSTRUE_SKETCH_API std::set<std::string> formulaPoles(const SketchData& sketch, bool innerOnly = false);
CONSTRUE_SKETCH_API const Entity* formulaCurveOfPole(const SketchData& sketch, const std::string& pointId);
CONSTRUE_SKETCH_API bool isDimensionType(const std::string& type);
CONSTRUE_SKETCH_API bool isAngleDimension(const std::string& t);
CONSTRUE_SKETCH_API bool isNumberDimension(const std::string& t);
CONSTRUE_SKETCH_API std::set<std::string> ownedPoints(const SketchData& sketch);
CONSTRUE_SKETCH_API std::vector<std::string> holePointCandidates(const SketchData& sketch);

}
