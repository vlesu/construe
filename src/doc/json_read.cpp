// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/document.h"
#include "doc/schema_version.h"
#include "doc/json_io.h"

#include <cassert>

#include "base_util/base64.h"
#include "base_util/charconv.h"
#include "base_ids/ids.h"
#include "doc/json_fields.h"
#include "doc/migrations.h"
#include "doc/traverse.h"
#include "doc/schema.h"
#include "sketch/sketch.h"
#include "pmi/pmi.h"
#include "pmi/weld.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <mutex>
#include <shared_mutex>
#include <type_traits>
#include <utility>

namespace construe::doc {

using namespace fields;
using namespace json_io;

namespace json_io {

sketch::EntityType entityTypeFrom(const std::string& s) {
    if (s == "line") return sketch::EntityType::Line;
    if (s == "circle") return sketch::EntityType::Circle;
    if (s == "arc") return sketch::EntityType::Arc;
    if (s == "projected") return sketch::EntityType::Projected;
    if (s == "text") return sketch::EntityType::Text;
    if (s == "ellipse") return sketch::EntityType::Ellipse;
    if (s == "ellipseArc") return sketch::EntityType::EllipseArc;
    if (s == "bezier") return sketch::EntityType::Bezier;
    if (s == "bspline") return sketch::EntityType::BSpline;
    return sketch::EntityType::Point;
}

Profiles profilesFrom(const Json& j) {
    Profiles p;
    if (j.is_string()) return p;
    p.all() = false;
    for (const auto& r : j) p.regions().push_back(r);
    return p;
}

}

sketch::Entity entityFromJson(const Json& je) {
    sketch::Entity e;
    e.id = je["id"];
    e.type = entityTypeFrom(je["type"]);
    if (je.contains("x")) e.x = je["x"];
    if (je.contains("y")) e.y = je["y"];
    if (je.contains("p1")) e.p1 = je["p1"];
    if (je.contains("p2")) e.p2 = je["p2"];
    if (je.contains("center")) e.center = je["center"];
    if (je.contains("r")) e.r = je["r"];
    if (je.contains("rx")) e.rx = je["rx"];
    if (je.contains("ry")) e.ry = je["ry"];
    if (je.contains("start")) e.start = je["start"];
    if (je.contains("end")) e.end = je["end"];
    if (je.contains("source")) e.source = je["source"];
    if (je.contains("anchor")) e.center = je["anchor"];
    if (je.contains("text")) e.text = je["text"];
    if (je.contains("styles")) e.styles = styleSpansFromJson(je["styles"]);
    if (je.contains("kerning")) e.kerning = je["kerning"].get<bool>();
    if (je.contains("align")) e.align = je["align"].get<std::string>();
    if (je.contains("styleFiles")) e.styleFiles = je["styleFiles"].get<bool>();
    if (je.contains("exactCurves")) e.exactCurves = je["exactCurves"].get<bool>();
    if (je.contains("fallbackFonts")) e.fallbackFonts = je["fallbackFonts"].get<int>();
    if (je.contains("ligatures")) e.ligatures = je["ligatures"].get<bool>();
    if (je.contains("path")) e.path = je["path"].get<std::string>();
    if (je.contains("font")) e.font = je["font"];
    if (je.contains("height")) e.height = je["height"];
    if (je.contains("angle")) e.angle = je["angle"];
    if (je.contains("poles"))
        for (const auto& q : je["poles"]) e.poles.push_back(q);
    if (je.contains("weights"))
        for (const auto& w : je["weights"]) e.weights.push_back(w);
    if (je.contains("degree")) e.degree = je["degree"];
    if (je.contains("knots"))
        for (const auto& k : je["knots"]) e.knots.push_back(k);
    if (je.contains("mults"))
        for (const auto& m : je["mults"]) e.mults.push_back(m);
    if (je.contains("periodic")) e.periodic = je["periodic"];
    if (je.contains("formula")) {
        const Json& fj = je["formula"];
        sketch::FormulaDef fd;
        if (fj.contains("curve")) fd.curve = fj["curve"].get<std::string>();
        if (fj.contains("param")) fd.param = fj["param"].get<std::string>();
        if (fj.contains("from")) fd.from = fj["from"].get<std::string>();
        if (fj.contains("to")) fd.to = fj["to"].get<std::string>();
        if (fj.contains("x")) fd.x = fj["x"].get<std::string>();
        if (fj.contains("y")) fd.y = fj["y"].get<std::string>();
        if (fj.contains("tolerance")) fd.tolerance = fj["tolerance"].get<std::string>();
        if (fj.contains("transform")) {
            std::array<double, 6> m{};
            for (size_t i = 0; i < 6; ++i) m[i] = fj["transform"][i].get<double>();
            fd.transform = m;
        }
        e.formula = fd;
    }
    if (je.contains("construction")) e.construction = je["construction"];
    return e;
}

sketch::Constraint constraintFromJson(const Json& jc) {
    sketch::Constraint c;
    c.id = jc["id"];
    c.type = jc["type"];
    for (const auto& r : jc["refs"]) c.refs.push_back(r);
    if (jc.contains("target"))
        for (const auto& t : jc["target"]) c.target.push_back(t.get<double>());
    if (jc.contains("vector")) c.vector = std::array<double, 2>{jc["vector"][0].get<double>(), jc["vector"][1].get<double>()};
    if (jc.contains("angle")) c.rotation = jc["angle"].get<double>();
    if (jc.contains("value")) c.value = jc["value"].get<std::string>();
    if (jc.contains("driving")) c.driving = jc["driving"].get<bool>();
    if (jc.contains("bound")) c.bound = jc["bound"].get<std::string>();
    if (jc.contains("arc")) c.arc = jc["arc"].get<std::string>();
    if (jc.contains("diametral")) c.diametral = jc["diametral"].get<bool>();
    if (jc.contains("branch")) {
        const Json& b = jc["branch"];
        sketch::Branch br;
        if (b.contains("side")) {
            br.kind = sketch::Branch::Kind::Side;
            br.side = static_cast<int>(b["side"].get<double>());
        } else if (b.contains("contact")) {
            br.kind = sketch::Branch::Kind::Contact;
            br.contact = b["contact"];
        } else {
            br.kind = sketch::Branch::Kind::Angle;
            br.sign = static_cast<int>(b["sign"].get<double>());
            br.supplementary = b["supplementary"];
        }
        c.branch = br;
    }
    if (jc.contains("labelOffset"))
        c.labelOffset = std::array<double, 2>{jc["labelOffset"][0].get<double>(), jc["labelOffset"][1].get<double>()};
    if (jc.contains("glyphOffset"))
        c.glyphOffset = std::array<double, 2>{jc["glyphOffset"][0].get<double>(), jc["glyphOffset"][1].get<double>()};
    if (jc.contains("name")) c.name = jc["name"].get<std::string>();
    if (jc.contains("auto")) c.automatic = jc["auto"].get<bool>();
    if (jc.contains("yielded"))
        for (const auto& y : jc["yielded"]) c.yielded.push_back(constraintFromJson(y));
    return c;
}

sketch::Group groupFromJson(const Json& jg) {
    sketch::Group g;
    g.id = jg["id"];
    g.type = jg["type"];
    for (const auto& s : jg["sources"]) g.sources.push_back(s);
    for (auto it = jg["params"].begin(); it != jg["params"].end(); ++it) {
        const Json& v = it.value();
        if (v.is_string()) g.params[it.key()] = sketch::GroupParam::str(v.get<std::string>());
        else if (v.is_boolean()) g.params[it.key()] = sketch::GroupParam::boolean(v.get<bool>());
        else g.params[it.key()] = sketch::GroupParam::num(v.get<double>());
    }
    for (const auto& m : jg["members"]) g.members.push_back({m["role"].get<std::string>(), m["id"].get<std::string>()});
    return g;
}

namespace json_io {

bool storesDefinition(FeatureType t) {
    switch (t) {
        case FeatureType::Pattern: case FeatureType::Mirror: case FeatureType::Shell: case FeatureType::Draft:
        case FeatureType::Sweep: case FeatureType::Loft: case FeatureType::Hole: case FeatureType::Thread:
        case FeatureType::Import: case FeatureType::SheetMetal: case FeatureType::SheetWall:
        case FeatureType::SheetFlange: case FeatureType::SheetBend: case FeatureType::SheetCut: case FeatureType::Gear:
        case FeatureType::Connection: case FeatureType::ConnectionCut: case FeatureType::Frame: case FeatureType::Rib: case FeatureType::Freeform:
        case FeatureType::SheetCorner: case FeatureType::SheetForm: case FeatureType::SolidFromSurface: case FeatureType::TabSlot:
        case FeatureType::Sketch3d: case FeatureType::SurfaceCopy: case FeatureType::Thicken: case FeatureType::SurfaceTrim:
        case FeatureType::Sprocket: case FeatureType::PulleyGroove: case FeatureType::Drive:
        case FeatureType::PartingLine: case FeatureType::Mold: case FeatureType::MoldSide: case FeatureType::MoldInsert:
        case FeatureType::MoldFeed: case FeatureType::MoldPocket: case FeatureType::MoldCooling: case FeatureType::Derive:
            return true;
        default:
            return false;
    }
}

FeaturePtr featureFrom(const Json& j) {
    auto f = std::make_shared<Feature>();
    f->id() = j["id"];
    f->name() = j["name"];
    f->suppressed() = j["suppressed"];
    if (j.contains("suppressedBy")) f->suppressedBy() = j["suppressedBy"];
    if (j.contains("tolerances") && !j["tolerances"].empty()) f->tolerances() = j["tolerances"];
    if (j.contains("refHints") && !j["refHints"].empty()) f->refHints() = j["refHints"];
    const std::string type = j["type"];
    if (type == "sketch") {
        f->type() = FeatureType::Sketch;
        sketch::SketchData s;
        if (j["plane"].contains("face")) s.plane.face = j["plane"]["face"];
        else if (j["plane"].contains("frame")) {
            std::array<double, 9> f{};
            const Json& jf = j["plane"]["frame"];
            for (int k = 0; k < 3; ++k) {
                f[size_t(k)] = jf["origin"][size_t(k)].get<double>();
                f[size_t(3 + k)] = jf["x"][size_t(k)].get<double>();
                f[size_t(6 + k)] = jf["y"][size_t(k)].get<double>();
            }
            s.plane.frame = f;
            s.plane.sheetFlat = j["plane"].contains("sheetFlat");
        } else if (j["plane"].contains("csys")) {
            s.plane.csys = j["plane"]["csys"];
            s.plane.csysPlane = j["plane"]["plane"];
        } else if (j["plane"].contains("feature")) s.plane.feature = j["plane"]["feature"];
        else if (j["plane"].contains("sheetFlat")) s.plane.sheetFlat = true;
        else s.plane.datum = j["plane"]["datum"];
        for (const auto& je : j["entities"]) s.entities.push_back(entityFromJson(je));
        for (const auto& jc : j["constraints"]) s.constraints.push_back(constraintFromJson(jc));
        if (j.contains("groups"))
            for (const auto& jg : j["groups"]) s.groups.push_back(groupFromJson(jg));
        if (j.contains("weakAnchors"))
            for (const auto& a : j["weakAnchors"]) s.weakAnchors.push_back(a);
        if (j.contains("weakChains"))
            for (const auto& a : j["weakChains"]) s.weakChains.push_back(a);
        if (j.contains("underlay")) {
            const Json& ju = j["underlay"];
            auto u = std::make_shared<sketch::Underlay>();
            u->bytes = base64Decode(ju["image"].get<std::string>()).value_or(std::string());
            u->mime = ju["mime"];
            u->x = ju["origin"][0];
            u->y = ju["origin"][1];
            u->width = ju["width"];
            u->opacity = ju.value("opacity", sketch::UNDERLAY_DEFAULT_OPACITY);
            u->visible = ju.value("visible", true);
            s.underlay = std::move(u);
        }
        f->data() = std::move(s);
    } else if (type == "extrude") {
        f->type() = FeatureType::Extrude;
        ExtrudeData x;
        x.sketch() = j["sketch"];
        x.profiles() = profilesFrom(j["profiles"]);
        x.reverse() = j["direction"] == "reverse";
        x.endType() = j["end"]["type"];
        if (j["end"].contains("depth")) x.depth() = j["end"]["depth"];
        if (j["end"].contains("to")) x.upTo() = j["end"]["to"];
        if (j["end"].contains("offset")) x.upToOffset() = j["end"]["offset"];
        x.operation() = j["operation"];
        if (j["targets"].is_array())
            for (const auto& t : j["targets"]) x.targets().push_back(t);
        if (j.contains("tab")) x.tabLeft() = j["tab"].value("left", std::string()), x.tabRight() = j["tab"].value("right", std::string());
        x.sheetCut() = j.value("sheetCut", std::string());
        if (j.contains("thin")) x.thinThickness() = j["thin"].value("thickness", std::string()), x.thinSide() = j["thin"].value("side", std::string());
        if (j.contains("start")) {
            if (j["start"].contains("from")) x.startFrom() = j["start"]["from"];
            x.startOffset() = j["start"].value("offset", std::string());
        }
        if (j.contains("end2")) {
            x.end2Type() = j["end2"]["type"];
            x.end2Depth() = j["end2"].value("depth", std::string());
            if (j["end2"].contains("to")) x.end2UpTo() = j["end2"]["to"];
            x.end2Offset() = j["end2"].value("offset", std::string());
        }
        if (j.contains("draft")) x.draftAngle() = j["draft"].value("angle", std::string()), x.draftOutward() = j["draft"].value("outward", false);
        if (j.contains("draft2")) x.draft2Angle() = j["draft2"].value("angle", std::string()), x.draft2Outward() = j["draft2"].value("outward", false);
        f->data() = std::move(x);
    } else if (type == "revolve") {
        f->type() = FeatureType::Revolve;
        RevolveData r;
        r.sketch() = j["sketch"];
        r.profiles() = profilesFrom(j["profiles"]);
        if (j["axis"].contains("datum")) r.axisDatum() = j["axis"]["datum"];
        else if (j["axis"].contains("feature")) r.axisFeature() = j["axis"]["feature"];
        else if (j["axis"].contains("sketchLine") && j["axis"]["sketchLine"].is_string()) r.axisSketchLine() = j["axis"]["sketchLine"];
        else r.axisRef() = j["axis"];
        r.angleType() = j["angle"]["type"];
        if (j["angle"].contains("value")) r.angleValue() = j["angle"]["value"];
        if (j["angle"].contains("value2")) r.angleValue2() = j["angle"]["value2"];
        r.reverse() = j.value("reverse", false);
        r.operation() = j["operation"];
        if (j["targets"].is_array())
            for (const auto& t : j["targets"]) r.targets().push_back(t);
        if (j.contains("thin")) r.thinThickness() = j["thin"].value("thickness", std::string()), r.thinSide() = j["thin"].value("side", std::string());
        f->data() = std::move(r);
    } else if (const auto ft = featureTypeFromName(type); ft && storesDefinition(*ft)) {
        f->type() = *ft;
        PatternData p;
        p.def() = Json::object();
        for (auto it = j.begin(); it != j.end(); ++it)
            if (it.key() != "id" && it.key() != "type" && it.key() != "name" && it.key() != "suppressed" && it.key() != "suppressedBy" && it.key() != "tolerances" && it.key() != "refHints") p.def()[it.key()] = it.value();
        if (*ft == FeatureType::SheetMetal && p.def().contains("blank") && p.def()["blank"].is_object() &&
            p.def()["blank"].contains("pieces") && p.def()["blank"]["pieces"].is_array())
            for (auto& piece : p.def()["blank"]["pieces"])
                if (piece.is_object() && piece.contains("parent")) toIntegerIfIntegral(piece["parent"]);
        f->data() = std::move(p);
    } else if (ft && (*ft == FeatureType::Plane || *ft == FeatureType::Axis || *ft == FeatureType::Csys || *ft == FeatureType::Point ||
                      *ft == FeatureType::ParamCurve || *ft == FeatureType::ParamSurface)) {
        f->type() = *ft;
        RefGeomData g;
        g.def() = Json::object();
        for (auto it = j.begin(); it != j.end(); ++it)
            if (it.key() != "id" && it.key() != "type" && it.key() != "name" && it.key() != "suppressed" && it.key() != "suppressedBy" && it.key() != "tolerances" && it.key() != "refHints") g.def()[it.key()] = it.value();
        f->data() = std::move(g);
    } else {
        f->type() = type == "fillet" ? FeatureType::Fillet : FeatureType::Chamfer;
        EdgeFeatureData e;
        if (j.contains("edges"))
            for (const auto& x : j["edges"]) e.edges().push_back(x);
        for (const char* key : {"faces", "excludeEdges"})
            if (j.contains(key) && j[key].is_array())
                for (const auto& x : j[key]) (key[0] == 'f' ? e.faces() : e.excludeEdges()).push_back(x);
        e.size() = j[type == "fillet" ? "radius" : "distance"];
        if (j.contains("mode") && j["mode"] != "distance") {
            e.mode() = j["mode"];
            const char* key = e.mode() == "distanceAngle" ? "angle" : "distance2";
            if (j.contains(key)) e.size2() = j[key];
            e.flip() = j.value("flip", false);
        }
        if (j.contains("variable") && j["variable"].is_array()) {
            for (const auto& v : j["variable"]) {
                EdgeFeatureData::VariableEdge ve;
                ve.edge = v.value("edge", std::string());
                if (v.contains("points") && v["points"].is_array())
                    for (const auto& p : v["points"]) ve.points.push_back({p.value("at", 0.0), p.value("radius", std::string())});
                e.variable().push_back(std::move(ve));
            }
            e.transition() = j.value("transition", std::string());
        }
        e.autoRound() = j.contains("auto") && j["auto"].is_boolean() && j["auto"].get<bool>();
        e.reduce() = !(j.contains("reduce") && j["reduce"].is_boolean() && !j["reduce"].get<bool>());
        for (auto [key, list] : {std::pair{"side1", &e.side1()}, std::pair{"side2", &e.side2()}, std::pair{"middle", &e.middle()}})
            if (j.contains(key) && j[key].is_array())
                for (const auto& x : j[key]) list->push_back(x);
        f->data() = std::move(e);
    }
    return f;
}

Element elementFrom(const Json& je);

Document documentFrom(const Json& j) {
    Document d;
    if (const auto r = getOpt<double>(j, "schemaRevision"))
        d.schemaRevision() = std::max(CURRENT_SCHEMA_REVISION, static_cast<int>(std::min(*r, 1e9)));
    if (j.contains("savedBy")) d.savedBy() = SavedBy{j["savedBy"]["app"], j["savedBy"]["version"]};
    d.lengthUnit() = j["units"]["length"];
    d.angleUnit() = j["units"]["angle"];
    if (j.contains("sketchGrid")) d.sketchGridStep() = j["sketchGrid"]["step"].get<double>();
    const Json& c = j["counters"];
    d.counters() = {static_cast<int64_t>(c["element"].get<double>()), static_cast<int64_t>(c["feature"].get<double>()),
                  static_cast<int64_t>(c["entity"].get<double>()), static_cast<int64_t>(c["constraint"].get<double>()),
                  static_cast<int64_t>(c["variable"].get<double>())};
    auto counter = [&](const char* key, int64_t& out) {
        if (const auto v = getOpt<double>(c, key)) out = static_cast<int64_t>(*v);
    };
    counter("instance", d.counters().instance);
    counter("mate", d.counters().mate);
    counter("sheet", d.counters().sheet);
    counter("view", d.counters().view);
    counter("annotation", d.counters().annotation);
    counter("dimension", d.counters().dimension);
    counter("group", d.counters().group);
    counter("table", d.counters().table);
    counter("weld", d.counters().weld);
    counter("pattern", d.counters().pattern);
    counter("explodedView", d.counters().explodedView);
    counter("motion", d.counters().motion);
    counter("text", d.counters().text);
    counter("mark", d.counters().mark);
    counter("construction", d.counters().construction);
    counter("sheetTable", d.counters().sheetTable);
    counter("elementGroup", d.counters().elementGroup);
    counter("study", d.counters().study);
    for (const auto& jv : j["variables"]) {
        Variable v;
        v.id = jv["id"];
        v.name = jv["name"];
        getTo(jv, "type", v.type);
        v.expr = jv["expr"];
        getTo(jv, "values", v.values);
        v.textValues = jv.contains("valueType") && jv["valueType"] == "string";
        getTo(jv, "params", v.params);
        v.comment = getOpt<std::string>(jv, "comment");
        d.variables().push_back(v);
    }
    if (j.contains("variantTables"))
        for (const auto& jt : j["variantTables"]) {
            VariantTable t;
            t.id = jt["id"];
            t.name = jt["name"];
            t.columns = jt["columns"].get<std::vector<std::string>>();
            for (const auto& jr : jt["variants"]) t.variants.push_back({jr["name"], jr["values"].get<std::vector<std::string>>()});
            t.active = jt["active"];
            d.variantTables().push_back(std::move(t));
        }
    if (j.contains("elementGroups"))
        for (const auto& jg : j["elementGroups"]) d.elementGroups().push_back({jg["id"], jg["name"]});
    for (const auto& je : j["elements"]) d.elements().push_back(elementFrom(je));
    if (j.contains("libraryParts"))
        for (const auto& jl : j["libraryParts"]) {
            LibraryPart lp;
            lp.id = jl["id"];
            lp.package = jl["package"];
            lp.fingerprint = jl["fingerprint"];
            if (jl.contains("version") && jl["version"].is_number()) lp.version = static_cast<int>(jl["version"].get<double>());
            lp.title = jl["title"];
            lp.standard = jl["standard"];
            lp.designation = jl["designation"];
            getList(jl, "designations", lp.designations, [](const Json& x) {
                return LibraryPart::Designation{x["standard"].get<std::string>(), x["designation"].get<std::string>(),
                                                x.contains("rows") ? x["rows"].get<std::vector<std::string>>() : std::vector<std::string>{}};
            });
            if (jl.contains("titles"))
                for (auto it = jl["titles"].begin(); it != jl["titles"].end(); ++it) lp.titles[it.key()] = it.value();
            lp.sizesTable = jl["sizesTable"];
            lp.kind = jl.value("kind", std::string());
            if (jl.contains("profile")) lp.profile = jl["profile"];
            if (jl.contains("noSection") && jl["noSection"].is_boolean()) lp.noSection = jl["noSection"].get<bool>();
            lp.kit = jl.contains("kit");
            if (jl.contains("placeDiameter") && jl["placeDiameter"].is_object())
                lp.placeDiameter = {jl["placeDiameter"].value("variable", std::string()), jl["placeDiameter"].value("min", std::string()),
                                    jl["placeDiameter"].value("max", std::string())};
            Document copy = documentFrom(jl["document"]);
            copy.geometryCache().reset();
            lp.document = std::make_shared<const Document>(std::move(copy));
            d.libraryParts().push_back(std::move(lp));
        }
    if (j.contains("solutions"))
        for (const auto& js : j["solutions"]) {
            SolutionCopy sc;
            sc.id = js["id"];
            sc.package = js["package"];
            sc.fingerprint = js["fingerprint"];
            sc.title = js["title"];
            sc.definition = js["definition"];
            if (js.contains("tables"))
                for (const auto& jt : js["tables"]) {
                    SolutionTable t;
                    t.id = jt["id"];
                    t.columns = jt["columns"].get<std::vector<std::string>>();
                    for (const auto& jr : jt["rows"]) t.rows.push_back({jr["name"], jr["values"].get<std::vector<std::string>>()});
                    sc.tables.push_back(std::move(t));
                }
            d.solutions().push_back(std::move(sc));
        }
    if (j.contains("images"))
        for (const auto& ji : j["images"]) {
            DocImage im;
            im.id = ji["id"];
            im.data = base64Decode(ji["data"].get<std::string>()).value_or(std::string());
            im.width = ji["width"];
            im.height = ji["height"];
            im.name = ji["name"];
            im.source = ji["source"];
            im.license = ji["license"];
            d.images().push_back(std::move(im));
        }
    std::stable_sort(d.images().begin(), d.images().end(), [](const DocImage& a, const DocImage& b) { return a.id < b.id; });
    d.activeElement() = getOpt<std::string>(j, "activeElement").value_or(std::string());
    d.geometryCache() = getOpt<std::string>(j, "geometryCache");
    return d;
}

Error docError(const char* code, const std::string& path);

Status checkElementInstanceRefs(const Json& je, size_t ei) {
    if (!je.contains("instances")) return okStatus();
    for (size_t ii = 0; ii < je["instances"].size(); ++ii) {
        const Json& r = je["instances"][ii]["ref"];
        if (r.contains("file") && r.contains("library"))
            return docError("DOC_SCHEMA", "/elements/" + std::to_string(ei) + "/instances/" + std::to_string(ii) + "/ref/library")
                .with("name", std::string("library"))
                .with("detail", std::string("exactly one of file, library"))
                .with("allowed", std::vector<std::string>{"file", "library"});
    }
    return okStatus();
}

Status checkInstanceRefs(const Json& j) {
    for (size_t ei = 0; ei < j["elements"].size(); ++ei)
        if (auto s = checkElementInstanceRefs(j["elements"][ei], ei); !s) return s;
    if (j.contains("libraryParts"))
        for (size_t li = 0; li < j["libraryParts"].size(); ++li)
            if (auto s = checkInstanceRefs(j["libraryParts"][li]["document"]); !s) {
                Error e = s.error();
                e.at("/libraryParts/" + std::to_string(li) + "/document" + e.path.value_or(""));
                return e;
            }
    return okStatus();
}

void readReplacements(const Json& je, Element& e) {
    if (!je.contains("replacements")) return;
    for (const auto& jr : je["replacements"]) {
        Element::Replacement r;
        r.element = jr.value("element", std::string());
        for (auto it = jr["names"].begin(); it != jr["names"].end(); ++it) r.names[it.key()] = it.value().get<std::string>();
        e.replacements().push_back(std::move(r));
    }
}

Element elementFrom(const Json& je) {
    {
        Element e;
        e.id() = je["id"];
        e.kind() = je["kind"];
        e.name() = je["name"];
        getTo(je, "group", e.group());
        e.designation() = getOpt<std::string>(je, "designation");
        if (je.contains("material")) e.material() = canonicalMaterial(je["material"]);
        if (je.contains("elastic")) e.elastic() = je["elastic"];
        if (je.contains("sheetStock")) e.sheetStock() = je["sheetStock"];
        e.color() = getOpt<std::string>(je, "color");
        getList(je, "faceColors", e.faceColors(), [](const Json& fc) { return std::pair{fc["face"].get<std::string>(), fc["color"].get<std::string>()}; });
        if (je.contains("appearance")) e.appearance() = canonicalAppearance(je["appearance"]);
        getList(je, "bodyAppearances", e.bodyAppearances(),
                [](const Json& x) { return std::pair{x["body"].get<std::string>(), canonicalAppearance(x["appearance"])}; });
        getList(je, "faceAppearances", e.faceAppearances(),
                [](const Json& x) { return std::pair{x["face"].get<std::string>(), canonicalAppearance(x["appearance"])}; });
        getList(je, "instanceAppearances", e.instanceAppearances(), [](const Json& x) {
            return std::pair{x["path"].get<std::vector<std::string>>(), canonicalAppearance(x["appearance"])};
        });
        const auto byKey = [](const auto& a, const auto& b) { return a.first < b.first; };
        std::stable_sort(e.bodyAppearances().begin(), e.bodyAppearances().end(), byKey);
        std::stable_sort(e.faceAppearances().begin(), e.faceAppearances().end(), byKey);
        std::stable_sort(e.instanceAppearances().begin(), e.instanceAppearances().end(), byKey);
        if (je.contains("visibility"))
            for (auto it = je["visibility"].begin(); it != je["visibility"].end(); ++it) e.visibility()[it.key()] = it.value().get<bool>();
        if (je.contains("folders"))
            for (const auto& jf : je["folders"])
                e.folders().push_back({jf["id"].get<std::string>(), jf["name"].get<std::string>(), jf.value("collapsed", false),
                                     jf["members"].get<std::vector<std::string>>()});
        e.transparent() = je.value("transparent", false);
        e.noSection() = je.value("noSection", false);
        e.sheetMetal() = getOpt<bool>(je, "sheetMetal");
        if (e.isDrawing()) {
            e.standard() = getOpt<std::string>(je, "standard");
            e.projection() = getOpt<std::string>(je, "projection");
            e.sameWelds() = je.value("sameWelds", false);
            e.weldStandardInNotes() = je.value("weldStandardInNotes", false);
            e.weldMassInNotes() = je.value("weldMassInNotes", false);
            e.zones() = je.value("zones", false);
            e.hatchNarrow() = je.value("hatchNarrow", false);
            e.hatchEdges() = je.value("hatchEdges", false);
            e.weldedSeparate() = je.value("weldedSeparate", false);
            e.cutSubassemblies() = je.value("cutSubassemblies", false);
            e.bearingsFull() = je.value("bearingsFull", false);
            e.weldsInNotes() = je.value("weldsInNotes", false);
            e.threadToStop() = je.value("threadToStop", false);
            e.weldsUnnumbered() = je.value("weldsUnnumbered", false);
            e.changes() = changesFromJson(je);
            e.nameManual() = je.value("nameManual", false);
            e.binding() = je.value("binding", true);
            getList(je, "dismissedMarks", e.dismissedMarks(), [](const Json& dj) {
                return DismissedMark{dj["kind"].get<std::string>(), dj["model"].get<std::string>(), dj.value("source", std::string())};
            });
            for (const auto& js : je["sheets"]) e.sheets().push_back(sheetFromJson(js));
            e.rollback() = {Rollback::Kind::End, {}};
            return e;
        }
        if (e.isMachining()) {
            Json m = je;
            for (const char* k : {"id", "kind", "name", "group"}) m.erase(k);
            e.machining() = std::move(m);
            e.rollback() = {Rollback::Kind::End, {}};
            return e;
        }
        if (e.isSpecification()) {
            e.specAssembly() = je["assembly"]["element"];
            e.changes() = changesFromJson(je);
            if (je.contains("titleBlock"))
                for (auto it = je["titleBlock"].begin(); it != je["titleBlock"].end(); ++it) e.specTitleBlock()[it.key()] = it.value();
            if (je.contains("rows"))
                for (const auto& r : je["rows"]) e.specRows().push_back(r);
            if (je.contains("extraRows"))
                for (const auto& r : je["extraRows"]) e.specExtraRows().push_back(r);
            e.specLanguage() = je.value("language", std::string());
            e.specChangeLog() = je.value("changeLog", false);
            e.standard() = getOpt<std::string>(je, "standard");
            e.rollback() = {Rollback::Kind::End, {}};
            return e;
        }
        if (e.isAssembly()) {
            for (const auto& ji : je["instances"]) {
                Instance in;
                in.id() = ji["id"];
                in.name() = ji["name"];
                in.refElement() = ji["ref"]["element"];
                if (ji["ref"].contains("file")) in.refFile() = ji["ref"]["file"];
                if (ji["ref"].contains("library")) in.refFile() = libraryRef(ji["ref"]["library"].get<std::string>());
                readVec(ji["position"], in.position());
                readVec(ji["rotation"], in.rotation());
                in.fixed() = ji.value("fixed", false);
                in.suppressed() = ji.value("suppressed", false);
                in.hidden() = ji.value("hidden", false);
                in.transparent() = ji.value("transparent", false);
                in.color() = getOpt<std::string>(ji, "color");
                if (ji.contains("appearance")) in.appearance() = canonicalAppearance(ji["appearance"]);
                if (ji.contains("flex")) in.flex() = ji["flex"];
                getList(ji, "variantRows", in.variantRows(), [](const Json& r) {
                    return Instance::VariantRow{r["table"].get<std::string>(), r["row"].get<std::string>(), r.value("variable", std::string())};
                });
                getList(ji, "overrides", in.overrides(), [](const Json& o) { return Instance::Override{o["variable"].get<std::string>(), o["expr"].get<std::string>()}; });
                in.libraryStandard() = ji.value("libraryStandard", std::string());
                in.followCuts() = ji.contains("followCuts");
                if (ji.contains("cutPlaces"))
                    for (const auto& [k, v] : ji["cutPlaces"].items()) in.cutPlaces()[k] = v.get<std::string>();
                getList(ji, "form", in.form(), [](const Json& f) {
                    Instance::FormPlacement fp;
                    fp.path = f["path"];
                    readVec(f["position"], fp.position);
                    readVec(f["rotation"], fp.rotation);
                    return fp;
                });
                in.flexible() = ji.contains("flexible");
                e.instances().push_back(in);
            }
            getList(je, "mates", e.mates(), mateFromJson);
            getList(je, "welds", e.welds(), [](const Json& jw) { return jw; });
            getList(je, "annotations", e.annotations(), [](const Json& ja) { return ja; });
            getList(je, "studies", e.studies(), [](const Json& js) { return js; });
            getList(je, "patterns", e.patterns(), instancePatternFromJson);
            getList(je, "motions", e.motions(), motionStudyFromJson);
            if (je.contains("origin")) e.origin() = je["origin"];
            readReplacements(je, e);
            getList(je, "explodedViews", e.explodedViews(), [](const Json& x) {
                Exploded ex;
                ex.id() = x["id"].get<std::string>();
                ex.name() = x["name"].get<std::string>();
                ex.active() = x.value("active", false);
                if (x.contains("placements")) {
                    ex.placements().emplace();
                    for (const auto& p : x["placements"]) {
                        ExplodedPlacement ep;
                        ep.instance = p["instance"];
                        readVec(p["position"], ep.position);
                        readVec(p["rotation"], ep.rotation);
                        ex.placements()->push_back(ep);
                    }
                }
                getList(x, "suppressedMates", ex.suppressedMates(), [](const Json& m) { return m.get<std::string>(); });
                ex.knownMates() = getOpt<std::vector<std::string>>(x, "knownMates");
                ex.lines() = x.value("lines", false);
                getList(x, "linePoints", ex.linePoints(), [](const Json& l) {
                    ExplodeLinePoints lp;
                    lp.instance = l["instance"].get<std::string>();
                    for (const auto& q : l["points"]) {
                        std::array<double, 3> pt{};
                        readVec(q, pt);
                        lp.points.push_back(pt);
                    }
                    return lp;
                });
                return ex;
            });
            getList(je, "features", e.features(), featureFrom);
            getList(je, "sections", e.sections(), sectionFromJson);
            e.rollback() = {Rollback::Kind::End, {}};
            if (je.contains("rollback") && je["rollback"].is_string())
                e.rollback() = je["rollback"] == "start" ? Rollback{Rollback::Kind::Start, {}} : Rollback{Rollback::Kind::After, je["rollback"].get<std::string>()};
            if (je.contains("generated")) e.generated() = je["generated"];
            return e;
        }
        std::sort(e.faceColors().begin(), e.faceColors().end());
        if (je["rollback"].is_null()) e.rollback() = {Rollback::Kind::End, {}};
        else if (je["rollback"] == "start") e.rollback() = {Rollback::Kind::Start, {}};
        else e.rollback() = {Rollback::Kind::After, je["rollback"].get<std::string>()};
        for (const auto& jf : je["features"]) e.features().push_back(featureFrom(jf));
        getList(je, "sections", e.sections(), sectionFromJson);
        getList(je, "annotations", e.annotations(), [](const Json& ja) { return ja; });
        getList(je, "studies", e.studies(), [](const Json& js) { return js; });
        if (je.contains("restRoughness")) e.restRoughness() = canonicalRestRoughness(je["restRoughness"]);
        if (je.contains("generalTolerances")) e.generalTolerances() = je["generalTolerances"];
        if (je.contains("context")) {
            PartContext c;
            c.assembly() = je["context"]["assembly"];
            c.instance() = je["context"]["instance"];
            if (je["context"].contains("frozen")) {
                c.frozen().emplace();
                for (const auto& jf : je["context"]["frozen"]) {
                    FrozenInstance fi;
                    fi.instance = jf["instance"];
                    readVec(jf["position"], fi.position);
                    readVec(jf["rotation"], fi.rotation);
                    fi.element = jf["element"];
                    getList(jf, "variantRows", fi.variantRows, [](const Json& r) { return Instance::VariantRow{r["table"].get<std::string>(), r["row"].get<std::string>()}; });
                    getList(jf, "overrides", fi.overrides, [](const Json& o) { return Instance::Override{o["variable"].get<std::string>(), o["expr"].get<std::string>()}; });
                    c.frozen()->push_back(std::move(fi));
                }
            }
            c.detached() = je["context"].value("detached", false);
            e.context() = std::move(c);
        }
        if (je.contains("generatedBy")) e.generatedBy() = je["generatedBy"];
        if (je.contains("mirrorOf")) e.mirrorOf() = je["mirrorOf"];
        if (je.contains("origin")) e.origin() = je["origin"];
        readReplacements(je, e);
        return e;
    }
}

}

}
