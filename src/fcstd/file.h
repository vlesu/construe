// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "fcstd/constants.h"
#include "fcstd/fcstd_export.h"
#include "fcstd/xml.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::fcstd {

struct FcstdFile;
struct CONSTRUE_FCSTD_API FcstdFileDeleter {
    void operator()(FcstdFile* file) const;
};
using FileHandle = std::unique_ptr<FcstdFile, FcstdFileDeleter>;

struct FileInfo {
    std::string programVersion;
    int schemaVersion = 0;
    int fileVersion = 0;
};

struct FcPlacement {
    Vec3 base = Vec3::Zero();
    Quat rotation = Quat::Identity();
};

struct PropertyInfo {
    std::string name;
    std::string type;
};

struct ObjectInfo {
    std::string name;
    std::string type;
    std::string id;
    std::string label;
    std::vector<std::string> extensions;
    std::vector<PropertyInfo> properties;
};

struct SubLink {
    std::string object;
    std::vector<std::string> subs;
    std::vector<std::string> shadows;
};

struct XLink {
    std::string file;
    std::string object;
    std::vector<std::string> subs;
};

struct SketchGeometry {
    enum class Kind { Line, Circle, Arc, Point, Ellipse, EllipseArc, BSpline, Other };
    Kind kind = Kind::Other;
    std::string typeName;
    bool construction = false;
    int internalType = 0;
    Point2 p1 = Point2::Zero();
    Point2 p2 = Point2::Zero();
    Point2 center = Point2::Zero();
    double radius = 0;
    double minorRadius = 0;
    double angleXU = 0;
    double startAngle = 0;
    double endAngle = 0;
    bool normalDown = false;
    std::vector<Point2> poles;
    std::vector<double> weights;
    std::vector<double> knots;
    std::vector<int> mults;
    int degree = 0;
    bool periodic = false;
};

struct SketchConstraint {
    int type = 0;
    std::string name;
    double value = 0;
    bool driving = true;
    bool active = true;
    int first = SKETCH_GEO_UNDEF;
    int firstPos = 0;
    int second = SKETCH_GEO_UNDEF;
    int secondPos = 0;
    int third = SKETCH_GEO_UNDEF;
    int thirdPos = 0;
    int alignmentType = 0;
    int alignmentIndex = -1;
};

struct SketchContent {
    std::vector<SketchGeometry> geometry;
    std::vector<SketchConstraint> constraints;
    std::vector<SubLink> external;
    std::vector<SketchGeometry> externalGeometry;
};

CONSTRUE_FCSTD_API Result<FileHandle> openFcstd(const std::string& bytes);
CONSTRUE_FCSTD_API Result<FileHandle> openFcstdFile(const std::string& path);

CONSTRUE_FCSTD_API FileInfo fileInfo(const FcstdFile& file);
CONSTRUE_FCSTD_API std::vector<ObjectInfo> objectInfos(const FcstdFile& file);
CONSTRUE_FCSTD_API std::optional<ObjectInfo> objectInfo(const FcstdFile& file, const std::string& object);

CONSTRUE_FCSTD_API std::optional<double> propertyNumber(const FcstdFile& file, const std::string& object,
                                                        const std::string& property);
CONSTRUE_FCSTD_API std::optional<bool> propertyBool(const FcstdFile& file, const std::string& object,
                                                    const std::string& property);
CONSTRUE_FCSTD_API std::optional<std::string> propertyString(const FcstdFile& file, const std::string& object,
                                                             const std::string& property);
CONSTRUE_FCSTD_API std::optional<Vec3> propertyVector(const FcstdFile& file, const std::string& object,
                                                      const std::string& property);
CONSTRUE_FCSTD_API std::optional<FcPlacement> propertyPlacement(const FcstdFile& file, const std::string& object,
                                                                const std::string& property);
CONSTRUE_FCSTD_API std::optional<std::string> propertyLink(const FcstdFile& file, const std::string& object,
                                                           const std::string& property);
CONSTRUE_FCSTD_API std::optional<std::vector<std::string>> propertyLinkList(const FcstdFile& file,
                                                                            const std::string& object,
                                                                            const std::string& property);
CONSTRUE_FCSTD_API std::optional<std::vector<SubLink>> propertySubLinks(const FcstdFile& file,
                                                                        const std::string& object,
                                                                        const std::string& property);
CONSTRUE_FCSTD_API std::optional<XLink> propertyXLink(const FcstdFile& file, const std::string& object,
                                                      const std::string& property);
CONSTRUE_FCSTD_API std::optional<std::string> propertyEnum(const FcstdFile& file, const std::string& object,
                                                           const std::string& property,
                                                           const std::vector<std::string>& known);

CONSTRUE_FCSTD_API std::optional<xml::Element> propertyElement(const FcstdFile& file, const std::string& object,
                                                             const std::string& property);

CONSTRUE_FCSTD_API Result<SketchContent> sketchContent(const FcstdFile& file, const std::string& object);

CONSTRUE_FCSTD_API std::vector<std::string> linkedFcstdFiles(const FcstdFile& file);

CONSTRUE_FCSTD_API std::optional<std::pair<int, int>> parseProgramVersion(const std::string& text);

CONSTRUE_FCSTD_API std::optional<std::string> shapeBrep(const FcstdFile& file, const std::string& object,
                                                         const std::string& property);

CONSTRUE_FCSTD_API std::vector<std::pair<std::string, std::string>> objectExpressions(const FcstdFile& file,
                                                                                     const std::string& object);

struct SheetCell {
    std::string address;
    std::string content;
    std::string alias;
};
CONSTRUE_FCSTD_API std::vector<SheetCell> sheetCells(const FcstdFile& file, const std::string& object);

CONSTRUE_FCSTD_API std::map<std::string, std::vector<uint32_t>> shapeColors(const FcstdFile& file);
CONSTRUE_FCSTD_API std::map<std::string, uint32_t> linkOverrideColors(const FcstdFile& file);

CONSTRUE_FCSTD_API std::map<std::string, std::string> fileParts(const FcstdFile& file);

}
