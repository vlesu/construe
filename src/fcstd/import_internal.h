// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "fcstd/brep_index.h"
#include "fcstd/import.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace construe::fcstd::detail {

using Json = construe::Json;

struct SketchMap {
    std::string feature;
    Plane frame;
    Vec3 fcNormal = Vec3::UnitZ();
    std::map<int, std::string> curve;
    std::map<std::pair<int, int>, std::string> point;
    std::set<int> circlesAsPoints;
    int points = 0;
};

struct Unmapped {
    std::string reason;
};

struct AssemblyComponent {
    const Object* obj = nullptr;
    const Object* target = nullptr;
    std::string element, instance;
    Placement M;
    Placement T;
    Placement G;
    Placement L;
    std::string top;
    Placement topM;
    bool external = false;
    const FcDocument* fcDoc = nullptr;
    const doc::Document* linkedDoc = nullptr;
    std::string refFile;
};

struct Ctx {
    const FcDocument& fc;
    const kernel::Kernel& k;
    regen::Rebuild regen;
    uint64_t revision = 1;

    doc::Document base;
    Json element;
    std::vector<ReportEntry> report;
    std::map<std::string, std::string> variableOf;
    std::map<std::string, SketchMap> sketches;
    std::map<std::string, std::string> featureOf;
    std::map<std::string, std::string> planeOf;
    std::map<std::string, std::string> elementOf;
    std::map<std::string, std::pair<std::string, std::string>> csysOf;
    std::map<std::string, std::vector<AssemblyComponent>> assemblyComponents;
    std::map<std::string, std::vector<uint32_t>> colorsOf;
    std::map<std::string, uint32_t> linkColorOf;
    std::set<std::string> copyObjects;
    std::map<std::string, std::string> tableOfSheet;
    struct HeldTable {
        std::string table;
        std::vector<std::string> variants;
        size_t active = 0;
    };
    std::map<std::string, HeldTable> tableOfHolder;
    struct HashedString {
        std::string text;
        long prefix = 0;
        bool prefixIndex = false, indexed = false;
        long postfix = 0;
    };
    std::optional<std::map<long, HashedString>> hasher;
    std::vector<std::string> notes;
    std::optional<std::vector<Json>> alternative;

    ImportOptions options;
    Ctx(const FcDocument& d, const kernel::Kernel& kk) : fc(d), k(kk), regen(kk) {}

    std::string allocate(doc::IdKind kind) { return doc::allocate(base, kind); }

    std::optional<regen::PartResult> regenerate(std::string* error = nullptr);
    regen::StatePtr state();
    regen::StatePtr state_;
    bool stateValid_ = false;
    void touch() { stateValid_ = false; }

    std::optional<kernel::Shape> fcShape(const Object& o, const std::string& property = "Shape");
    std::optional<BrepIndex> fcIndex(const Object& o, const std::string& property = "Shape");

    std::optional<std::vector<std::string>> edgeNames(const Object& o, const std::vector<std::string>& subs);
    std::optional<std::vector<std::string>> faceNames(const Object& o, const std::vector<std::string>& subs);

    Placement placementOf(const Object& o) const;

    std::optional<std::string> convertExpression(const std::string& fcExpr, const std::string& ownerSheet = {});
    std::optional<std::string> boundExpression(const Object& o, const std::string& path);
};

std::optional<std::string> faceFromElementName(Ctx& c, const std::string& shadow);
std::optional<std::string> edgeFromElementName(Ctx& c, const std::string& element);
std::optional<std::string> vertexFromElementName(Ctx& c, const std::string& element);
std::optional<std::string> matchSubElement(const kernel::Kernel& k, const regen::PartState& st, const kernel::Shape& shape,
                                           const BrepIndex& index, const std::string& sub, const Placement& G);

extern const std::vector<std::string> HOLE_ISO_COARSE;
extern const std::vector<std::string> HOLE_ISO_FINE;

bool isAssemblyAuxGroup(const Object& o);

void importAssembly(Ctx& c, const Object& assembly);

std::string mm(double v);
std::string deg(double radians);
std::string degValue(double degrees);
double roundValue(double v);

Result<Json> convertSketch(Ctx& c, const Object& sk, const std::set<std::string>& holeSketches);

bool isOriginFeature(const Object& o);
bool isSketch(const Object& o);

std::variant<std::vector<Json>, Unmapped> convertFeature(Ctx& c, const Object& o);

bool parallel(const Vec3& a, const Vec3& b, double tol = 1e-9);
std::string datumPlaneFor(const Point3& p, const Vec3& n);
std::string datumAxisFor(const Point3& p, const Vec3& dir, bool* reversed);
std::string datumAxisParallel(const Vec3& dir, bool* reversed);

std::string hexColor(uint32_t rgb);
void markCopyObjects(Ctx& c);
std::vector<doc::Instance::VariantRow> copyVariantRows(Ctx& c, const Object& link);
std::vector<doc::Instance::Override> copyOverrides(Ctx& c, const Object& link);
const Json* freecadLibraryMaterial(const std::string& uuid);
Json freecadMaterialCopy(const Json& card);
std::optional<std::string> freecadMaterialUuid(const Json& material);

}
