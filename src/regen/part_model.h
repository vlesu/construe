// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/assembly_model.h"
#include "doc/types.h"
#include "base_geom/approx.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "regen/regen_export.h"
#include "regen/results.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::doc {
struct Document;
struct DrawingView;
}

namespace construe::appearance {
struct Looks;
}

namespace construe::sketch3d {
struct Solution;
}

namespace construe::regen {

struct Body {
    std::string id;
    kernel::Shape shape;
    std::vector<std::string> bases;
};

struct WorldCurve {
    enum class Kind { Line, Arc, Circle };
    std::string id;
    Kind kind = Kind::Line;
    Point3 a = Point3::Zero(), b = Point3::Zero(), center = Point3::Zero();
    Vec3 axis = Vec3::UnitZ();
    double radius = 0;
};

struct SketchEntry {
    sketch::SketchResult result;
    Plane frame;
    std::map<std::string, sketch::Projection> projections;
    std::vector<WorldCurve> curves;
    std::vector<WorldCurve> constructionCurves;
    std::map<std::string, Point3> points;
    std::shared_ptr<const sketch3d::Solution> space;
};

struct RefAxis {
    Point3 point = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
};

struct ToolEntry {
    kernel::Shape shape;
    std::vector<std::string> bases;
    std::string operation;
    kernel::Shape removed;
    std::vector<std::string> removedBases;
    struct RebuildCopy {
        kernel::Motion m;
        std::vector<std::pair<std::string, std::string>> names;
    };
    std::string rebuild;
    std::vector<RebuildCopy> copies;
};

struct ThreadEntry {
    std::string feature, designation;
    bool internal = false;
    Point3 origin = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    double radius = 0, d = 0, pitch = 0, length = 0;
    double height = 0;
    double taper = 0;
    bool left = false;
};

struct GearEntry {
    std::string feature;
    bool internal = false, sector = false;
    double module = 0, shift = 0;
    int teeth = 0;
    int formed = 0;
    std::string accuracy;
    std::string rack;
    bool spline = false;
    double alpha = 0, alphaN = 0;
    std::string centering;
    bool roundRoot = false;
    double nominal = 0;
    std::string designation;
    Point3 origin = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    Vec3 ref = Vec3::UnitX();
    double width = 0;
    double start = 0, angle = 0;
    double d = 0, da = 0, df = 0;
    kernel::Shape fill;
    double beta = 0;
    bool left = false;
    std::string form;
    double length = 0;
    int mateTeeth = 0;
    double shaftAngle = 0, coneAngle = 0, coneDistance = 0;
    int starts = 0;
    double diameterFactor = 0, lead = 0, workingDistance = 0;
    std::string wormType;
};

struct SprocketEntry {
    std::string feature;
    std::string chain;
    std::string kind = "roller";
    bool plain = false;
    int teeth = 0, rows = 1;
    double pitch = 0, roller = 0, innerWidth = 0, rowPitch = 0, plate = 0;
    double dd = 0, De = 0, Di = 0, Lx = 0, Dc = 0;
    double r = 0, r1 = 0, r2 = 0, toothWidth = 0, crownWidth = 0;
    double r3 = 0, h3 = 0;
    Point3 origin = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    Vec3 ref = Vec3::UnitX();
    double phase = 0;
    kernel::Shape fill;
};

struct PulleyEntry {
    std::string feature;
    std::string kind;
    std::string section;
    struct Step {
        double dp = 0;
        double de = 0;
        int grooves = 1;
        double offset = 0;
        double width = 0;
    };
    std::vector<Step> steps;
    double Wp = 0, b = 0, h = 0, e = 0, f = 0, r = 0, angle = 0;
    double crown = 0;
    int teeth = 0;
    double dpMin = 0, dpMax = 0;
    Point3 origin = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
};

struct ElasticEntry;

struct SpringEntry {
    std::string feature;
    Point3 origin = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    double pitch = 0, turns = 0;
    double radius = 0;
    double wire = 0;
    double height = 0;
};

struct SheetEntry {
    std::shared_ptr<const sheet::Model> model;
    std::string body;
    kernel::Shape folded;
    kernel::Shape flat;
    std::vector<std::string> flatBases;
    double overlap = 0;
    double foldOverlap = 0;
};

struct AssemblyPart {
    std::string path;
    Motion3 world;
    std::shared_ptr<const PartState> local;
    std::string element, file;
};

struct PartState;
struct FrameEntry {
    Json report;
    std::vector<std::pair<std::string, std::shared_ptr<const PartState>>> members;
};

struct DressEntry {
    bool fillet = true;
    double size = 0;
    struct Edge {
        Point3 key = Point3::Zero();
        double size2 = 0, angle = 0;
        bool flip = false;
    };
    std::vector<Edge> edges;
};

struct FreeformEntry {
    std::map<std::string, Point3> nodes;
    std::vector<std::pair<std::string, std::array<std::string, 4>>> sides;
    std::vector<std::pair<std::string, std::string>> sharp;
    std::vector<std::string> mirrored;
    std::map<std::string, std::string> faceNames;
    std::map<std::string, std::string> bindings;
    std::map<std::string, std::pair<double, double>> seams;
    int level = 0;
};

struct PartState {
    std::vector<Body> bodies;
    naming::NameTable names;
    std::map<std::string, SketchEntry> sketches;
    std::map<std::string, Plane> planes;
    std::map<std::string, RefAxis> axes;
    std::map<std::string, Plane> csys;
    std::map<std::string, Point3> points;
    std::map<std::string, approx::Curve3> curves;
    std::map<std::string, approx::Surface3> surfaces;
    std::map<std::string, FreeformEntry> freeforms;
    std::map<std::string, ToolEntry> tools;
    std::vector<ThreadEntry> threads;
    std::vector<GearEntry> gears;
    std::vector<SprocketEntry> sprockets;
    std::vector<PulleyEntry> pulleys;
    std::map<std::string, DriveEntry> drives;
    std::vector<SpringEntry> springs;
    std::shared_ptr<const ElasticEntry> elastic;
    std::optional<SheetEntry> sheet;
    std::shared_ptr<const PartState> context;
    std::optional<Error> contextError;
    std::vector<AssemblyPart> assemblyParts;
    std::map<std::string, Json> connections;
    std::map<std::string, std::vector<std::pair<std::string, kernel::Motion>>> patterns;
    std::map<std::string, FrameEntry> frames;
    std::map<std::string, DressEntry> dresses;
    std::map<std::string, Json> molds;
};

using StatePtr = std::shared_ptr<const PartState>;

struct EvalResult {
    FeatureStatus status = FeatureStatus::Ok;
    std::vector<Message> messages;
    StatePtr stateOut;
    kernel::Shape tool;
};

using EvalPtr = std::shared_ptr<const EvalResult>;

struct PartResult;
struct DrawingCutFace {
    int body = 0;
    Vec3 normal = Vec3::UnitZ();
    std::vector<std::vector<Point3>> loops;
};
struct DrawingWeld {
    size_t body = 0;
    std::string name, label;
    double length = 0;
    bool filler = true;
    bool operator==(const DrawingWeld&) const = default;
};

struct OmittedAxis {
    Point3 origin = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    double t0 = 0, t1 = 0, radius = 0;
};

struct DrawingModel {
    StatePtr state;
    std::vector<kernel::PlacedShape> bodies;
    std::vector<std::string> colors;
    std::shared_ptr<const appearance::Looks> looks;
    std::vector<std::string> hatches;
    std::vector<std::string> bodyInstances;
    std::vector<std::string> partKeys;
    std::vector<std::string> weldHosts;
    std::vector<DrawingWeld> welds;
    std::vector<DrawingCutFace> cutFaces;
    AssemblyPtr assembly;
    std::vector<OmittedAxis> omittedAxes;
    std::optional<Error> error;
    std::shared_ptr<const doc::Document> modelDoc;
    std::shared_ptr<const PartResult> modelResult;
};
CONSTRUE_REGEN_API bool sameDrawingModels(const std::map<std::string, DrawingModel>& a, const std::map<std::string, DrawingModel>& b);
CONSTRUE_REGEN_API std::string drawingModelKey(const std::string& absFile, const std::string& element);
CONSTRUE_REGEN_API std::string drawingModelElement(const std::string& element, bool exploded);
CONSTRUE_REGEN_API std::string viewModelKeyElement(const doc::DrawingView& v);
CONSTRUE_REGEN_API std::string drawingModelElement(const doc::DrawingView& base);
inline constexpr double DRAWING_GROOVE_MAX_WIDTH = 12;
inline constexpr double DRAWING_GROOVE_MAX_DEPTH = 5;
inline constexpr double DRAWING_GAP_MAX = 1;
struct DrawingVariant {
    bool simplified = false;
    std::vector<std::string> hide;
    std::string mate, value;
    bool empty() const { return !simplified && hide.empty() && mate.empty(); }
};
CONSTRUE_REGEN_API std::string drawingVariantElement(const std::string& modelElement, const DrawingVariant& v);
struct DrawingViewVariants {
    DrawingVariant main;
    std::optional<DrawingVariant> environment, extreme;
};
CONSTRUE_REGEN_API DrawingViewVariants drawingViewVariants(const doc::DrawingView& base);
CONSTRUE_REGEN_API std::string drawingViewElement(const doc::DrawingView& base);
CONSTRUE_REGEN_API std::string drawingSectionsElement(const std::string& modelElement, const std::optional<std::vector<std::string>>& sections);
CONSTRUE_REGEN_API std::string drawingInstancesElement(const std::string& modelElement, int shown);

struct PartResult {
    uint64_t revision = 0;
    std::map<std::string, FeatureResult> featureStatus;
    StatePtr final;
    std::map<std::string, StatePtr> after;
    StatePtr initial;
    uint64_t finalKey = 0;
    expr::VariableTable variables;
    std::map<std::string, std::vector<expr::VariableEntry>> dimensionNames;
    AssemblyPtr assembly;
    std::map<std::string, DrawingModel> models;
    StatePtr specAssembly;
};

CONSTRUE_REGEN_API RegenSummary summaryOf(const PartResult& r);

struct BodyTarget {
    std::string source;
    sketch::Projection geometry;
    bool revolution = false;
};

}
