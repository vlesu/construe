// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "expr/variables.h"
#include "fcstd/export.h"
#include "fcstd/import_internal.h"
#include "fcstd/writer.h"
#include "regen/part_model.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace construe::fcstd::xp {

using Json = construe::Json;

struct PartColors {
    std::vector<uint32_t> whole, tip;
    bool lost = false;
};

struct WrittenShape {
    std::string text;
    std::optional<kernel::Shape> shape;
    std::optional<BrepIndex> index;
};

struct Unmapped {
    std::string reason;
};

struct Ctx {
    const doc::Document& d;
    const kernel::Kernel& k;
    expr::DocumentUnits units;
    expr::VariableTable vars;
    write::Names names;
    std::vector<write::Object> objects;
    std::map<std::string, std::string> parts;
    std::vector<ReportEntry> report;
    std::vector<ExportedSketch> sketches;
    std::map<std::string, std::pair<double, double>> bodies;
    std::map<std::string, std::string> aliasOf;
    std::string sheet;
    std::map<std::string, std::string> sheetOf;
    std::map<std::string, std::string> objectOfElement;
    std::vector<ExportedAssembly> assemblies;
    struct JointCarriers {
        std::string plane, line, vertex;
        std::vector<std::pair<double, std::string>> cylinders;
    };
    std::map<std::string, JointCarriers> carriers;
    std::map<std::string, std::map<std::string, std::string>> linkOfInstance;

    const doc::Element* element = nullptr;
    std::optional<regen::PartResult> regen;
    std::map<std::string, std::string> objectOf;
    std::map<std::string, std::string> originOf;
    std::string prevSolid;
    std::string prevFeature;
    bool staticBase = false;
    bool needBase = false;
    bool byNames = true;
    std::map<std::string, std::map<std::string, int>> sketchAxes;
    std::map<std::string, std::map<std::string, int>> sketchGeo;
    struct WrittenExtrude {
        std::string object, sketchObject, sketch;
        bool hasBase = false;
        bool pocket = false;
        std::string end, direction;
    };
    std::map<std::string, WrittenExtrude> extrudes;
    std::set<std::string> nested;
    std::map<std::string, Eigen::Quaterniond> solidRotation;
    std::map<std::string, write::Placement> datumPlacement;
    std::map<std::string, std::string> holderOfTable;
    struct HeldSheet {
        std::string sheet, table, label;
        int active = 0;
        std::vector<std::string> names;
    };
    std::vector<HeldSheet> heldSheets;
    std::vector<std::pair<std::string, std::string>> copyOnChange;
    std::map<std::pair<std::string, std::string>, std::string> csysObject;
    std::vector<write::Object> toolObjects;
    std::map<std::string, WrittenShape> written;
    std::vector<std::string> notes;

    const ExportOptions* options = nullptr;
    Ctx(const doc::Document& dd, const kernel::Kernel& kk) : d(dd), k(kk) {}

    regen::StatePtr stateAfter(const std::string& featureId) const;
    const WrittenShape& shapeAfter(const std::string& featureId);
    std::string shapePart(const std::string& object, const std::string& featureId);

    std::optional<std::vector<std::string>> edgeSubs(const std::vector<std::string>& ourNames);
    std::optional<std::vector<std::string>> faceSubs(const std::vector<std::string>& ourNames);

    std::optional<double> value(const std::string& text, std::optional<expr::Dim> expected);
    std::optional<std::string> binding(const std::string& text, std::optional<expr::Dim> expected, const std::string& field,
                                       bool inSheet = false);
    void note(const std::string& n);
};

std::optional<std::string> translateExpression(const Ctx& c, const std::string& text, bool inSheet);

write::Object exportSketch(Ctx& c, const doc::Feature& f, const std::string& name, bool holeSketch, bool toolCopy = false);

std::variant<std::vector<write::Object>, Unmapped> exportFeature(Ctx& c, const doc::Feature& f, const std::string& name);
std::string objectBase(const doc::Feature& f);

struct FaceElement {
    write::LinkSubItem link;
    Point3 point = Point3::Zero();
    Vec3 normal = Vec3::UnitZ();
    Eigen::Quaterniond support = Eigen::Quaterniond::Identity();
};
std::optional<FaceElement> faceElement(Ctx& c, const std::string& faceName, bool planarOnly = true);
std::optional<std::pair<std::string, std::string>> edgeElement(Ctx& c, const std::string& edgeName);
std::optional<std::pair<std::string, std::string>> vertexElement(Ctx& c, const std::string& vertexName);
write::Placement flatFacePlacement(const Point3& point, const Vec3& normal, const Eigen::Quaterniond& support);

write::Placement originPlacement(const std::string& role);
std::string datumPlaneRole(const std::string& datum);
std::pair<write::Object, std::vector<write::Object>> makeOrigin(Ctx& c, const std::string& originName);
std::optional<uint32_t> rgbOf(const std::string& hex);

struct VariantCopy {
    std::string body;
    std::vector<std::string> objects;
    std::vector<std::string> fixed;
};
VariantCopy exportVariantCopy(Ctx& c, const std::string& partId, const std::map<std::string, std::string>& rows,
                              const std::vector<doc::Instance::Override>& overrides = {}, const std::string& qualifier = {});

void exportAssembly(Ctx& c, const doc::Element& el, const std::string& name);

}
