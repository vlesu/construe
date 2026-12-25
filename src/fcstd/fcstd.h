// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "fcstd/constants.h"
#include "fcstd/xml.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::fcstd {

struct Placement {
    Vec3 base = Vec3::Zero();
    Eigen::Quaterniond rotation = Eigen::Quaterniond::Identity();
    Point3 apply(const Point3& p) const { return rotation * p + base; }
    Vec3 applyDir(const Vec3& v) const { return rotation * v; }
};

struct LinkSub {
    std::string object;
    std::vector<std::string> subs;
    std::vector<std::string> shadows;
};

struct XLinkSub {
    std::string file, object;
    std::vector<std::string> subs;
};

struct Property {
    std::string name, type;
    std::shared_ptr<const xml::Element> node;

    std::optional<double> number() const;
    std::optional<bool> boolean() const;
    std::optional<std::string> string() const;
    std::string link() const;
    std::vector<std::string> linkList() const;
    LinkSub linkSub() const;
    std::vector<LinkSub> linkSubList() const;
    XLinkSub xlinkSub() const;
    std::optional<Vec3> vector() const;
    std::optional<Placement> placement() const;
    std::string shapeFile() const;
    std::optional<std::string> enumName(const std::vector<std::string>& known = {}) const;
};

struct Object {
    std::string name, type;
    std::string id;
    std::vector<std::string> extensions;
    std::vector<Property> properties;
    const Property* prop(const std::string& name) const;
    std::string label() const;
};

struct FcDocument {
    std::string programVersion;
    int schemaVersion = 0, fileVersion = 0;
    std::vector<Object> objects;
    std::map<std::string, std::string> parts;
    const Object* find(const std::string& name) const;
    std::optional<std::string> shape(const Object& o, const std::string& property = "Shape") const;
};

std::optional<std::pair<int, int>> programVersion(const std::string& text);

Result<FcDocument> readFcstd(const std::string& bytes);
Result<FcDocument> readFcstdFile(const std::string& path);

struct SkGeometry {
    enum class Kind { Line, Circle, Arc, Point, Ellipse, EllipseArc, BSpline, Other };
    Kind kind = Kind::Other;
    std::string typeName;
    bool construction = false;
    int internalType = 0;
    Point2 p1 = Point2::Zero(), p2 = Point2::Zero();
    Point2 center = Point2::Zero();
    double radius = 0, minorRadius = 0;
    double angleXU = 0;
    double startAngle = 0, endAngle = 0;
    bool normalDown = false;
    std::vector<Point2> poles;
    std::vector<double> weights, knots;
    std::vector<int> mults;
    int degree = 0;
    bool periodic = false;
};

struct SkConstraint {
    int type = 0;
    std::string name;
    double value = 0;
    bool driving = true, active = true;
    int first = -2000, firstPos = 0, second = -2000, secondPos = 0, third = -2000, thirdPos = 0;
    int alignmentType = 0;
    int alignmentIndex = -1;
};

inline constexpr int GEO_UNDEF = SKETCH_GEO_UNDEF;

struct SketchData {
    std::vector<SkGeometry> geometry;
    std::vector<SkConstraint> constraints;
    std::vector<LinkSub> external;
    std::vector<SkGeometry> externalGeometry;
};

Result<SketchData> sketchData(const Object& sketch);

std::map<std::string, std::vector<uint32_t>> shapeAppearances(const FcDocument& doc);
std::map<std::string, uint32_t> linkColors(const FcDocument& doc);

std::vector<std::pair<std::string, std::string>> expressions(const Object& o);

struct Cell {
    std::string address, content, alias;
};
std::vector<Cell> cells(const Object& sheet);

}
