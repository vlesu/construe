// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/document.h"
#include "doc/schema_version.h"
#include "doc/document_box.h"
#include "doc/library_standard.h"
#include "sketch/data.h"
#include "doc/json_io.h"

#include <cassert>

#include "appearance/appearance.h"
#include "base_util/base64.h"
#include "base_util/charconv.h"
#include "base_ids/ids.h"
#include "doc/json_fields.h"
#include "doc/migrations.h"
#include "doc/traverse.h"
#include "doc/schema_ops.h"
#include "sketch/sketch.h"
#include "pmi/pmi.h"
#include "pmi/weld.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <mutex>
#include <shared_mutex>
#include <type_traits>
#include <utility>

namespace construe::doc {

namespace {

struct FeatureTypeName {
    FeatureType type;
    const char* name;
};
constexpr FeatureType LAST_FEATURE_TYPE = FeatureType::Derive;
constexpr FeatureTypeName FEATURE_TYPE_NAMES[] = {
    {FeatureType::Sketch, "sketch"},           {FeatureType::Extrude, "extrude"},
    {FeatureType::Revolve, "revolve"},         {FeatureType::Fillet, "fillet"},
    {FeatureType::Chamfer, "chamfer"},         {FeatureType::Plane, "plane"},
    {FeatureType::Axis, "axis"},               {FeatureType::Pattern, "pattern"},
    {FeatureType::Mirror, "mirror"},           {FeatureType::Shell, "shell"},
    {FeatureType::Draft, "draft"},             {FeatureType::Sweep, "sweep"},
    {FeatureType::Loft, "loft"},               {FeatureType::Hole, "hole"},
    {FeatureType::Thread, "thread"},           {FeatureType::Import, "import"},
    {FeatureType::SheetMetal, "sheetMetal"},   {FeatureType::SheetWall, "sheetWall"},
    {FeatureType::SheetFlange, "sheetFlange"}, {FeatureType::SheetBend, "sheetBend"},
    {FeatureType::SheetCut, "sheetCut"},       {FeatureType::Gear, "gear"},
    {FeatureType::Connection, "connection"},   {FeatureType::ConnectionCut, "connectionCut"},
    {FeatureType::Frame, "frame"},             {FeatureType::Rib, "rib"}, {FeatureType::Freeform, "freeform"},
    {FeatureType::Csys, "csys"},               {FeatureType::SheetCorner, "sheetCorner"},
    {FeatureType::SheetForm, "sheetForm"},     {FeatureType::ParamCurve, "paramCurve"},
    {FeatureType::ParamSurface, "paramSurface"}, {FeatureType::SolidFromSurface, "solidFromSurface"},
    {FeatureType::TabSlot, "tabSlot"},         {FeatureType::Point, "point"},
    {FeatureType::Sketch3d, "sketch3d"},       {FeatureType::SurfaceCopy, "surfaceCopy"}, {FeatureType::Thicken, "thicken"}, {FeatureType::SurfaceTrim, "surfaceTrim"},
    {FeatureType::Sprocket, "sprocket"},       {FeatureType::PulleyGroove, "pulleyGroove"}, {FeatureType::Drive, "drive"},
    {FeatureType::PartingLine, "partingLine"}, {FeatureType::Mold, "mold"},         {FeatureType::MoldSide, "moldSide"},
    {FeatureType::MoldInsert, "moldInsert"},   {FeatureType::MoldFeed, "moldFeed"}, {FeatureType::MoldPocket, "moldPocket"},
    {FeatureType::MoldCooling, "moldCooling"}, {FeatureType::Derive, "derive"},
};
constexpr size_t FEATURE_TYPE_COUNT = static_cast<size_t>(LAST_FEATURE_TYPE) + 1;

constexpr bool featureTypeTableInEnumOrder() {
    for (size_t i = 0; i < std::size(FEATURE_TYPE_NAMES); ++i)
        if (static_cast<size_t>(FEATURE_TYPE_NAMES[i].type) != i) return false;
    return true;
}
static_assert(std::size(FEATURE_TYPE_NAMES) == FEATURE_TYPE_COUNT, "a row per feature type");
static_assert(featureTypeTableInEnumOrder(), "rows in the enum order");

constexpr auto FEATURE_TYPES = [] {
    std::array<FeatureType, FEATURE_TYPE_COUNT> out{};
    for (size_t i = 0; i < FEATURE_TYPE_COUNT; ++i) out[i] = FEATURE_TYPE_NAMES[i].type;
    return out;
}();

}

size_t mateRefCount(const std::string& type) { return type == "symmetric" || type == "width" ? 3 : 2; }

std::vector<std::string> mateCoordinates(const std::string& type, const std::string& kind) {
    if (type == "distance" || type == "angle") return {"value"};
    if (type == "concentric") return {"angle", "axial"};
    if (type == "slot") return {"stroke", "angle"};
    if (type == "universal") return {"angle"};
    if (type != "joint") return {};
    if (kind == "revolute") return {"angle"};
    if (kind == "slider") return {"stroke"};
    if (kind == "cylindrical") return {"angle", "stroke"};
    if (kind == "planar") return {"x", "y", "angle"};
    if (kind == "ball") return {"angle", "angle2", "angle3"};
    return {};
}

const std::string& LibraryPart::titleIn(const std::string& language) const {
    const auto it = titles.find(language);
    return it != titles.end() ? it->second : title;
}

const std::string& LibraryPart::ruleFor(const std::string& standard) const {
    for (const auto& d : designations)
        if (d.standard == standard) return d.designation;
    return designation;
}

std::vector<std::string> LibraryPart::rowsFor(const std::string& standard, const std::vector<std::string>& all) const {
    for (const auto& d : designations)
        if (d.standard == standard && !d.rows.empty()) return d.rows;
    std::vector<std::string> out;
    for (const auto& r : all)
        if (std::none_of(designations.begin(), designations.end(),
                         [&](const Designation& d) { return std::find(d.rows.begin(), d.rows.end(), r) != d.rows.end(); }))
            out.push_back(r);
    return out;
}

SketchBox::SketchBox() : p_(new sketch::SketchData()) {}
SketchBox::SketchBox(const sketch::SketchData& s) : p_(new sketch::SketchData(s)) {}
SketchBox::SketchBox(sketch::SketchData&& s) : p_(new sketch::SketchData(std::move(s))) {}
SketchBox::SketchBox(const SketchBox& o) : p_(o.p_ ? new sketch::SketchData(*o.p_) : nullptr) {}
SketchBox::SketchBox(SketchBox&& o) noexcept = default;
SketchBox& SketchBox::operator=(const SketchBox& o) {
    if (this != &o) p_.reset(o.p_ ? new sketch::SketchData(*o.p_) : nullptr);
    return *this;
}
SketchBox& SketchBox::operator=(SketchBox&& o) noexcept = default;
SketchBox::~SketchBox() = default;
void SketchBox::Deleter::operator()(sketch::SketchData* p) const noexcept { delete p; }

DocumentBox::DocumentBox() : p_(new Document()) {}
DocumentBox::DocumentBox(const Document& d) : p_(new Document(d)) {}
DocumentBox::DocumentBox(Document&& d) : p_(new Document(std::move(d))) {}
DocumentBox::DocumentBox(const DocumentBox& o) : p_(o.p_ ? new Document(*o.p_) : nullptr) {}
DocumentBox::DocumentBox(DocumentBox&& o) noexcept = default;
DocumentBox& DocumentBox::operator=(const DocumentBox& o) {
    if (this != &o) p_.reset(o.p_ ? new Document(*o.p_) : nullptr);
    return *this;
}
DocumentBox& DocumentBox::operator=(DocumentBox&& o) noexcept = default;
DocumentBox::~DocumentBox() = default;
void DocumentBox::Deleter::operator()(Document* p) const noexcept { delete p; }

using namespace json_io;

size_t featureTypeCount() { return std::size(FEATURE_TYPES); }

std::span<const FeatureType> allFeatureTypes() { return FEATURE_TYPES; }

const char* featureTypeName(FeatureType t) {
    const auto i = static_cast<size_t>(t);
    return i < std::size(FEATURE_TYPE_NAMES) ? FEATURE_TYPE_NAMES[i].name : "?";
}

std::optional<FeatureType> featureTypeFromName(std::string_view name) {
    for (const auto& row : FEATURE_TYPE_NAMES)
        if (name == row.name) return row.type;
    return std::nullopt;
}

void axisRefFeatureRefs(const Json& r, const std::string& path, std::vector<FeatureRefInDef>& out) {
    if (!r.is_object()) return;
    if (r.contains("feature") && r["feature"].is_string()) out.push_back({r["feature"], "axis", path + "/feature"});
    if (r.contains("normal") && r["normal"].is_object() && r["normal"].contains("feature") && r["normal"]["feature"].is_string())
        out.push_back({r["normal"]["feature"], "plane", path + "/normal/feature"});
    if (r.contains("sketchLine") && r["sketchLine"].is_object() && r["sketchLine"].contains("sketch") && r["sketchLine"]["sketch"].is_string())
        out.push_back({r["sketchLine"]["sketch"], "curves", path + "/sketchLine/sketch"});
    if (r.contains("curveTangent") && r["curveTangent"].is_object() && r["curveTangent"].contains("feature") && r["curveTangent"]["feature"].is_string())
        out.push_back({r["curveTangent"]["feature"], "paramCurve", path + "/curveTangent/feature"});
    if (r.contains("revolveAxis") && r["revolveAxis"].is_string()) out.push_back({r["revolveAxis"], "revolve", path + "/revolveAxis"});
}

Json revolveAxisJson(const RevolveData& r) {
    if (!r.axisRef().is_null()) return r.axisRef();
    return !r.axisFeature().empty() ? Json{{"feature", r.axisFeature()}}
           : r.axisDatum().empty()  ? Json{{"sketchLine", r.axisSketchLine()}}
                                  : Json{{"datum", r.axisDatum()}};
}

void csysFeatureRefs(const Json& j, const std::string& prefix, std::vector<FeatureRefInDef>& out) {
    if (j.is_object()) {
        for (auto it = j.begin(); it != j.end(); ++it)
            if (it.key() == "csys" && it.value().is_string()) out.push_back({it.value().get<std::string>(), "csys", prefix + "/csys"});
            else csysFeatureRefs(it.value(), prefix + "/" + it.key(), out);
    } else if (j.is_array()) {
        for (size_t i = 0; i < j.size(); ++i) csysFeatureRefs(j[i], prefix + "/" + std::to_string(i), out);
    }
}

void json_io::targetRefFeatureRefs(const Json& r, const std::string& path, std::vector<FeatureRefInDef>& out) {
    if (!r.is_object()) return;
    if (r.contains("sketchPoint") && r["sketchPoint"].is_object() && r["sketchPoint"].contains("sketch") && r["sketchPoint"]["sketch"].is_string())
        out.push_back({r["sketchPoint"]["sketch"], "curves", path + "/sketchPoint/sketch"});
    if (r.contains("curvePoint") && r["curvePoint"].is_object() && r["curvePoint"].contains("feature") && r["curvePoint"]["feature"].is_string())
        out.push_back({r["curvePoint"]["feature"], "paramCurve", path + "/curvePoint/feature"});
    if (r.contains("csys") && r["csys"].is_string()) out.push_back({r["csys"], "csys", path + "/csys"});
    if (r.contains("feature") && r["feature"].is_string() && !r.contains("datum")) out.push_back({r["feature"], "target", path + "/feature"});
}

bool json_io::kindMatches(FeatureType t, const std::string& expected, bool surfaceAllowed) {
    if (expected == "curves") return t == FeatureType::Sketch || t == FeatureType::Sketch3d;
    if (expected != "target") return featureTypeName(t) == expected;
    return t == FeatureType::Point || t == FeatureType::Plane ||
           (surfaceAllowed && (t == FeatureType::ParamSurface || t == FeatureType::SurfaceCopy));
}

std::vector<FeatureRefInDef> refGeomFeatureRefs(const Json& def) {
    std::vector<FeatureRefInDef> out;
    auto planeRef = [&](const Json& r, const std::string& path) {
        if (r.is_object() && r.contains("feature") && r["feature"].is_string()) out.push_back({r["feature"], "plane", path + "/feature"});
    };
    auto lineRef = [&](const Json& r, const std::string& path) { axisRefFeatureRefs(r, path, out); };
    auto pointRef = [&](const Json& r, const std::string& path) {
        if (r.is_object() && r.contains("sketchPoint") && r["sketchPoint"].is_object() && r["sketchPoint"].contains("sketch") &&
            r["sketchPoint"]["sketch"].is_string())
            out.push_back({r["sketchPoint"]["sketch"], "curves", path + "/sketchPoint/sketch"});
        if (r.is_object() && r.contains("curvePoint") && r["curvePoint"].is_object() && r["curvePoint"].contains("feature") &&
            r["curvePoint"]["feature"].is_string())
            out.push_back({r["curvePoint"]["feature"], "paramCurve", path + "/curvePoint/feature"});
        if (r.is_object() && r.contains("feature") && r["feature"].is_string() && !r.contains("datum"))
            out.push_back({r["feature"], "point", path + "/feature"});
    };
    if (def.contains("ref")) planeRef(def["ref"], "/ref");
    if (def.contains("to")) targetRefFeatureRefs(def["to"], "/to", out);
    if (def.contains("axis")) lineRef(def["axis"], "/axis");
    if (def.contains("refs") && def["refs"].is_array())
        for (size_t i = 0; i < def["refs"].size(); ++i) planeRef(def["refs"][i], "/refs/" + std::to_string(i));
    if (def.contains("points") && def["points"].is_array())
        for (size_t i = 0; i < def["points"].size(); ++i) pointRef(def["points"][i], "/points/" + std::to_string(i));
    if (def.contains("point")) pointRef(def["point"], "/point");
    if (def.contains("origin")) pointRef(def["origin"], "/origin");
    if (def.contains("x")) lineRef(def["x"], "/x");
    if (def.contains("y")) lineRef(def["y"], "/y");
    if (def.contains("xy")) planeRef(def["xy"], "/xy");
    if (def.contains("curve") && def["curve"].is_object() && def["curve"].contains("feature") && def["curve"]["feature"].is_string())
        out.push_back({def["curve"]["feature"], "paramCurve", "/curve/feature"});
    if (def.contains("curve") && def["curve"].is_object() && def["curve"].contains("sketchCurve") && def["curve"]["sketchCurve"].is_object() &&
        def["curve"]["sketchCurve"].contains("sketch") && def["curve"]["sketchCurve"]["sketch"].is_string())
        out.push_back({def["curve"]["sketchCurve"]["sketch"], "curves", "/curve/sketchCurve/sketch"});
    if (def.contains("line")) lineRef(def["line"], "/line");
    if (def.contains("plane") && def["plane"].is_object()) planeRef(def["plane"], "/plane");
    if (def.contains("of") && def["of"].is_object() && def["of"].contains("sketchCurve") && def["of"]["sketchCurve"].is_object() &&
        def["of"]["sketchCurve"].contains("sketch") && def["of"]["sketchCurve"]["sketch"].is_string())
        out.push_back({def["of"]["sketchCurve"]["sketch"], "curves", "/of/sketchCurve/sketch"});
    csysFeatureRefs(def, "", out);
    return out;
}

std::vector<FeatureRefInDef> frameFeatureRefs(const Json& def) {
    std::vector<FeatureRefInDef> out;
    if (def.contains("groups") && def["groups"].is_array())
        for (size_t i = 0; i < def["groups"].size(); ++i) {
            const Json& g = def["groups"][i];
            if (!g.is_object() || !g.contains("segments") || !g["segments"].is_array()) continue;
            for (size_t j = 0; j < g["segments"].size(); ++j)
                if (const Json& sref = g["segments"][j]; sref.is_string()) {
                    const std::string v = sref.get<std::string>();
                    out.push_back({v.substr(0, v.find(':')), "curves", "/groups/" + std::to_string(i) + "/segments/" + std::to_string(j)});
                }
        }
    if (def.contains("plates") && def["plates"].is_array())
        for (size_t i = 0; i < def["plates"].size(); ++i)
            if (const Json& pl = def["plates"][i]; pl.is_object() && pl.contains("sketch") && pl["sketch"].is_string())
                out.push_back({pl["sketch"].get<std::string>(), "sketch", "/plates/" + std::to_string(i) + "/sketch"});
    if (def.contains("trims") && def["trims"].is_array())
        for (size_t i = 0; i < def["trims"].size(); ++i) {
            const Json& t = def["trims"][i];
            if (!t.is_object() || !t.contains("to") || !t["to"].is_array()) continue;
            for (size_t j = 0; j < t["to"].size(); ++j)
                if (const Json& to = t["to"][j]; to.is_string()) {
                    const std::string v = to.get<std::string>();
                    if (v.size() > 1 && v[0] == 'f' && v.find('/') != std::string::npos)
                        out.push_back({v.substr(0, v.find('/')), "frame", "/trims/" + std::to_string(i) + "/to/" + std::to_string(j)});
                }
        }
    return out;
}

std::vector<FeatureRefInDef> patternFeatureRefs(const Json& def) {
    std::vector<FeatureRefInDef> out;
    if (def.contains("surface") && def["surface"].is_string())
        out.push_back({def["surface"], "paramSurface", "/surface"});
    if (def.contains("features") && def["features"].is_array())
        for (size_t i = 0; i < def["features"].size(); ++i)
            if (def["features"][i].is_string()) out.push_back({def["features"][i], "tool", "/features/" + std::to_string(i)});
    auto lineRef = [&](const Json& r, const std::string& path) { axisRefFeatureRefs(r, path, out); };
    if (def.contains("directions") && def["directions"].is_array())
        for (size_t i = 0; i < def["directions"].size(); ++i)
            if (def["directions"][i].is_object() && def["directions"][i].contains("ref"))
                lineRef(def["directions"][i]["ref"], "/directions/" + std::to_string(i) + "/ref");
    if (def.contains("axis")) lineRef(def["axis"], "/axis");
    if (def.contains("sketch") && def["sketch"].is_string()) out.push_back({def["sketch"], "sketch", "/sketch"});
    if (def.contains("end") && def["end"].is_object() && def["end"].contains("to") && def["end"]["to"].is_array())
        for (size_t i = 0; i < def["end"]["to"].size(); ++i) targetRefFeatureRefs(def["end"]["to"][i], "/end/to/" + std::to_string(i), out);
    if (def.contains("refPoints") && def["refPoints"].is_array())
        for (size_t i = 0; i < def["refPoints"].size(); ++i)
            if (def["refPoints"][i].is_string()) out.push_back({def["refPoints"][i], "point", "/refPoints/" + std::to_string(i)});
    if (def.contains("loft") && def["loft"].is_string())
        out.push_back({def["loft"], "sketch", "/loft"});
    if (def.contains("constraints") && def["constraints"].is_array())
        for (size_t i = 0; i < def["constraints"].size(); ++i) {
            const Json& c = def["constraints"][i];
            if (!c.is_object() || !c.contains("plane") || !c["plane"].is_object()) continue;
            const std::string path = "/constraints/" + std::to_string(i) + "/plane";
            if (c["plane"].contains("feature") && c["plane"]["feature"].is_string()) out.push_back({c["plane"]["feature"], "plane", path + "/feature"});
        }
    if (def.contains("curve") && def["curve"].is_object() && def["curve"].contains("sketchCurve") && def["curve"]["sketchCurve"].is_object() &&
        def["curve"]["sketchCurve"].contains("sketch") && def["curve"]["sketchCurve"]["sketch"].is_string())
        out.push_back({def["curve"]["sketchCurve"]["sketch"], "curves", "/curve/sketchCurve/sketch"});
    if (def.contains("boundary") && def["boundary"].is_object() && def["boundary"].contains("sketch") && def["boundary"]["sketch"].is_string())
        out.push_back({def["boundary"]["sketch"], "sketch", "/boundary/sketch"});
    if (def.contains("sections") && def["sections"].is_array())
        for (size_t i = 0; i < def["sections"].size(); ++i)
            if (def["sections"][i].is_object() && def["sections"][i].contains("sketch") && def["sections"][i]["sketch"].is_string())
                out.push_back({def["sections"][i]["sketch"], "sketch", "/sections/" + std::to_string(i) + "/sketch"});
    if (def.contains("path") && def["path"].is_object() && def["path"].contains("sketch") && def["path"]["sketch"].is_string())
        out.push_back({def["path"]["sketch"], "curves", "/path/sketch"});
    if (def.contains("guides") && def["guides"].is_array())
        for (size_t i = 0; i < def["guides"].size(); ++i)
            if (def["guides"][i].is_object() && def["guides"][i].contains("sketch") && def["guides"][i]["sketch"].is_string())
                out.push_back({def["guides"][i]["sketch"], "curves", "/guides/" + std::to_string(i) + "/sketch"});
    if (def.contains("centerline") && def["centerline"].is_object() && def["centerline"].contains("sketch") && def["centerline"]["sketch"].is_string())
        out.push_back({def["centerline"]["sketch"], "curves", "/centerline/sketch"});
    if (def.contains("path") && def["path"].is_object() && def["path"].contains("feature") && def["path"]["feature"].is_string())
        out.push_back({def["path"]["feature"], "paramCurve", "/path/feature"});
    for (const char* key : {"plane", "neutral"})
        if (def.contains(key) && def[key].is_object() && def[key].contains("feature") && def[key]["feature"].is_string())
            out.push_back({def[key]["feature"], "plane", std::string("/") + key + "/feature"});
    if (def.contains("inputs") && def["inputs"].is_object())
        for (auto it = def["inputs"].begin(); it != def["inputs"].end(); ++it)
            if (it.value().is_object() && it.value().contains("sketch") && it.value()["sketch"].is_string())
                out.push_back({it.value()["sketch"], "sketch", "/inputs/" + it.key() + "/sketch"});
    csysFeatureRefs(def, "", out);
    return out;
}

namespace {
template <class F, class Fn>
void walkFeatureExpressions(F& f, Fn&& fn) {
    constexpr bool writable = !std::is_const_v<F>;
    using J = std::conditional_t<writable, Json, const Json>;
    if (auto* s = f.sketchData()) {
        for (auto& c : s->constraints)
            if (c.value && sketch::isDimensionType(c.type))
                fn(*c.value, sketch::isAngleDimension(c.type) ? ExprDim::Angle : sketch::isNumberDimension(c.type) ? ExprDim::Number : ExprDim::Length,
                   c.driving.value_or(true));
        for (auto& e : s->entities) {
            if (!e.formula || !e.formula->curve.empty()) continue;
            fn(e.formula->from, ExprDim::Free, true);
            fn(e.formula->to, ExprDim::Free, true);
            fn(e.formula->x, ExprDim::Length, true);
            fn(e.formula->y, ExprDim::Length, true);
            if (e.formula->tolerance) fn(*e.formula->tolerance, ExprDim::Length, true);
        }
    } else if (auto* x = std::get_if<ExtrudeData>(&f.data())) {
        if (x->endType() == "blind" || x->endType() == "symmetric") fn(x->depth(), ExprDim::Length, true);
        if (x->endType() == "upTo" && !x->upToOffset().empty()) fn(x->upToOffset(), ExprDim::Length, true);
        if (!x->tabLeft().empty()) fn(x->tabLeft(), ExprDim::Length, true);
        if (!x->tabRight().empty()) fn(x->tabRight(), ExprDim::Length, true);
        if (!x->thinThickness().empty()) fn(x->thinThickness(), ExprDim::Length, true);
        if (!x->startOffset().empty()) fn(x->startOffset(), ExprDim::Length, true);
        if (x->end2Type() == "blind") fn(x->end2Depth(), ExprDim::Length, true);
        if (x->end2Type() == "upTo" && !x->end2Offset().empty()) fn(x->end2Offset(), ExprDim::Length, true);
        if (!x->draftAngle().empty()) fn(x->draftAngle(), ExprDim::Angle, true);
        if (!x->draft2Angle().empty()) fn(x->draft2Angle(), ExprDim::Angle, true);
    } else if (auto* r = std::get_if<RevolveData>(&f.data())) {
        if (r->angleType() != "full") fn(r->angleValue(), ExprDim::Angle, true);
        if (!r->angleValue2().empty()) fn(r->angleValue2(), ExprDim::Angle, true);
        if (!r->thinThickness().empty()) fn(r->thinThickness(), ExprDim::Length, true);
    } else if (auto* e = std::get_if<EdgeFeatureData>(&f.data())) {
        fn(e->size(), ExprDim::Length, true);
        if (!e->mode().empty()) fn(e->size2(), e->mode() == "distanceAngle" ? ExprDim::Angle : ExprDim::Length, true);
        for (auto& v : e->variable())
            for (auto& p : v.points) fn(p.radius, ExprDim::Length, true);
    } else if (auto* g = std::get_if<RefGeomData>(&f.data())) {
        auto field = [&](const char* key, ExprDim dim) {
            if (g->def().contains(key) && g->def()[key].is_string()) {
                std::string t = g->def()[key];
                if constexpr (writable) {
                    fn(t, dim, true);
                    g->def()[key] = t;
                } else {
                    fn(std::as_const(t), dim, true);
                }
            }
        };
        if (f.type() == FeatureType::Plane) field("distance", ExprDim::Length), field("angle", ExprDim::Angle), field("at", ExprDim::Number);
        if (f.type() == FeatureType::Point)
            for (const auto& [k, dim] : {std::pair<const char*, ExprDim>{"at", ExprDim::Number}, {"distance", ExprDim::Length}, {"x", ExprDim::Length},
                                         {"y", ExprDim::Length}, {"z", ExprDim::Length}})
                field(k, dim);
        if (f.type() == FeatureType::Csys) {
            for (const char* k : {"dx", "dy", "dz"}) field(k, ExprDim::Length);
            for (const char* k : {"rx", "ry", "rz"}) field(k, ExprDim::Angle);
        }
        if (f.type() == FeatureType::ParamCurve)
            for (const char* k : {"from", "to"}) field(k, ExprDim::Free);
        if (f.type() == FeatureType::ParamSurface)
            for (const char* k : {"uFrom", "uTo", "vFrom", "vTo"}) field(k, ExprDim::Free);
        if (f.type() == FeatureType::ParamCurve || f.type() == FeatureType::ParamSurface) {
            for (const char* k : {"x", "y", "z"}) field(k, ExprDim::Length);
            field("tolerance", ExprDim::Length);
        }
    } else if (auto* p = std::get_if<PatternData>(&f.data())) {
        auto field = [&](J& obj, const char* key, ExprDim dim) {
            if (obj.is_object() && obj.contains(key) && obj[key].is_string()) {
                std::string t = obj[key];
                if constexpr (writable) {
                    fn(t, dim, true);
                    obj[key] = t;
                } else {
                    fn(std::as_const(t), dim, true);
                }
            }
        };
        if (p->def().contains("directions") && p->def()["directions"].is_array())
            for (auto& d : p->def()["directions"]) field(d, "count", ExprDim::Number), field(d, "spacing", ExprDim::Length);
        field(p->def(), "count", ExprDim::Number);
        field(p->def(), "angle", ExprDim::Angle);
        if (f.type() == FeatureType::Pattern && p->def().contains("rows") && p->def()["rows"].is_array())
            for (auto& r : p->def()["rows"]) field(r, "x", ExprDim::Length), field(r, "y", ExprDim::Length), field(r, "z", ExprDim::Length), field(r, "angle", ExprDim::Angle);
        if (f.type() == FeatureType::Pattern)
            field(p->def(), "spacing", ExprDim::Length), field(p->def(), "margin", ExprDim::Length);
        field(p->def(), "thickness", ExprDim::Length);
        if (f.type() == FeatureType::Rib) field(p->def(), "draft", ExprDim::Angle);
        if (f.type() == FeatureType::Freeform) field(p->def(), "tolerance", ExprDim::Length);
        auto& def = p->def();
        if (f.type() == FeatureType::PartingLine || f.type() == FeatureType::Mold) field(def, "minAngle", ExprDim::Angle);
        if (f.type() == FeatureType::Mold) {
            if (def.contains("shrinkage"))
                for (const char* k : {"value", "sx", "sy", "sz"}) field(def["shrinkage"], k, ExprDim::Number);
            if (def.contains("block"))
                for (const char* k : {"margin", "sizeX", "sizeY", "sizeZ", "radius"}) field(def["block"], k, ExprDim::Length);
            if (def.contains("cavities")) {
                field(def["cavities"], "countX", ExprDim::Number), field(def["cavities"], "countY", ExprDim::Number);
                field(def["cavities"], "stepX", ExprDim::Length), field(def["cavities"], "stepY", ExprDim::Length);
            }
        }
        if (f.type() == FeatureType::MoldSide) field(def, "margin", ExprDim::Length), field(def, "ejectStroke", ExprDim::Length);
        if (f.type() == FeatureType::MoldInsert || f.type() == FeatureType::MoldPocket)
            field(def, "depth", ExprDim::Length), field(def, "radius", ExprDim::Length);
        if (f.type() == FeatureType::MoldFeed) {
            if (def.contains("runners") && def["runners"].is_array())
                for (auto& r : def["runners"]) {
                    for (const char* k : {"D", "width", "depth"}) field(r, k, ExprDim::Length);
                    field(r, "wallAngle", ExprDim::Angle);
                }
            if (def.contains("gates") && def["gates"].is_array())
                for (auto& g : def["gates"]) {
                    for (const char* k : {"b", "h", "l", "d"}) field(g, k, ExprDim::Length);
                    field(g, "cone", ExprDim::Angle), field(g, "tilt", ExprDim::Angle);
                }
            if (def.contains("coldSlug")) field(def["coldSlug"], "D", ExprDim::Length), field(def["coldSlug"], "depth", ExprDim::Length);
        }
        if (f.type() == FeatureType::MoldCooling) field(def, "d", ExprDim::Length);
        if (p->def().contains("end")) field(p->def()["end"], "depth", ExprDim::Length);
        if (f.type() == FeatureType::Hole && p->def().contains("end")) field(p->def()["end"], "offset", ExprDim::Length);
        if (f.type() == FeatureType::Thread)
            field(p->def(), "diameter", ExprDim::Length), field(p->def(), "pitch", ExprDim::Length), field(p->def(), "height", ExprDim::Length);
        field(p->def(), "length", ExprDim::Length);
        if (f.type() == FeatureType::SheetMetal) {
            field(p->def(), "radius", ExprDim::Length);
            field(p->def(), "kFactor", ExprDim::Number);
        }
        auto bendRows = [&] {
            if (!p->def().contains("bends") || !p->def()["bends"].is_array()) return;
            for (auto& row : p->def()["bends"])
                if (row.is_object() && row.contains("perforation"))
                    field(row["perforation"], "slot", ExprDim::Length), field(row["perforation"], "bridge", ExprDim::Length);
        };
        auto blocks = [&] {
            auto block = [&](const char* name, std::initializer_list<const char*> keys) {
                if (!p->def().contains(name) || !p->def()[name].is_object()) return;
                for (const char* k : keys) field(p->def()[name], k, ExprDim::Length);
            };
            block("relief", {"width", "depth", "bottomRadius", "edgeRadius"});
            block("edgeRelief", {"width", "gap", "innerRadius", "edgeRadius"});
            block("neighbourTrim", {"gap"});
            block("perforation", {"slot", "bridge"});
            bendRows();
        };
        if (f.type() == FeatureType::SheetMetal) blocks();
        if (f.type() == FeatureType::SheetWall) field(p->def(), "width", ExprDim::Length);
        if (f.type() == FeatureType::SheetWall) bendRows();
        if (f.type() == FeatureType::Gear) {
            field(p->def(), "module", ExprDim::Length);
            field(p->def(), "teeth", ExprDim::Number);
            field(p->def(), "shift", ExprDim::Number);
            field(p->def(), "width", ExprDim::Length);
            field(p->def(), "phase", ExprDim::Angle);
            if (p->def().contains("sector")) field(p->def()["sector"], "start", ExprDim::Angle), field(p->def()["sector"], "angle", ExprDim::Angle);
            if (p->def().contains("spline")) field(p->def()["spline"], "diameter", ExprDim::Length);
            if (p->def().contains("mate")) field(p->def()["mate"], "teeth", ExprDim::Number), field(p->def()["mate"], "shift", ExprDim::Number);
            if (p->def().contains("relief")) field(p->def()["relief"], "depth", ExprDim::Length), field(p->def()["relief"], "height", ExprDim::Length);
            field(p->def(), "helix", ExprDim::Angle);
            field(p->def(), "length", ExprDim::Length);
        }
        if (f.type() == FeatureType::Sprocket) {
            for (const char* k : {"pitch", "rollerDiameter", "innerWidth", "plateHeight", "rowPitch", "width"}) field(p->def(), k, ExprDim::Length);
            field(p->def(), "teeth", ExprDim::Number);
            field(p->def(), "rows", ExprDim::Number);
            field(p->def(), "phase", ExprDim::Angle);
            if (p->def().contains("sector")) field(p->def()["sector"], "start", ExprDim::Angle), field(p->def()["sector"], "angle", ExprDim::Angle);
            if (p->def().contains("crown"))
                for (const char* k : {"width", "radius", "chamfer"}) field(p->def()["crown"], k, ExprDim::Length);
            if (p->def().contains("jump")) {
                field(p->def()["jump"], "every", ExprDim::Number);
                field(p->def()["jump"], "lower", ExprDim::Length), field(p->def()["jump"], "bevel", ExprDim::Length);
            }
        }
        if (f.type() == FeatureType::PulleyGroove) {
            for (const char* k : {"diameter", "offset", "beltWidth", "crownHeight", "diameterMin", "diameterMax", "shift"}) field(p->def(), k, ExprDim::Length);
            field(p->def(), "grooves", ExprDim::Number);
            if (p->def().contains("profile")) {
                for (const char* k : {"width", "depth", "pitch", "edge", "radius", "height"}) field(p->def()["profile"], k, ExprDim::Length);
                field(p->def()["profile"], "teeth", ExprDim::Number);
                field(p->def()["profile"], "angle", ExprDim::Angle);
            }
            if (p->def().contains("steps") && p->def()["steps"].is_array())
                for (auto& s : p->def()["steps"]) field(s, "diameter", ExprDim::Length), field(s, "grooves", ExprDim::Number);
        }
        if (f.type() == FeatureType::Drive) {
            for (const char* k : {"pitch", "beltWidth", "beltThickness"}) field(p->def(), k, ExprDim::Length);
            field(p->def(), "ratio", ExprDim::Number);
            if (p->def().contains("length")) field(p->def()["length"], "value", ExprDim::Free);
            if (p->def().contains("wheels") && p->def()["wheels"].is_array())
                for (auto& w : p->def()["wheels"]) field(w, "radius", ExprDim::Length), field(w, "teeth", ExprDim::Number);
        }
        if (f.type() == FeatureType::Sweep) {
            field(p->def(), "pitch", ExprDim::Length);
            field(p->def(), "turns", ExprDim::Number);
            field(p->def(), "height", ExprDim::Length);
            field(p->def(), "startAngle", ExprDim::Angle);
        }
        if (f.type() == FeatureType::SheetFlange || f.type() == FeatureType::SheetBend) field(p->def(), "radius", ExprDim::Length);
        if (f.type() == FeatureType::SheetFlange || f.type() == FeatureType::SheetBend) field(p->def(), "radius2", ExprDim::Length);
        if (f.type() == FeatureType::SheetFlange) {
            if (p->def().contains("offsets")) field(p->def()["offsets"], "start", ExprDim::Length), field(p->def()["offsets"], "end", ExprDim::Length);
            field(p->def(), "gap", ExprDim::Length);
            if (p->def().contains("hem")) field(p->def()["hem"], "gap", ExprDim::Length);
        }
        if (f.type() == FeatureType::SheetFlange || f.type() == FeatureType::SheetBend) blocks();
        if (f.type() == FeatureType::SheetBend && p->def().contains("jog")) field(p->def()["jog"], "height", ExprDim::Length);
        if ((f.type() == FeatureType::SheetFlange || f.type() == FeatureType::SheetBend || f.type() == FeatureType::SheetWall) &&
            p->def().contains("stepped"))
            field(p->def()["stepped"], "count", ExprDim::Number), field(p->def()["stepped"], "pitch", ExprDim::Length);
        if (f.type() == FeatureType::SheetCorner) {
            field(p->def(), "gap", ExprDim::Length);
            field(p->def(), "overlap", ExprDim::Number);
            if (p->def().contains("relief")) field(p->def()["relief"], "size", ExprDim::Length);
        }
        if (f.type() == FeatureType::SheetForm && p->def().contains("tool"))
            for (const char* key : {"diameter", "topDiameter", "height", "length", "width"}) field(p->def()["tool"], key, ExprDim::Length);
        if (f.type() == FeatureType::Frame && p->def().contains("groups") && p->def()["groups"].is_array()) {
            auto placement = [&](J& obj) {
                if (obj.is_object() && obj.contains("offset") && obj["offset"].is_array())
                    for (auto& o : obj["offset"])
                        if (o.is_string()) {
                            std::string t = o;
                            if constexpr (writable) {
                                fn(t, ExprDim::Length, true);
                                o = t;
                            } else {
                                fn(std::as_const(t), ExprDim::Length, true);
                            }
                        }
                field(obj, "angle", ExprDim::Angle);
            };
            for (auto& g : p->def()["groups"]) {
                placement(g);
                field(g, "gap", ExprDim::Length);
                if (g.is_object() && g.contains("bend") && g["bend"].is_object()) {
                    field(g["bend"], "radius", ExprDim::Length);
                    field(g["bend"], "grip", ExprDim::Length);
                }
                if (g.is_object() && g.contains("members") && g["members"].is_object())
                    for (auto& m : g["members"]) placement(m);
            }
            if (p->def().contains("joints") && p->def()["joints"].is_array())
                for (auto& j : p->def()["joints"]) field(j, "gap", ExprDim::Length);
            if (p->def().contains("trims") && p->def()["trims"].is_array())
                for (auto& t : p->def()["trims"]) field(t, "gap", ExprDim::Length);
            if (p->def().contains("plates") && p->def()["plates"].is_array())
                for (auto& pl : p->def()["plates"]) {
                    field(pl, "thickness", ExprDim::Length);
                    field(pl, "inset", ExprDim::Length);
                    if (pl.is_object() && pl.contains("legs") && pl["legs"].is_array())
                        for (auto& l : pl["legs"])
                            if (l.is_string()) {
                                std::string t = l;
                                if constexpr (writable) {
                                    fn(t, ExprDim::Length, true);
                                    l = t;
                                } else {
                                    fn(std::as_const(t), ExprDim::Length, true);
                                }
                            }
                    field(pl, "chamfer", ExprDim::Length);
                }
        }
    }
}
}

void forEachExpression(Feature& f, const std::function<void(std::string& text, ExprDim dim, bool driving)>& fn) {
    walkFeatureExpressions(f, fn);
}

void forEachExpression(const Feature& f, const std::function<void(const std::string& text, ExprDim dim, bool driving)>& fn) {
    walkFeatureExpressions(f, fn);
}

namespace {
template <class D, class Fn>
void walkDocumentExpressions(D& d, Fn&& fn) {
    constexpr bool writable = !std::is_const_v<D>;
    using J = std::conditional_t<writable, Json, const Json>;
    std::set<std::string> strings;
    for (auto& v : d.variables()) {
        if (v.type == "string" || v.textValues) {
            strings.insert(v.id);
            continue;
        }
        fn(v.expr, ExprDim::Free);
        for (auto& x : v.values) fn(x, ExprDim::Free);
    }
    for (auto& t : d.variantTables())
        for (auto& r : t.variants)
            for (size_t i = 0; i < r.values.size() && i < t.columns.size(); ++i)
                if (!strings.count(t.columns[i])) fn(r.values[i], ExprDim::Free);
    auto jsonField = [&](J& obj, const char* key, ExprDim dim) {
        if (!obj.is_object() || !obj.contains(key) || !obj[key].is_string()) return;
        std::string t = obj[key];
        if constexpr (writable) {
            fn(t, dim);
            obj[key] = t;
        } else {
            fn(std::as_const(t), dim);
        }
    };
    for (auto& el : d.elements()) {
        for (auto& f : el.features()) {
            if constexpr (writable) {
                auto copy = std::make_shared<Feature>(*f);
                bool changed = false;
                forEachExpression(*copy, [&](std::string& t, ExprDim dim, bool) {
                    const std::string before = t;
                    fn(t, dim);
                    if (t != before) changed = true;
                });
                if (changed) f = copy;
            } else {
                walkFeatureExpressions(*f, [&](const std::string& t, ExprDim dim, bool) { fn(t, dim); });
            }
        }
        for (auto& sec : el.sections()) fn(sec.offset, ExprDim::Length);
        for (auto& m : el.mates())
            if (m.value()) fn(*m.value(), m.type() == "distance" || m.type() == "screw" ? ExprDim::Length : m.type() == "angle" ? ExprDim::Angle : ExprDim::Number);
        for (auto& w : el.welds()) {
            jsonField(w, "leg", ExprDim::Length);
            if (w.contains("intermittent"))
                jsonField(w["intermittent"], "length", ExprDim::Length), jsonField(w["intermittent"], "pitch", ExprDim::Length);
            if (w.contains("reverse")) jsonField(w["reverse"], "leg", ExprDim::Length);
            jsonField(w, "diameter", ExprDim::Length);
            if (w.contains("spacing")) jsonField(w["spacing"], "pitch", ExprDim::Length);
        }
        for (auto& in : el.instances())
            for (auto& o : in.overrides()) fn(o.expr, ExprDim::Free);
        if (el.context() && el.context()->frozen())
            for (auto& fi : *el.context()->frozen())
                for (auto& o : fi.overrides) fn(o.expr, ExprDim::Free);
        for (auto& p : el.patterns()) {
            if (p.def().contains("directions") && p.def()["directions"].is_array())
                for (auto& dir : p.def()["directions"]) jsonField(dir, "count", ExprDim::Number), jsonField(dir, "spacing", ExprDim::Length);
            jsonField(p.def(), "count", ExprDim::Number);
            jsonField(p.def(), "angle", ExprDim::Angle);
        }
    }
}
}

void visitExpressions(Document& d, const std::function<void(std::string& text, ExprDim dim)>& fn) { walkDocumentExpressions(d, fn); }

void visitExpressions(const Document& d, const std::function<void(const std::string& text, ExprDim dim)>& fn) {
    walkDocumentExpressions(d, fn);
}

bool Element::isSheetPart() const {
    if (kind() != "part") return false;
    if (sheetMetal()) return *sheetMetal();
    for (const auto& f : features())
        if (f->type() == FeatureType::SheetMetal) return true;
    return false;
}

bool isToolFeature(FeatureType t) {
    using T = FeatureType;
    return t == T::Extrude || t == T::Revolve || t == T::Sweep || t == T::Loft || t == T::Hole || t == T::Gear || t == T::Rib ||
           t == T::Pattern || t == T::Mirror || t == T::SheetCut || t == T::SheetFlange ||
           t == T::Import;
}

bool isPatternSource(FeatureType t) { return isToolFeature(t) || t == FeatureType::Fillet || t == FeatureType::Chamfer; }

std::vector<ExprField> expressionFields(const Feature& feature) {
    std::vector<ExprField> out;
    forEachExpression(feature, [&](const std::string& text, ExprDim dim, bool driving) { out.push_back({text, dim, driving}); });
    return out;
}

void featureIdsInName(const std::string& name, std::set<std::string, IdLess>& out) {
    identifierWords(name, [&](const std::string& w, size_t i) {
        const size_t j = i + w.size();
        if (w.size() > 1 && w[0] == 'f' && j < name.size() && name[j] == '.' &&
            std::all_of(w.begin() + 1, w.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
            out.insert(w);
    });
    if (name.rfind("faces(", 0) == 0 && name.size() > 8 && name.back() == ')') {
        const std::string id = name.substr(6, name.size() - 7);
        if (id.size() > 1 && id[0] == 'f' && std::all_of(id.begin() + 1, id.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
            out.insert(id);
    }
}

bool isHelicalSweep(const Feature& f) {
    if (f.type() != FeatureType::Sweep || !f.pattern()) return false;
    const Json& def = f.pattern()->def();
    const auto p = def.find("path");
    return p != def.end() && p->is_object() && p->contains("helix") && (*p)["helix"] == true;
}

std::set<std::string, IdLess> featureDependencies(const Feature& f) {
    std::set<std::string, IdLess> out;
    auto add = [&](const std::string& id) {
        if (!id.empty()) out.insert(id);
    };
    if (const auto* x = f.extrude()) {
        add(x->sketch());
        Json refs = x->upTo();
        for (const auto& r : x->end2UpTo()) refs.push_back(r);
        if (x->startFrom().is_object()) refs.push_back(x->startFrom());
        for (const auto& r : refs)
            if (r.is_object())
                for (auto it = r.begin(); it != r.end(); ++it)
                    if (!it.value().is_string()) continue;
                    else if (it.key() == "feature" || it.key() == "csys") add(it.value().get<std::string>());
                    else if (it.key() != "datum") featureIdsInName(it.value().get<std::string>(), out);
        std::vector<FeatureRefInDef> pointRefs;
        for (const auto& r : refs) targetRefFeatureRefs(r, "", pointRefs);
        for (const auto& r : pointRefs)
            if (r.expected == "sketch" || r.expected == "paramCurve") add(r.id);
    }
    if (const auto* r = f.revolve()) {
        add(r->sketch()), add(r->axisFeature());
        std::vector<FeatureRefInDef> refs;
        axisRefFeatureRefs(r->axisRef(), "/axis", refs);
        csysFeatureRefs(r->axisRef(), "/axis", refs);
        for (const auto& x : refs) add(x.id);
        for (const char* key : {"edge", "face"})
            if (r->axisRef().is_object() && r->axisRef().contains(key) && r->axisRef()[key].is_string())
                featureIdsInName(r->axisRef()[key].get<std::string>(), out);
    }
    if (const auto* e = f.edgeFeature())
        for (const auto* list : {&e->edges(), &e->faces(), &e->excludeEdges(), &e->side1(), &e->side2(), &e->middle()})
            for (const auto& n : *list) featureIdsInName(n, out);
    const Json* jsonDef = nullptr;
    if (const auto* p = f.pattern()) {
        for (const auto& r : patternFeatureRefs(p->def())) add(r.id);
        jsonDef = &p->def();
    }
    if (const auto* g = f.refGeom()) {
        for (const auto& r : refGeomFeatureRefs(g->def())) add(r.id);
        jsonDef = &g->def();
    }
    if (jsonDef) {
        forEachString(*jsonDef, {}, [&](const std::string& v, const std::string& key) {
            if (key == "face" || key == "edge" || key == "vertex" || key == "faces" || key == "edges") featureIdsInName(v, out);
        });
    }
    if (f.type() == FeatureType::Freeform && f.pattern()) {
        const Json& d = f.pattern()->def();
        auto refs = [&](auto&& self, const Json& r) -> void {
            if (!r.is_object()) return;
            for (auto it = r.begin(); it != r.end(); ++it) {
                if ((it.key() == "feature" || it.key() == "csys" || it.key() == "sketch") && it.value().is_string()) add(it.value().get<std::string>());
                else if (it.value().is_object()) self(self, it.value());
            }
        };
        if (d.contains("bindings") && d["bindings"].is_array())
            for (const auto& b : d["bindings"])
                if (b.is_object() && b.contains("target")) refs(refs, b["target"]);
        if (d.contains("symmetry") && d["symmetry"].is_array())
            for (const auto& m : d["symmetry"])
                if (m.is_object() && m.contains("plane")) refs(refs, m["plane"]);
    }
    if (f.type() == FeatureType::Frame && f.pattern())
        for (const auto& r : frameFeatureRefs(f.pattern()->def())) add(r.id);
    if (const auto* s = f.sketchData()) {
        add(s->plane.feature);
        add(s->plane.csys);
        featureIdsInName(s->plane.face, out);
        for (const auto& e : s->entities) {
            featureIdsInName(e.source, out);
            add(sketch::refAxisFeature(e.source));
            add(sketch::refPointFeature(e.source));
            add(sketch::sketchCurveRef(e.source).first);
            if (e.formula) add(e.formula->curve);
            if (e.source.rfind("pierce:f", 0) == 0 && e.source.size() > 8 &&
                std::all_of(e.source.begin() + 8, e.source.end(), [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)); }))
                out.insert(e.source.substr(7));
        }
    }
    out.erase(f.id());
    return out;
}

Json canonicalMaterial(const Json& m) {
    Json out = Json::object();
    for (const char* k : {"id", "name", "density", "youngModulus", "poisson", "yieldStrength", "tensileStrength", "shearModulus", "color", "hatch"})
        if (m.contains(k)) out[k] = m[k];
    if (m.contains("appearance")) out["appearance"] = canonicalAppearance(m["appearance"]);
    if (m.contains("shrinkage") && m["shrinkage"].is_object()) {
        Json sh = Json::object();
        for (const char* k : {"min", "max", "source"})
            if (m["shrinkage"].contains(k)) sh[k] = m["shrinkage"][k];
        out["shrinkage"] = sh;
    }
    return out;
}

Json canonicalAppearance(const Json& a) {
    auto r = appearance::fromJson(a);
    return r ? appearance::toJson(*r) : a;
}

void forEachAppearance(const Document& d, const std::function<void(const Json&, const std::string&)>& fn) {
    for (size_t ei = 0; ei < d.elements().size(); ++ei) {
        const Element& e = d.elements()[ei];
        const std::string ep = "/elements/" + std::to_string(ei);
        if (e.appearance()) fn(*e.appearance(), ep + "/appearance");
        for (size_t k = 0; k < e.bodyAppearances().size(); ++k)
            fn(e.bodyAppearances()[k].second, ep + "/bodyAppearances/" + std::to_string(k) + "/appearance");
        for (size_t k = 0; k < e.faceAppearances().size(); ++k)
            fn(e.faceAppearances()[k].second, ep + "/faceAppearances/" + std::to_string(k) + "/appearance");
        if (e.material() && e.material()->contains("appearance")) fn((*e.material())["appearance"], ep + "/material/appearance");
        for (size_t k = 0; k < e.instances().size(); ++k)
            if (e.instances()[k].appearance()) fn(*e.instances()[k].appearance(), ep + "/instances/" + std::to_string(k) + "/appearance");
        for (size_t k = 0; k < e.instanceAppearances().size(); ++k)
            fn(e.instanceAppearances()[k].second, ep + "/instanceAppearances/" + std::to_string(k) + "/appearance");
    }
}

std::vector<std::string> referencedImages(const Document& d) {
    std::set<std::string> ids;
    forEachAppearance(d, [&](const Json& a, const std::string&) {
        for (const char* k : {"baseTexture", "normalMap", "roughnessMap"})
            if (a.contains(k) && a[k].is_object() && a[k].contains("image") && a[k]["image"].is_string()) {
                const std::string id = a[k]["image"].get<std::string>();
                if (id.rfind("lib:", 0) != 0) ids.insert(id);
            }
    });
    return {ids.begin(), ids.end()};
}

Json canonicalWeld(const Json& w) {
    static const char* const order[] = {"id", "name", "standard", "type", "process", "leg", "edges", "faces", "points", "diameter", "spacing", "group", "side",
                                        "allAround", "openLine", "field", "intermittent", "removeReinforcement", "smooth", "roughness", "reverse", "facePoints"};
    Json out = Json::object();
    for (const char* k : order)
        if (w.contains(k)) out[k] = w[k];
    if (out.contains("intermittent") && out["intermittent"].is_object()) {
        const Json in = out["intermittent"];
        Json io = Json::object();
        for (const char* k : {"length", "pitch", "pattern"})
            if (in.contains(k)) io[k] = in[k];
        for (auto it = in.begin(); it != in.end(); ++it)
            if (!io.contains(it.key())) io[it.key()] = it.value();
        out["intermittent"] = io;
    }
    if (out.contains("spacing") && out["spacing"].is_object()) {
        const Json in = out["spacing"];
        Json so = Json::object();
        for (const char* k : {"pitch", "pattern"})
            if (in.contains(k)) so[k] = in[k];
        for (auto it = in.begin(); it != in.end(); ++it)
            if (!so.contains(it.key())) so[it.key()] = it.value();
        out["spacing"] = so;
    }
    if (out.contains("roughness") && out["roughness"].is_object()) {
        const Json in = out["roughness"];
        Json ro = Json::object();
        for (const char* k : {"parameter", "value"})
            if (in.contains(k)) ro[k] = in[k];
        for (auto it = in.begin(); it != in.end(); ++it)
            if (!ro.contains(it.key())) ro[it.key()] = it.value();
        out["roughness"] = ro;
    }
    if (out.contains("reverse") && out["reverse"].is_object()) {
        const Json in = out["reverse"];
        Json ro = Json::object();
        for (const char* k : {"leg", "removeReinforcement", "smooth"})
            if (in.contains(k)) ro[k] = in[k];
        for (auto it = in.begin(); it != in.end(); ++it)
            if (!ro.contains(it.key())) ro[it.key()] = it.value();
        out["reverse"] = ro;
    }
    if (out.contains("facePoints") && out["facePoints"].is_array()) {
        Json list = Json::array();
        for (const auto& p : out["facePoints"]) {
            if (!p.is_object()) {
                list.push_back(p);
                continue;
            }
            Json po = Json::object();
            for (const char* k : {"face", "at", "sketchPoint"})
                if (p.contains(k)) po[k] = p[k];
            if (po.contains("sketchPoint") && po["sketchPoint"].is_object()) {
                const Json in = po["sketchPoint"];
                Json so = Json::object();
                for (const char* k : {"sketch", "entity"})
                    if (in.contains(k)) so[k] = in[k];
                for (auto it = in.begin(); it != in.end(); ++it)
                    if (!so.contains(it.key())) so[it.key()] = it.value();
                po["sketchPoint"] = so;
            }
            for (auto it = p.begin(); it != p.end(); ++it)
                if (!po.contains(it.key())) po[it.key()] = it.value();
            list.push_back(po);
        }
        out["facePoints"] = list;
    }
    for (auto it = w.begin(); it != w.end(); ++it)
        if (!out.contains(it.key())) out[it.key()] = it.value();
    return out;
}

Json canonicalRestRoughness(const Json& r) {
    Json out = Json::object();
    for (const char* k : {"sign", "parameter", "value", "basis", "method", "lay"})
        if (r.contains(k)) out[k] = r[k];
    return out;
}

std::string restRoughnessViolation(const Json& r) {
    if (!r.is_object()) return "restRoughness";
    if (r.contains("parameter") != r.contains("value")) return r.contains("parameter") ? "value" : "parameter";
    if (r.contains("basis") && (!r.contains("parameter") || !r["basis"].is_number() || !(r["basis"].get<double>() > 0))) return "basis";
    if (r.contains("method") && (!r["method"].is_string() || r["method"].get<std::string>().empty())) return "method";
    if (r.contains("lay")) {
        static const char* const lays[] = {"parallel", "perpendicular", "crossed", "multi", "circular", "radial", "particulate"};
        if (!r["lay"].is_string() || std::none_of(std::begin(lays), std::end(lays), [&](const char* l) { return r["lay"].get<std::string>() == l; }))
            return "lay";
    }
    return {};
}

Json canonicalGeneralTolerances(const Json& g) {
    Json out = Json::object();
    for (const char* k : {"linear", "geometric"})
        if (g.contains(k)) out[k] = g[k];
    return out;
}

std::string generalTolerancesViolation(const Json& g) {
    if (!g.is_object() || g.empty()) return "generalTolerances";
    static const char* const linear[] = {"f", "m", "c", "v"};
    static const char* const geometric[] = {"H", "K", "L"};
    auto in = [](const Json& v, auto& set) {
        return v.is_string() && std::any_of(std::begin(set), std::end(set), [&](const char* x) { return v.get<std::string>() == x; });
    };
    for (auto it = g.begin(); it != g.end(); ++it) {
        if (it.key() == "linear" ? !in(it.value(), linear) : it.key() == "geometric" ? !in(it.value(), geometric) : true) return it.key();
    }
    return {};
}

int Element::indexOf(const std::string& featureId) const {
    for (size_t i = 0; i < features().size(); ++i)
        if (features()[i]->id() == featureId) return static_cast<int>(i);
    return -1;
}

FeaturePtr Element::find(const std::string& featureId) const {
    const int i = indexOf(featureId);
    return i < 0 ? nullptr : features()[static_cast<size_t>(i)];
}

using namespace fields;

Document createNew(const std::string& lengthUnit, const std::string& angleUnit) {
    Document d;
    d.lengthUnit() = lengthUnit;
    d.angleUnit() = angleUnit;
    Element e;
    e.id() = allocate(d, IdKind::Element);
    e.name() = defaultElementName(d);
    d.elements().push_back(std::move(e));
    return d;
}

namespace {

void attachUnknownFields(Document& d, UnknownFields&& uf) {
    d.unknownFields() = std::move(uf.own);
    for (auto& [id, sub] : uf.libraryDocuments) {
        if (sub.empty()) continue;
        for (auto& lp : d.libraryParts())
            if (lp.id == id && lp.document) {
                Document copy = *lp.document;
                attachUnknownFields(copy, std::move(sub));
                lp.document = std::make_shared<const Document>(std::move(copy));
                break;
            }
    }
}

void restoreDocumentFields(Json& j, const Document& d) {
    restoreUnknownFields(j, d.unknownFields());
    if (!j.contains("libraryParts")) return;
    Json& ls = j["libraryParts"];
    for (size_t i = 0; i < d.libraryParts().size() && i < ls.size(); ++i)
        if (d.libraryParts()[i].document && ls[i].contains("document"))
            restoreDocumentFields(ls[i]["document"], *d.libraryParts()[i].document);
}

Json documentFileJson(const Document& d) {
    Json j = documentToJson(d);
    restoreDocumentFields(j, d);
    return j;
}

void dropOldRevision(Json& j, int depth = 0) {
    if (!j.is_object() || depth > 8) return;
    j.erase("schemaRevision");
    if (j.contains("libraryParts") && j["libraryParts"].is_array())
        for (auto& lp : j["libraryParts"])
            if (lp.is_object() && lp.contains("document")) dropOldRevision(lp["document"], depth + 1);
}

Result<Document> readValidated(const Json& j, UnknownFields&& uf) {
    if (auto s = Schema::document().validate(j); !s) return s.error();
    if (auto s = checkInstanceRefs(j); !s) return s.error();
    Document d = documentFrom(j);
    if (auto s = semanticValidate(d); !s) return s.error();
    normalizeElementGroups(d);
    attachUnknownFields(d, std::move(uf));
    return d;
}

}

Result<Document> replaceElementJson(const Document& base, size_t index, const Json& element, const std::string& collection,
                                    size_t record) {
    if (!base.unknownFields().empty() || index >= base.elements().size()) {
        Json dj = documentToJsonValue(base);
        if (index < dj["elements"].size()) dj["elements"][index] = element;
        return documentFromJson(dj);
    }
    const std::string at = "/elements/" + std::to_string(index);
    if (auto s = validateElement(Schema::document(), element, at, collection, record); !s) return s.error();
    if (auto s = checkElementInstanceRefs(element, index); !s) return s.error();
    Document d = base;
    d.elements()[index] = elementFrom(element);
    if (auto s = semanticValidateElement(d, index); !s) return s.error();
    normalizeElementGroups(d);
    return d;
}

Result<Document> parse(const std::string& text, const ParseOptions& options) {
    auto parsed = parseJsonStrict(text);
    if (!parsed) return parsed.error();
    return readDocumentJson(std::move(*parsed), options);
}

void migrateModelTexts(Json& j) {
    auto fixDocument = [](Json& doc) {
        if (!doc.is_object() || !doc.contains("elements") || !doc["elements"].is_array()) return;
        for (auto& el : doc["elements"]) {
            if (!el.is_object() || !el.contains("sheets") || !el["sheets"].is_array()) continue;
            for (auto& sh : el["sheets"]) {
                if (!sh.is_object() || !sh.contains("dimensions") || !sh["dimensions"].is_array()) continue;
                std::map<std::string, std::string> parent;
                std::set<std::string> linked;
                if (sh.contains("views") && sh["views"].is_array())
                    for (const auto& v : sh["views"]) {
                        if (!v.is_object() || !v.contains("id") || !v["id"].is_string()) continue;
                        const std::string id = v["id"].get<std::string>();
                        if (v.contains("parent") && v["parent"].is_string()) parent[id] = v["parent"].get<std::string>();
                        if (v.contains("ref") && v["ref"].is_object() && v["ref"].contains("file")) linked.insert(id);
                    }
                auto isLinked = [&](std::string id) {
                    for (int guard = 0; guard < 256; ++guard) {
                        if (linked.count(id)) return true;
                        const auto it = parent.find(id);
                        if (it == parent.end()) return false;
                        id = it->second;
                    }
                    return false;
                };
                for (auto& dj : sh["dimensions"]) {
                    if (!dj.is_object()) continue;
                    if (!dj.contains("reference") && dj.contains("prefix") && dj["prefix"].is_string() && dj.contains("suffix") &&
                        dj["suffix"].is_string()) {
                        std::string pre = dj["prefix"].get<std::string>(), suf = dj["suffix"].get<std::string>();
                        if (!pre.empty() && pre.front() == '(' && !suf.empty() && suf.back() == ')') {
                            pre.erase(0, 1);
                            suf.pop_back();
                            if (pre.empty()) dj.erase("prefix");
                            else dj["prefix"] = pre;
                            if (suf.empty()) dj.erase("suffix");
                            else dj["suffix"] = suf;
                            dj["reference"] = true;
                        }
                    }
                    if (dj.contains("keepText")) {
                        dj.erase("keepText");
                        continue;
                    }
                    ModelTextForm f = ModelTextForm::None;
                    try {
                        f = modelTextForm(dimensionFromJson(dj));
                    } catch (const std::exception&) {
                        continue;
                    }
                    const bool lk = dj.contains("view") && dj["view"].is_string() && isLinked(dj["view"].get<std::string>());
                    if (f == ModelTextForm::Thread) dj.erase("prefix"), dj.erase("text");
                    else if (f == ModelTextForm::Pattern && !lk) dj.erase("prefix");
                    else if (f == ModelTextForm::Chamfer && !lk) dj.erase("suffix");
                }
            }
        }
    };
    fixDocument(j);
    if (j.is_object() && j.contains("libraryParts") && j["libraryParts"].is_array())
        for (auto& lp : j["libraryParts"])
            if (lp.is_object() && lp.contains("document")) fixDocument(lp["document"]);
}

Result<Document> readDocumentJson(Json j, const ParseOptions& options) {
    if (!j.is_object() || !j.contains("format") || j["format"] != "construe-document") return Error("DOC_FORMAT");
    const int minVersion = options.allowTestVersion0 ? 0 : 1;
    if (!j.contains("schemaVersion") || !j["schemaVersion"].is_number()) {
        Error e("DOC_SCHEMA");
        e.at("/schemaVersion").with("detail", std::string("schemaVersion missing or not a number"));
        return e;
    }
    const double ver = j["schemaVersion"].get<double>();
    if (!std::isfinite(ver) || std::floor(ver) != ver || ver < minVersion) {
        Error e("DOC_SCHEMA");
        e.at("/schemaVersion").with("detail", std::string("unsupported schemaVersion"));
        return e;
    }
    if (ver > CURRENT_SCHEMA_VERSION) {
        Error e("DOC_NEWER_VERSION");
        e.with("actual", ver).with("expected", static_cast<double>(CURRENT_SCHEMA_VERSION));
        return e;
    }
    if (j.contains("schemaRevision")) {
        const Json& r = j["schemaRevision"];
        const double rv = r.is_number() ? r.get<double>() : -1;
        if (!std::isfinite(rv) || std::floor(rv) != rv || rv < 0) {
            Error e("DOC_SCHEMA");
            e.at("/schemaRevision").with("detail", std::string("schemaRevision not an integer >= 0"));
            return e;
        }
    }
    if (ver < CURRENT_SCHEMA_VERSION) dropOldRevision(j);
    migrateToCurrent(j);
    migrateLegacyFeatures(j);
    migrateSheetSettings(j);
    migrateDuplicateOwnedCuts(j);
    migrateTwoSidedExtrudeSides(j);
    migrateModelTexts(j);
    UnknownFields uf = extractUnknownFields(j);
    normalizeFeatureIntegers(Schema::document(), j);
    return readValidated(j, std::move(uf));
}

std::string serialize(const Document& doc) { return Schema::document().writeCanonical(documentFileJson(doc)); }

std::string serializeFeature(const Feature& feature) {
    Json j = featureToJson(feature);
    j.erase("suppressedBy");
    return Schema::document().writeCompact(j, "feature");
}

Status checkTolerances(const Json& tolerances, const std::string& base) {
    if (!tolerances.is_object())
        return docError("DOC_SCHEMA", base + "/tolerances").with("name", std::string("tolerances")).with("detail", std::string("expected object"));
    return tolerancesValid(tolerances, base, false);
}

Status validate(const Document& doc) {
    if (auto s = Schema::document().validate(documentToJson(doc)); !s) return s;
    return semanticValidate(doc);
}

Json documentToJsonValue(const Document& doc) { return documentFileJson(doc); }
Json elementToJsonValue(const Element& element) { return elementToJson(element); }
Element elementFromJsonValue(const Json& j) { return elementFrom(j); }
Json featureToJsonValue(const Feature& feature) { return featureToJson(feature); }
const Json* featureTolerance(const Feature& feature, const std::string& param) {
    if (!feature.tolerances() || !feature.tolerances()->is_object() || !feature.tolerances()->contains(param)) return nullptr;
    return &(*feature.tolerances())[param];
}
Json sectionToJsonValue(const Section& section) { return sectionToJson(section); }
Json sheetToJsonValue(const Sheet& sheet) { return sheetToJson(sheet); }
Sheet sheetFromJsonValue(const Json& j) { return sheetFromJson(j); }
Json viewToJsonValue(const DrawingView& view) { return viewToJson(view); }
DrawingView viewFromJsonValue(const Json& j) { return viewFromJson(j); }
Json dimensionToJsonValue(const SheetDimension& a) { return dimensionToJson(a); }
ModelTextForm modelTextForm(const SheetDimension& a) { return modelTextFormOf(a); }
Json sheetTextToJsonValue(const SheetText& t) { return sheetTextToJson(t); }
Json sheetConstructionToJsonValue(const SheetConstruction& c) { return constructionToJson(c); }
Json sheetTableToJsonValue(const SheetTable& t) { return sheetTableToJson(t); }
Json sheetMarkToJsonValue(const SheetMark& m) { return sheetMarkToJson(m); }
SheetDimension dimensionFromJsonValue(const Json& j) { return dimensionFromJson(j); }
Json mateToJsonValue(const Mate& mate) { return mateToJson(mate); }
Json instancePatternToJsonValue(const InstancePattern& p) { return instancePatternToJson(p); }
InstancePattern instancePatternFromJsonValue(const Json& j) { return instancePatternFromJson(j); }
Json motionStudyToJsonValue(const MotionStudy& s) { return motionStudyToJson(s); }
MotionStudy motionStudyFromJsonValue(const Json& j) { return motionStudyFromJson(j); }
Mate mateFromJsonValue(const Json& j) { return mateFromJson(j); }
Section sectionFromJsonValue(const Json& j) { return sectionFromJson(j); }
Json entityToJsonValue(const sketch::Entity& e) { return entityToJson(e); }
Json constraintToJsonValue(const sketch::Constraint& c) { return constraintToJson(c); }
Json groupToJsonValue(const sketch::Group& g) { return groupToJson(g); }

Result<Document> documentFromJson(const Json& j) {
    if (anyKeepsUnknownFields(j)) {
        Json t = j;
        UnknownFields uf = extractUnknownFields(t);
        return readValidated(t, std::move(uf));
    }
    return readValidated(j, {});
}

std::string allocate(Document& doc, IdKind kind) {
    auto take = [](int64_t& c) {
        assert(c < MAX_ID_COUNTER && "ID counter exhausted (doc.md §2.2)");
        return c++;
    };
    switch (kind) {
        case IdKind::Element: return "el" + std::to_string(take(doc.counters().element));
        case IdKind::Feature: return "f" + std::to_string(take(doc.counters().feature));
        case IdKind::Entity: return "e" + std::to_string(take(doc.counters().entity));
        case IdKind::Constraint: return "c" + std::to_string(take(doc.counters().constraint));
        case IdKind::Variable: return "v" + std::to_string(take(doc.counters().variable));
        case IdKind::Instance: return "i" + std::to_string(take(doc.counters().instance));
        case IdKind::Mate: return "m" + std::to_string(take(doc.counters().mate));
        case IdKind::Sheet: return "sh" + std::to_string(take(doc.counters().sheet));
        case IdKind::View: return "dv" + std::to_string(take(doc.counters().view));
        case IdKind::Annotation: return "a" + std::to_string(take(doc.counters().annotation));
        case IdKind::Dimension: return "dim" + std::to_string(take(doc.counters().dimension));
        case IdKind::Group: return "g" + std::to_string(take(doc.counters().group));
        case IdKind::Table: return "t" + std::to_string(take(doc.counters().table));
        case IdKind::Weld: return "w" + std::to_string(take(doc.counters().weld));
        case IdKind::Text: return "tx" + std::to_string(take(doc.counters().text));
        case IdKind::Pattern: return "ip" + std::to_string(take(doc.counters().pattern));
        case IdKind::Mark: return "mk" + std::to_string(take(doc.counters().mark));
        case IdKind::ElementGroup: return "eg" + std::to_string(take(doc.counters().elementGroup));
        case IdKind::Construction: return "cs" + std::to_string(take(doc.counters().construction));
        case IdKind::SheetTable: return "tb" + std::to_string(take(doc.counters().sheetTable));
        case IdKind::Study: return "st" + std::to_string(take(doc.counters().study));
        case IdKind::Motion: return "ms" + std::to_string(take(doc.counters().motion));
    }
    return {};
}

namespace {
std::map<std::string, std::string>& clientNameBases() {
    static std::map<std::string, std::string> table;
    return table;
}
std::shared_mutex& clientNameBasesMutex() {
    static std::shared_mutex m;
    return m;
}
}

const std::map<std::string, std::string>& builtinNameBases() {
    static const std::map<std::string, std::string> table = {
        {"element.part", "Деталь"}, {"element.assembly", "Сборка"}, {"element.body", "Тело"},
        {"element.drawing", "Чертёж"}, {"element.specification", "Спецификация"}, {"element.machining", "Обработка"},
        {"feature.sketch", "Эскиз"}, {"feature.sketch3d", "3D-эскиз"}, {"feature.extrude", "Выдавливание"}, {"feature.cut", "Вырез"},
        {"feature.revolve", "Вращение"}, {"feature.fillet", "Скругление"}, {"feature.chamfer", "Фаска"},
        {"feature.plane", "Плоскость"}, {"feature.axis", "Ось"}, {"feature.csys", "СК"}, {"feature.point", "Точка"}, {"feature.paramCurve", "Кривая"}, {"feature.paramSurface", "Поверхность"}, {"feature.solidFromSurface", "Тело из поверхности"}, {"feature.thicken", "Утолщение"}, {"feature.surfaceTrim", "Обрезка"}, {"feature.pattern", "Массив"},
        {"feature.mirror", "Зеркало"}, {"feature.shell", "Оболочка"}, {"feature.draft", "Уклон"},
        {"feature.sweep", "Протягивание"}, {"feature.loft", "Лофт"}, {"feature.hole", "Отверстие"},
        {"feature.thread", "Резьба"}, {"feature.import", "Импорт"}, {"feature.surfaceCopy", "Копия поверхности"}, {"feature.sheetMetal", "Лист"},
        {"feature.sheetWall", "Стенка"}, {"feature.sheetFlange", "Отгиб"}, {"feature.sheetBend", "Гиб"},
        {"feature.sheetHem", "Подгиб"}, {"feature.filletAuto", "Автоскругление"}, {"feature.sheetJog", "Подсечка"}, {"feature.sheetLoft", "Лист по сечениям"}, {"feature.sheetCorner", "Угол"}, {"feature.sheetForm", "Формовка"},
        {"feature.sheetCut", "Вырез"}, {"feature.gear", "Венец"}, {"feature.sprocket", "Звёздочка"}, {"feature.pulleyGroove", "Канавки"},
        {"feature.drive", "Передача"},
        {"feature.partingLine", "Линия разъёма"}, {"feature.mold", "Пресс-форма"}, {"feature.moldSide", "Боковой знак"},
        {"feature.moldInsert", "Вставка"}, {"feature.moldFeed", "Литниковая система"}, {"feature.moldPocket", "Карман"},
        {"feature.moldCooling", "Охлаждение"}, {"feature.derive", "Производная"},
        {"feature.revolveCut", "Вырез вращением"}, {"feature.sweepCut", "Вырез протягиванием"},
        {"feature.loftCut", "Вырез лофтом"},
        {"feature.solidFromSurfaceCut", "Вырез по поверхности"}, {"feature.thickenCut", "Вырез утолщением"},
        {"feature.connection", "Соединение"}, {"feature.connectionCut", "Вырез соединения"}, {"feature.tabSlot", "Шип-паз"}, {"feature.frame", "Рама"}, {"feature.rib", "Ребро"}, {"feature.freeform", "Форма"}, {"freeform.binding", "Привязка"},
        {"mate.coincident", "Совпадение"}, {"mate.concentric", "Концентричность"}, {"mate.distance", "Расстояние"},
        {"mate.angle", "Угол"}, {"mate.parallel", "Параллельность"}, {"mate.perpendicular", "Перпендикулярность"},
        {"mate.tangent", "Касание"}, {"mate.gear", "Зацепление"}, {"mate.lock", "Заделка"}, {"mate.csys", "Совмещение СК"},
        {"mate.symmetric", "Симметрия"}, {"mate.width", "По центру"}, {"mate.path", "Путь"}, {"mate.screw", "Винт"},
        {"mate.cam", "Кулачок"},
        {"mate.joint.revolute", "Шарнир"}, {"mate.joint.slider", "Ползун"}, {"mate.joint.cylindrical", "Цилиндрическое"},
        {"mate.joint.planar", "Плоское"}, {"mate.joint.ball", "Шаровое"}, {"mate.slot", "Палец в пазу"}, {"mate.universal", "Карданный шарнир"},
        {"section", "Разрез"}, {"sheet", "Лист "}, {"view", "Вид "}, {"table", "Таблица"},
        {"framePlate", "Лист "},
        {"instancePattern", "Массив экземпляров"}, {"weld", "Шов "}, {"elementGroup", "Группа "},
        {"explodedView", "Разнесённый вид"}, {"motionStudy", "Движение"},
        {"reconstruct.history", " (история)"}, {"reconstruct.historyBody", " (история, тело #)"},
        {"reconstruct.body", " - тело #"}, {"reconstruct.sourceBody", " (исходное тело)"},
    };
    return table;
}

void setNameBases(std::map<std::string, std::string> table) {
    std::unique_lock lk(clientNameBasesMutex());
    clientNameBases() = std::move(table);
}

std::string nameBase(const std::string& key) {
    {
        std::shared_lock lk(clientNameBasesMutex());
        const auto& client = clientNameBases();
        if (auto it = client.find(key); it != client.end() && !it->second.empty()) return it->second;
    }
    const auto& builtin = builtinNameBases();
    auto it = builtin.find(key);
    return it == builtin.end() ? std::string() : it->second;
}

std::string nameBaseWithNumber(const std::string& key, int n) {
    std::string out = nameBase(key);
    const std::string mark = "#";
    for (size_t at = out.find(mark); at != std::string::npos; at = out.find(mark, at)) {
        out.replace(at, mark.size(), std::to_string(n));
        at += std::to_string(n).size();
    }
    return out;
}

std::string uniqueName(const std::string& base, const std::function<bool(const std::string&)>& taken, UniqueStyle style) {
    if (!taken(base)) return base;
    for (int n = 2;; ++n) {
        const std::string num = std::to_string(n);
        const std::string c = style == UniqueStyle::Paren ? base + " (" + num + ")" : base + (style == UniqueStyle::Underscore ? "_" : " ") + num;
        if (!taken(c)) return c;
    }
}

std::string uniqueElementName(const Document& d, const std::string& base) {
    return uniqueName(base, [&](const std::string& n) {
        for (const auto& e : d.elements())
            if (e.name() == n) return true;
        return false;
    });
}

std::string firstFreeName(const std::string& base, const std::set<std::string>& taken) {
    for (int n = 1;; ++n) {
        std::string name = base + std::to_string(n);
        if (!taken.count(name)) return name;
    }
}

std::string defaultFeatureName(const Element& element, FeatureType t) { return defaultFeatureName(element, t, {}); }

namespace {
struct OperationCutBase {
    FeatureType type;
    const char* key;
};
constexpr OperationCutBase OPERATION_CUT_BASES[] = {
    {FeatureType::Extrude, "feature.cut"}, {FeatureType::Revolve, "feature.revolveCut"}, {FeatureType::Sweep, "feature.sweepCut"},
    {FeatureType::Loft, "feature.loftCut"}, {FeatureType::SolidFromSurface, "feature.solidFromSurfaceCut"},
    {FeatureType::Thicken, "feature.thickenCut"},
};
}

std::string cutBaseKey(FeatureType t) {
    for (const auto& row : OPERATION_CUT_BASES)
        if (row.type == t) return row.key;
    return {};
}

std::string defaultFeatureBaseKey(FeatureType t, const std::string& operation) {
    for (const auto& row : OPERATION_CUT_BASES) {
        if (row.type == t && (operation == "cut" || operation == "intersect")) return row.key;
    }
    if (t == FeatureType::SheetFlange && operation == "hem") return "feature.sheetHem";
    if (t == FeatureType::Fillet && operation == "auto") return "feature.filletAuto";
    if (t == FeatureType::SheetBend && operation == "jog") return "feature.sheetJog";
    if (t == FeatureType::SheetWall && operation == "loft") return "feature.sheetLoft";
    return std::string("feature.") + featureTypeName(t);
}

std::string definitionNameOperation(const Json& definition) {
    if (!definition.is_object()) return {};
    if (definition.contains("operation") && definition["operation"].is_string()) return definition["operation"].get<std::string>();
    if (definition.contains("hem")) return "hem";
    if (definition.contains("jog")) return "jog";
    if (definition.contains("loft") && definition.value("type", std::string()) == "sheetWall") return "loft";
    if (definition.value("type", std::string()) == "fillet" && definition.value("auto", false)) return "auto";
    return {};
}

std::string defaultFeatureBase(FeatureType t, const std::string& operation) {
    const std::string base = nameBase(defaultFeatureBaseKey(t, operation));
    return base.empty() ? "?" : base;
}

std::string defaultFeatureName(const Element& element, FeatureType t, const std::string& operation, const std::string& exclude) {
    std::set<std::string> taken;
    for (const auto& f : element.features())
        if (exclude.empty() || f->id() != exclude) taken.insert(f->name());
    const std::string base = defaultFeatureBase(t, operation);
    for (int n = 1;; ++n) {
        std::string name = base + std::to_string(n);
        if (!taken.count(name)) return name;
    }
}

int Document::elementIndex(const std::string& id) const {
    for (size_t i = 0; i < elements().size(); ++i)
        if (elements()[i].id() == id) return static_cast<int>(i);
    return -1;
}

const Variable* Document::variable(const std::string& id) const {
    for (const auto& v : variables())
        if (v.id == id) return &v;
    return nullptr;
}

std::string libraryRowIso(const LibraryPart& lp, const std::string& row) {
    if (!lp.document) return {};
    const VariantTable* t = lp.document->variantTable(lp.sizesTable);
    const VariantRow* r = t ? t->row(row) : nullptr;
    if (!r) return {};
    for (size_t c = 0; c < t->columns.size() && c < r->values.size(); ++c) {
        const Variable* v = lp.document->variable(t->columns[c]);
        if (!v || v->name != "iso") continue;
        const std::string& x = r->values[c];
        const size_t a = x.find_first_not_of(" \t"), b = x.find_last_not_of(" \t");
        return a == std::string::npos ? std::string() : x.substr(a, b - a + 1);
    }
    return {};
}

bool libraryStandardFits(const LibraryPart& lp, const std::string& standard, const std::string& row) {
    if (standard.empty()) return true;
    const std::string& rule = lp.ruleFor(standard);
    if (&rule == &lp.designation || rule.find("{iso}") == std::string::npos) return true;
    return !libraryRowIso(lp, row).empty();
}

std::string libraryInstanceRow(const LibraryPart& lp, const Instance& in) {
    for (const auto& r : in.variantRows())
        if (r.table == lp.sizesTable) return r.row;
    const VariantTable* t = lp.document ? lp.document->variantTable(lp.sizesTable) : nullptr;
    return t ? t->active : std::string();
}

const std::string& libraryInstanceRule(const LibraryPart& lp, const Instance& in) {
    return libraryStandardFits(lp, in.libraryStandard(), libraryInstanceRow(lp, in)) ? lp.ruleFor(in.libraryStandard()) : lp.designation;
}

std::string expandLibraryTitle(const std::string& rule, const std::string& title) {
    const std::string ph = std::string("{title}");
    std::string out;
    for (size_t i = 0; i < rule.size();) {
        if (rule.compare(i, 2, "{{") == 0 || rule.compare(i, 2, "}}") == 0) {
            out += rule.substr(i, 2);
            i += 2;
        } else if (rule.compare(i, ph.size(), ph) == 0) {
            for (char ch : title) out += ch == '{' ? std::string("{{") : ch == '}' ? std::string("}}") : std::string(1, ch);
            i += ph.size();
        } else {
            out += rule[i++];
        }
    }
    return out;
}

bool isLibraryRef(const std::string& refFile) { return refFile.rfind(LIBRARY_REF_PREFIX, 0) == 0; }
std::string libraryRef(const std::string& libraryPartId) { return LIBRARY_REF_PREFIX + libraryPartId; }
std::string libraryRefId(const std::string& refOrKey) {
    if (!isLibraryRef(refOrKey)) return {};
    const size_t from = std::char_traits<char>::length(LIBRARY_REF_PREFIX);
    const size_t sep = refOrKey.find(LIBRARY_KEY_OWNER_SEPARATOR, from);
    return refOrKey.substr(from, sep == std::string::npos ? std::string::npos : sep - from);
}

const ElementGroup* Document::elementGroup(const std::string& id) const {
    for (const auto& g : elementGroups())
        if (g.id == id) return &g;
    return nullptr;
}

void normalizeElementGroups(Document& doc) {
    for (auto& e : doc.elements())
        if (!e.group().empty() && !doc.elementGroup(e.group())) e.group().clear();
    std::vector<size_t> order;
    order.reserve(doc.elements().size());
    std::set<std::string> placed;
    for (size_t i = 0; i < doc.elements().size(); ++i) {
        const std::string& g = doc.elements()[i].group();
        if (g.empty()) {
            order.push_back(i);
            continue;
        }
        if (!placed.insert(g).second) continue;
        for (size_t k = i; k < doc.elements().size(); ++k)
            if (doc.elements()[k].group() == g) order.push_back(k);
    }
    std::vector<Element> out;
    out.reserve(order.size());
    for (size_t i : order) out.push_back(std::move(doc.elements()[i]));
    doc.elements() = std::move(out);
    std::erase_if(doc.elementGroups(), [&](const ElementGroup& g) { return placed.count(g.id) == 0; });
}

bool isFolderObject(const Element& e, const std::string& id) {
    if (e.indexOf(id) >= 0) return true;
    if (!e.isAssembly()) return false;
    for (const auto& in : e.instances())
        if (in.id() == id) return true;
    for (const auto& m : e.mates())
        if (m.id() == id) return true;
    return e.weldIndex(id) >= 0 || e.patternIndex(id) >= 0;
}

const TreeFolder* folderOf(const Element& e, const std::string& id) {
    for (const auto& fo : e.folders())
        if (std::find(fo.members.begin(), fo.members.end(), id) != fo.members.end()) return &fo;
    return nullptr;
}

bool featuresConsecutive(const Element& e, const std::vector<std::string>& ids) {
    std::vector<int> at;
    for (const auto& id : ids) {
        const int i = e.indexOf(id);
        if (i < 0) return false;
        at.push_back(i);
    }
    std::sort(at.begin(), at.end());
    at.erase(std::unique(at.begin(), at.end()), at.end());
    return at.empty() || at.back() - at.front() + 1 == int(at.size());
}

std::string newFolderId(const Element& e) {
    long long top = 0;
    for (const auto& fo : e.folders())
        if (fo.id.size() > 2 && fo.id.compare(0, 2, "fo") == 0 &&
            fo.id.find_first_not_of("0123456789", 2) == std::string::npos && fo.id.size() < 18)
            top = std::max(top, std::stoll(fo.id.substr(2)));
    return "fo" + std::to_string(top + 1);
}

void normalizeTreeFolders(Document& doc) {
    for (auto& e : doc.elements()) {
        if (e.folders().empty()) continue;
        std::set<std::string> placed;
        for (auto& fo : e.folders())
            std::erase_if(fo.members, [&](const std::string& id) { return !isFolderObject(e, id) || !placed.insert(id).second; });
        if (!e.isAssembly()) {
            std::map<std::string, size_t> owner;
            for (size_t k = 0; k < e.folders().size(); ++k)
                for (const auto& id : e.folders()[k].members) owner[id] = k;
            for (size_t k = 0; k < e.folders().size(); ++k) {
                auto& fo = e.folders()[k];
                if (fo.members.empty()) continue;
                int first = int(e.features().size()), last = -1;
                for (const auto& id : fo.members) {
                    const int i = e.indexOf(id);
                    first = std::min(first, i);
                    last = std::max(last, i);
                }
                std::vector<std::string> run;
                for (int i = first; i <= last; ++i) {
                    const std::string& id = e.features()[size_t(i)]->id();
                    const auto it = owner.find(id);
                    if (it != owner.end() && it->second != k) break;
                    run.push_back(id);
                }
                for (const auto& id : fo.members)
                    if (std::find(run.begin(), run.end(), id) == run.end()) owner.erase(id);
                for (const auto& id : run) owner[id] = k;
                fo.members = std::move(run);
            }
        }
        std::erase_if(e.folders(), [](const TreeFolder& fo) { return fo.members.empty(); });
    }
}

const SolutionCopy* Document::solution(const std::string& id) const {
    for (const auto& s : solutions())
        if (s.id == id) return &s;
    return nullptr;
}

const LibraryPart* Document::libraryPart(const std::string& id) const {
    for (const auto& lp : libraryParts())
        if (lp.id == id) return &lp;
    return nullptr;
}

const VariantTable* Document::variantTable(const std::string& id) const {
    for (const auto& t : variantTables())
        if (t.id == id) return &t;
    return nullptr;
}

const VariantTable* Document::tableOfVariable(const std::string& variableId) const {
    for (const auto& t : variantTables())
        if (std::find(t.columns.begin(), t.columns.end(), variableId) != t.columns.end()) return &t;
    return nullptr;
}

std::string Document::effectiveExpr(const Variable& v, const std::string& rowName) const {
    const VariantTable* t = tableOfVariable(v.id);
    if (!t) return v.expr;
    const VariantRow* r = rowName.empty() ? nullptr : t->row(rowName);
    if (!r) r = t->row(t->active);
    if (!r) return v.expr;
    const size_t k = size_t(std::find(t->columns.begin(), t->columns.end(), v.id) - t->columns.begin());
    return k < r->values.size() ? r->values[k] : v.expr;
}

const VariantRow* VariantTable::row(const std::string& n) const {
    for (const auto& r : variants)
        if (r.name == n) return &r;
    return nullptr;
}

int Document::activeIndex() const {
    const int i = activeElement().empty() ? -1 : elementIndex(activeElement());
    return i < 0 ? 0 : i;
}

std::string defaultElementName(const Document& doc, const std::string& kind) {
    std::set<std::string> taken;
    for (const auto& e : doc.elements()) taken.insert(e.name());
    for (int n = 1;; ++n) {
        std::string name = nameBase("element." + std::string(kind == "assembly" || kind == "body" || kind == "drawing" || kind == "specification" || kind == "machining" ? kind : "part")) +
                           std::to_string(n);
        if (!taken.count(name)) return name;
    }
}

int Element::annotationIndex(const std::string& id) const {
    for (size_t i = 0; i < annotations().size(); ++i)
        if (annotations()[i].value("id", std::string()) == id) return static_cast<int>(i);
    return -1;
}

int Element::weldIndex(const std::string& id) const {
    for (size_t i = 0; i < welds().size(); ++i)
        if (welds()[i].value("id", std::string()) == id) return static_cast<int>(i);
    return -1;
}

int Element::patternIndex(const std::string& id) const {
    for (size_t i = 0; i < patterns().size(); ++i)
        if (patterns()[i].id() == id) return static_cast<int>(i);
    return -1;
}

bool Element::mateSuppressedShown(const Mate& m) const {
    if (m.suppressed()) return true;
    if (!explodedActive()) return false;
    const auto& s = explodedView()->suppressedMates();
    return std::find(s.begin(), s.end(), m.id()) != s.end();
}

bool Element::explodedActive() const {
    return std::any_of(explodedViews().begin(), explodedViews().end(), [](const Exploded& x) { return x.active(); });
}

const Exploded* Element::explodedView() const {
    for (const auto& x : explodedViews())
        if (x.active()) return &x;
    return explodedViews().empty() ? nullptr : &explodedViews().front();
}

Exploded* Element::explodedView() { return const_cast<Exploded*>(std::as_const(*this).explodedView()); }

int Element::explodedViewIndex(const std::string& id) const {
    for (size_t i = 0; i < explodedViews().size(); ++i)
        if (explodedViews()[i].id() == id) return int(i);
    return -1;
}

int Element::sheetIndex(const std::string& sheetId) const {
    for (size_t i = 0; i < sheets().size(); ++i)
        if (sheets()[i].id() == sheetId) return static_cast<int>(i);
    return -1;
}

int Sheet::viewIndex(const std::string& viewId) const {
    for (size_t i = 0; i < views().size(); ++i)
        if (views()[i].id() == viewId) return static_cast<int>(i);
    return -1;
}

int Sheet::dimensionIndex(const std::string& id) const {
    for (size_t i = 0; i < dimensions().size(); ++i)
        if (dimensions()[i].id == id) return static_cast<int>(i);
    return -1;
}

int Sheet::tableIndex(const std::string& id) const {
    for (size_t i = 0; i < tables().size(); ++i)
        if (tables()[i].id() == id) return static_cast<int>(i);
    return -1;
}

int Sheet::constructionIndex(const std::string& id) const {
    for (size_t i = 0; i < constructions().size(); ++i)
        if (constructions()[i].id == id) return static_cast<int>(i);
    return -1;
}

int Sheet::markIndex(const std::string& id) const {
    for (size_t i = 0; i < marks().size(); ++i)
        if (marks()[i].id == id) return static_cast<int>(i);
    return -1;
}

int Sheet::textIndex(const std::string& id) const {
    for (size_t i = 0; i < texts().size(); ++i)
        if (texts()[i].id() == id) return static_cast<int>(i);
    return -1;
}

std::string defaultSheetName(const Element& drawing) {
    std::set<std::string> taken;
    for (const auto& s : drawing.sheets()) taken.insert(s.name());
    return firstFreeName(nameBase("sheet"), taken);
}

std::string defaultTableName(const Document& doc) {
    std::set<std::string> taken;
    for (const auto& t : doc.variantTables()) taken.insert(t.name);
    return firstFreeName(nameBase("table"), taken);
}

std::string defaultViewName(const Element& drawing) {
    std::set<std::string> taken;
    for (const auto& s : drawing.sheets())
        for (const auto& v : s.views()) taken.insert(v.name());
    return firstFreeName(nameBase("view"), taken);
}

std::optional<double> scaleValue(const std::string& text) {
    const auto colon = text.find(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= text.size()) return std::nullopt;
    auto num = [](const std::string& s) -> std::optional<double> {
        if (s.empty()) return std::nullopt;
        int dots = 0;
        for (char ch : s) {
            if (ch == '.') ++dots;
            else if (ch < '0' || ch > '9') return std::nullopt;
        }
        if (dots > 1 || s.front() == '.' || s.back() == '.') return std::nullopt;
        return parseDoublePrefix(s);
    };
    const auto a = num(text.substr(0, colon)), b = num(text.substr(colon + 1));
    if (!a || !b || *a <= 0 || *b <= 0) return std::nullopt;
    return *a / *b;
}

std::vector<std::string> effectiveViewSections(const Element& model, const std::optional<std::vector<std::string>>& sections) {
    std::vector<std::string> out;
    for (const auto& s : model.sections())
        if (sections ? std::find(sections->begin(), sections->end(), s.id) != sections->end() : !s.hidden) out.push_back(s.id);
    return out;
}

std::optional<std::vector<std::string>> viewSectionsList(const Sheet& sheet, const std::string& viewId) {
    std::string id = viewId;
    for (size_t steps = 0; steps <= sheet.views().size(); ++steps) {
        const int vi = sheet.viewIndex(id);
        if (vi < 0) return std::nullopt;
        const DrawingView& v = sheet.views()[size_t(vi)];
        if ((v.kind() == "base" || v.kind() == "projected") && v.sections()) return v.sections();
        if (v.kind() == "base") return std::nullopt;
        id = v.parent();
    }
    return std::nullopt;
}

const DrawingView* chainBaseView(const Sheet& sheet, const std::string& viewId) {
    std::string id = viewId;
    for (size_t steps = 0; steps <= sheet.views().size(); ++steps) {
        const int vi = sheet.viewIndex(id);
        if (vi < 0) return nullptr;
        const DrawingView& v = sheet.views()[size_t(vi)];
        if (v.kind() == "base") return &v;
        id = v.parent();
    }
    return nullptr;
}

int currentSchemaVersion() { return CURRENT_SCHEMA_VERSION; }

int currentSchemaRevision() { return CURRENT_SCHEMA_REVISION; }

}
