// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/document.h"
#include "doc/schema_version.h"
#include "doc/json_io.h"
#include "doc/sheet_object_json.h"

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

Json branchToJson(const sketch::Branch& b) {
    Json j = Json::object();
    switch (b.kind) {
        case sketch::Branch::Kind::Side: j["side"] = b.side; break;
        case sketch::Branch::Kind::Contact: j["contact"] = b.contact; break;
        case sketch::Branch::Kind::Angle:
            j["sign"] = b.sign;
            j["supplementary"] = b.supplementary;
            break;
    }
    return j;
}

Json entityToJson(const sketch::Entity& e) {
    Json j = Json::object();
    j["id"] = e.id;
    j["type"] = sketch::entityTypeName(e.type);
    switch (e.type) {
        case sketch::EntityType::Point:
            j["x"] = e.x;
            j["y"] = e.y;
            break;
        case sketch::EntityType::Line:
            j["p1"] = e.p1;
            j["p2"] = e.p2;
            break;
        case sketch::EntityType::Circle:
            j["center"] = e.center;
            j["r"] = e.r;
            break;
        case sketch::EntityType::Arc:
            j["center"] = e.center;
            j["start"] = e.start;
            j["end"] = e.end;
            break;
        case sketch::EntityType::EllipseArc:
            j["center"] = e.center;
            j["start"] = e.start;
            j["end"] = e.end;
            j["rx"] = e.rx;
            j["ry"] = e.ry;
            j["angle"] = e.angle;
            break;
        case sketch::EntityType::Ellipse:
            j["center"] = e.center;
            j["rx"] = e.rx;
            j["ry"] = e.ry;
            j["angle"] = e.angle;
            break;
        case sketch::EntityType::Projected: j["source"] = e.source; break;
        case sketch::EntityType::Bezier:
        case sketch::EntityType::BSpline:
            j["poles"] = e.poles;
            if (e.type == sketch::EntityType::BSpline) {
                j["degree"] = e.degree;
                j["knots"] = e.knots;
                j["mults"] = e.mults;
            }
            if (!e.weights.empty()) j["weights"] = e.weights;
            if (e.periodic) j["periodic"] = true;
            if (e.formula) {
                Json fj = Json::object();
                if (!e.formula->curve.empty()) {
                    fj["curve"] = e.formula->curve;
                } else {
                    if (e.formula->param != "t") fj["param"] = e.formula->param;
                    fj["from"] = e.formula->from;
                    fj["to"] = e.formula->to;
                    fj["x"] = e.formula->x;
                    fj["y"] = e.formula->y;
                    if (e.formula->tolerance) fj["tolerance"] = *e.formula->tolerance;
                }
                if (e.formula->transform) fj["transform"] = *e.formula->transform;
                j["formula"] = fj;
            }
            break;
        case sketch::EntityType::Text:
            j["anchor"] = e.center;
            j["text"] = e.text;
            j["font"] = e.font;
            j["height"] = e.height;
            if (e.angle != 0) j["angle"] = e.angle;
            if (!e.styles.empty()) j["styles"] = styleSpansToJson(e.styles);
            if (e.kerning) j["kerning"] = true;
            if (!e.align.empty() && e.align != "left") j["align"] = e.align;
            if (e.styleFiles) j["styleFiles"] = true;
            if (e.exactCurves) j["exactCurves"] = true;
            if (e.fallbackFonts > 0) j["fallbackFonts"] = e.fallbackFonts;
            if (e.ligatures) j["ligatures"] = true;
            if (!e.path.empty()) j["path"] = e.path;
            break;
    }
    if (e.construction) j["construction"] = true;
    return j;
}

Json constraintToJson(const sketch::Constraint& c) {
    Json j = Json::object();
    j["id"] = c.id;
    j["type"] = c.type;
    j["refs"] = c.refs;
    if (!c.target.empty()) j["target"] = c.target;
    if (c.vector) j["vector"] = Json::array({(*c.vector)[0], (*c.vector)[1]});
    if (c.rotation) j["angle"] = *c.rotation;
    if (c.value) j["value"] = *c.value;
    if (c.driving) j["driving"] = *c.driving;
    if (c.bound) j["bound"] = *c.bound;
    if (c.name) j["name"] = *c.name;
    if (c.arc) j["arc"] = *c.arc;
    if (c.diametral) j["diametral"] = true;
    if (c.branch) j["branch"] = branchToJson(*c.branch);
    if (c.labelOffset) j["labelOffset"] = Json::array({(*c.labelOffset)[0], (*c.labelOffset)[1]});
    if (c.glyphOffset) j["glyphOffset"] = Json::array({(*c.glyphOffset)[0], (*c.glyphOffset)[1]});
    if (c.automatic) j["auto"] = true;
    if (!c.yielded.empty()) {
        Json y = Json::array();
        for (const auto& k : c.yielded) y.push_back(constraintToJson(k));
        j["yielded"] = y;
    }
    return j;
}

Json groupToJson(const sketch::Group& g) {
    Json j = Json::object();
    j["id"] = g.id;
    j["type"] = g.type;
    j["sources"] = g.sources;
    Json p = Json::object();
    for (const auto& [k, v] : g.params) {
        switch (v.kind) {
            case sketch::GroupParam::Kind::Number:
                p[k] = v.number;
                if (k == "count" || k == "count1" || k == "count2" || k == "sides" || k == "rays") toIntegerIfIntegral(p[k]);
                break;
            case sketch::GroupParam::Kind::Text: p[k] = v.text; break;
            case sketch::GroupParam::Kind::Flag: p[k] = v.flag; break;
        }
    }
    j["params"] = p;
    Json ms = Json::array();
    for (const auto& m : g.members) ms.push_back(Json{{"role", m.role}, {"id", m.id}});
    j["members"] = ms;
    return j;
}

Json profilesToJson(const Profiles& p) {
    if (p.all()) return "all";
    return Json(p.regions());
}

Json mateToJson(const Mate& m) {
    Json j = Json::object();
    j["id"] = m.id();
    j["name"] = m.name();
    j["type"] = m.type();
    putNonEmpty(j, "kind", m.kind());
    j["refs"] = Json::array();
    for (const auto& r : m.refs()) j["refs"].push_back(r);
    if (m.refModes()[0] != "axis" || m.refModes()[1] != "axis") j["refModes"] = Json::array({m.refModes()[0], m.refModes()[1]});
    putOpt(j, "value", m.value());
    if (m.limits() && !m.limits()->empty()) j["limits"] = *m.limits();
    putFlag(j, "flip", m.flip());
    putVec(j, "relative", m.relative());
    putVec(j, "angles", m.angles());
    putNonEmpty(j, "gearKind", m.gearKind());
    putFlag(j, "pitchCenter", m.pitchCenter());
    putOpt(j, "starts", m.starts());
    putOpt(j, "side", m.side());
    putFlag(j, "nonParallel", m.nonParallel());
    putNonEmpty(j, "contact", m.contact());
    putFlag(j, "noRotation", m.noRotation());
    putOpt(j, "rotationAngle", m.rotationAngle());
    putNonEmpty(j, "angleBranch", m.angleBranch());
    if (m.tolerances() && !m.tolerances()->empty()) j["tolerances"] = *m.tolerances();
    putFlag(j, "suppressed", m.suppressed());
    return j;
}

Json motionStudyToJson(const MotionStudy& s) {
    Json j = Json{{"id", s.id()}, {"name", s.name()}};
    for (const char* k : {"duration", "fps", "drives", "keys", "collisions", "traces", "video", "dynamics"})
        if (s.def().contains(k)) j[k] = s.def()[k];
    return j;
}

MotionStudy motionStudyFromJson(const Json& j) {
    MotionStudy s;
    s.id() = j.value("id", std::string());
    s.name() = j.value("name", std::string());
    s.def() = j;
    s.def().erase("id");
    s.def().erase("name");
    return s;
}

Json instancePatternToJson(const InstancePattern& p) {
    Json j = Json{{"id", p.id()}, {"name", p.name()}};
    for (const char* k : {"source", "mode", "directions", "axis", "count", "angle", "reverse", "feature", "plane", "sketch", "skip", "part", "suppressed"})
        if (p.def().contains(k)) j[k] = p.def()[k];
    return j;
}

InstancePattern instancePatternFromJson(const Json& j) {
    InstancePattern p;
    p.id() = j.value("id", std::string());
    p.name() = j.value("name", std::string());
    p.def() = j;
    p.def().erase("id");
    p.def().erase("name");
    return p;
}

Mate mateFromJson(const Json& j) {
    Mate m;
    m.id() = j.value("id", std::string());
    m.name() = j.value("name", std::string());
    m.type() = j.value("type", std::string());
    if (j.contains("refs") && j["refs"].is_array() && (j["refs"].size() == 2 || j["refs"].size() == 3)) {
        m.refs().clear();
        for (const auto& r : j["refs"]) m.refs().push_back(r.is_string() ? r.get<std::string>() : std::string());
    }
    if (j.contains("refModes") && j["refModes"].is_array() && j["refModes"].size() == 2 && j["refModes"][0].is_string() &&
        j["refModes"][1].is_string())
        m.refModes() = {j["refModes"][0].get<std::string>(), j["refModes"][1].get<std::string>()};
    m.value() = getOpt<std::string>(j, "value");
    if (const auto k = getOptIf<std::string>(j, "kind")) m.kind() = *k;
    if (j.contains("limits") && j["limits"].is_object()) m.limits() = j["limits"];
    m.flip() = j.value("flip", false);
    m.relative() = getVec<7>(j, "relative");
    if (j.contains("angles") && j["angles"].is_array() && j["angles"].size() == 2) m.angles() = vec2(j["angles"]);
    if (const auto g = getOptIf<std::string>(j, "gearKind")) m.gearKind() = *g;
    m.pitchCenter() = j.value("pitchCenter", false);
    if (const auto n = getOptIf<double>(j, "starts")) m.starts() = int(*n);
    if (const auto side = getOptIf<double>(j, "side")) m.side() = *side < 0 ? -1 : 1;
    m.nonParallel() = j.value("nonParallel", false);
    if (getOptIf<std::string>(j, "contact") == "point") m.contact() = "point";
    m.noRotation() = j.value("noRotation", false);
    m.rotationAngle() = getOptIf<double>(j, "rotationAngle");
    if (const auto b = getOptIf<std::string>(j, "angleBranch")) m.angleBranch() = *b;
    if (j.contains("tolerances") && !j["tolerances"].empty()) m.tolerances() = j["tolerances"];
    m.suppressed() = j.value("suppressed", false);
    return m;
}

Json sectionToJson(const Section& s) {
    Json j = Json::object();
    j["id"] = s.id;
    j["name"] = s.name;
    if (s.plane) {
        j["plane"] = *s.plane;
        j["offset"] = s.offset;
    } else {
        j["sketch"] = s.sketch;
    }
    putFlag(j, "flip", s.flip);
    putFlag(j, "hidden", s.hidden);
    putNonEmpty(j, "exclude", s.exclude);
    return j;
}

Section sectionFromJson(const Json& j) {
    Section s;
    getTo(j, "id", s.id);
    getTo(j, "name", s.name);
    if (j.contains("plane")) {
        s.plane = j["plane"];
        s.offset = j.value("offset", std::string("0"));
    }
    getTo(j, "sketch", s.sketch);
    s.flip = j.value("flip", false);
    s.hidden = j.value("hidden", false);
    getList(j, "exclude", s.exclude, [](const Json& x) { return x.get<std::string>(); });
    return s;
}

Json viewToJson(const DrawingView& v) {
    Json j = Json::object();
    j["id"] = v.id();
    j["name"] = v.name();
    j["kind"] = v.kind();
    if (v.kind() == "base") {
        j["ref"] = v.refFile().empty() ? Json{{"element", v.refElement()}} : Json{{"file", v.refFile()}, {"element", v.refElement()}};
        j["orientation"] = v.orientation();
        putOpt(j, "plane", v.plane());
        putVec(j, "normal", v.normal());
        putVec(j, "up", v.up());
        putNonEmpty(j, "assignedLetter", v.assignedLetter());
        putFlag(j, "noDesignation", v.noDesignation());
        putFlag(j, "posLabel", v.posLabel());
    } else if (v.kind() == "section") {
        j["parent"] = v.parent();
        if (v.path().size() >= 3) {
            j["line"] = Json::array({vec2(v.path()[0]), vec2(v.path()[1])});
            Json p = Json::array();
            for (const auto& q : v.path()) p.push_back(vec2(q));
            j["path"] = p;
        } else {
            j["line"] = Json::array({vec2(v.line()[0]), vec2(v.line()[1])});
        }
        putOpt(j, "lineBind", v.lineBind());
        putOpt(j, "pathBind", v.pathBind());
        putFlag(j, "flip", v.flip());
        putFlag(j, "sectionOnly", v.sectionOnly());
        putFlag(j, "noDesignation", v.noDesignation());
        putFlag(j, "noRotate", v.noRotate());
        putFlag(j, "noLetters", v.noLetters());
        putFlag(j, "superimposed", v.superimposed());
        putFlag(j, "overlay", v.overlay());
        putFlag(j, "rotateHoles", v.rotateHoles());
    } else if (v.kind() == "auxiliary") {
        j["parent"] = v.parent();
        putNonEmpty(j, "face", v.face());
        putNonEmpty(j, "edge", v.edge());
        putFlag(j, "rotated", v.rotated());
        putFlag(j, "showAngle", v.showAngle());
        putFlag(j, "free", v.freePlace());
    } else if (v.kind() == "detail") {
        j["parent"] = v.parent();
        j["center"] = vec2(v.center());
        if (v.centerBind()) j["centerBind"] = *v.centerBind();
        j["radius"] = v.radius();
    } else {
        j["parent"] = v.parent();
        j["direction"] = v.direction();
        putNonEmpty(j, "assignedLetter", v.assignedLetter());
    }
    if (v.kind() == "section" || v.kind() == "detail" || v.kind() == "auxiliary") putNonEmpty(j, "letter", v.letter());
    if (v.kind() == "auxiliary") putNonEmpty(j, "assignedLetter", v.assignedLetter());
    j["position"] = vec2(v.position());
    if (!v.localSections().empty()) {
        Json ls = Json::array();
        for (const auto& l : v.localSections()) {
            Json c = Json::array();
            for (const auto& q : l.contour()) c.push_back(vec2(q));
            Json e{{"contour", c}};
            if (l.offset() != 0) e["offset"] = l.offset();
            if (l.smooth()) e["smooth"] = true;
            if (!l.style().empty()) e["style"] = l.style();
            ls.push_back(e);
        }
        j["localSections"] = ls;
    }
    if (!v.clip().empty()) {
        Json c = Json::array();
        for (const auto& q : v.clip()) c.push_back(vec2(q));
        j["clip"] = c;
    }
    if (!v.half().empty()) {
        j["half"] = v.half();
        if (v.halfExtra() != 0) j["halfExtra"] = v.halfExtra();
    }
    if (!v.flatMarks().empty()) j["flatMarks"] = v.flatMarks();
    if (!v.quarters().empty()) {
        Json q = Json::object();
        for (const char* key : {"topLeft", "topRight", "bottomRight", "bottomLeft"})
            if (const auto it = v.quarters().find(key); it != v.quarters().end()) {
                Json e = Json::object();
                if (it->second != 0) e["offset"] = it->second;
                q[key] = e;
            }
        j["quarters"] = q;
    }
    if (!v.contourOf().empty()) j["contourOf"] = v.contourOf();
    putNonEmpty(j, "patternShow", v.patternShow());
    if (!v.breaks().empty()) {
        Json bs = Json::array();
        for (const auto& b : v.breaks()) {
            Json e{{"dir", b.dir()}, {"from", b.from()}, {"to", b.to()}};
            if (!b.style().empty()) e["style"] = b.style();
            bs.push_back(e);
        }
        j["breaks"] = bs;
    }
    putOpt(j, "scale", v.scale());
    putFlag(j, "hiddenLines", v.hiddenLines());
    putFlag(j, "tangentEdges", v.tangentEdges());
    putIfNot(j, "centerLines", v.centerLines(), true);
    putIfNot(j, "pmi", v.pmi(), true);
    putNonEmpty(j, "display", v.display());
    if (v.textures() && v.display() == "render") j["textures"] = true;
    putFlag(j, "flat", v.flat());
    putNonEmpty(j, "flatOverlay", v.flatOverlay());
    putFlag(j, "exploded", v.exploded());
    if (v.exploded()) putNonEmpty(j, "explodedView", v.explodedView());
    putFlag(j, "fullImage", v.fullImage());
    putFlag(j, "simplified", v.simplified());
    if (!v.omit().empty()) j["omit"] = v.omit();
    if (!v.environment().empty()) j["environment"] = v.environment();
    if (v.extreme()) j["extreme"] = Json{{"mate", v.extreme()->mate}, {"value", v.extreme()->value}};
    putFlag(j, "frameScheme", v.frameScheme());
    putFlag(j, "kinematicScheme", v.kinematicScheme());
    if (v.sections() && (v.kind() == "base" || v.kind() == "projected")) j["sections"] = *v.sections();
    putOpt(j, "cutThickness", v.cutThickness());
    putNonEmpty(j, "cutQuantity", v.cutQuantity());
    if (!v.cutItems().empty()) {
        Json items = Json::array();
        for (const auto& c : v.cutItems()) items.push_back(Json{{"key", c.key()}, {"position", vec2(c.position())}});
        j["cutItems"] = items;
    }
    if (v.cutAngle() != 0) j["cutAngle"] = v.cutAngle();
    return j;
}

DrawingView viewFromJson(const Json& j) {
    DrawingView v;
    getTo(j, "id", v.id());
    getTo(j, "name", v.name());
    v.kind() = j.value("kind", std::string("base"));
    if (j.contains("ref")) {
        v.refElement() = j["ref"]["element"].get<std::string>();
        if (j["ref"].contains("file")) v.refFile() = j["ref"]["file"].get<std::string>();
    }
    v.orientation() = j.value("orientation", std::string());
    v.parent() = j.value("parent", std::string());
    v.direction() = j.value("direction", std::string());
    if (j.contains("line"))
        for (size_t i = 0; i < 2; ++i) v.line()[i] = vec2(j["line"][i]);
    if (j.contains("path") && j["path"].is_array())
        for (const auto& q : j["path"]) v.path().push_back(vec2(q));
    if (v.path().size() >= 3) v.line() = {v.path()[0], v.path()[1]};
    v.lineBind() = getOpt<Json>(j, "lineBind");
    v.pathBind() = getOpt<Json>(j, "pathBind");
    v.flip() = j.value("flip", false);
    v.sectionOnly() = j.value("sectionOnly", false);
    v.noDesignation() = j.value("noDesignation", false);
    v.noRotate() = j.value("noRotate", false);
    v.noLetters() = j.value("noLetters", false);
    v.superimposed() = j.value("superimposed", false);
    v.overlay() = j.value("overlay", false);
    v.rotateHoles() = j.value("rotateHoles", false);
    v.posLabel() = j.value("posLabel", false);
    v.showAngle() = j.value("showAngle", false);
    v.letter() = j.value("letter", std::string());
    v.assignedLetter() = j.value("assignedLetter", std::string());
    if (j.contains("center")) v.center() = vec2(j["center"]);
    if (j.contains("centerBind")) v.centerBind() = j["centerBind"];
    v.radius() = j.value("radius", 0.0);
    if (j.contains("position")) v.position() = vec2(j["position"]);
    if (j.contains("localSections") && j["localSections"].is_array())
        for (const auto& e : j["localSections"]) {
            LocalSection l;
            if (e.contains("contour"))
                for (const auto& q : e["contour"]) l.contour().push_back(vec2(q));
            l.offset() = e.value("offset", 0.0);
            l.smooth() = e.value("smooth", false);
            l.style() = e.value("style", std::string());
            v.localSections().push_back(std::move(l));
        }
    v.face() = j.value("face", std::string());
    v.edge() = j.value("edge", std::string());
    v.rotated() = j.value("rotated", false);
    v.freePlace() = j.value("free", false);
    if (j.contains("clip") && j["clip"].is_array())
        for (const auto& q : j["clip"]) v.clip().push_back(vec2(q));
    v.half() = j.value("half", std::string());
    v.halfExtra() = j.value("halfExtra", 0.0);
    if (j.contains("flatMarks") && j["flatMarks"].is_array())
        for (const auto& f : j["flatMarks"])
            if (f.is_string()) v.flatMarks().push_back(f.get<std::string>());
    if (j.contains("quarters") && j["quarters"].is_object())
        for (const auto& [key, e] : j["quarters"].items()) v.quarters()[key] = e.is_object() ? e.value("offset", 0.0) : 0.0;
    if (j.contains("contourOf") && j["contourOf"].is_array())
        for (const auto& f : j["contourOf"])
            if (f.is_string()) v.contourOf().push_back(f.get<std::string>());
    v.patternShow() = j.value("patternShow", std::string());
    if (j.contains("breaks") && j["breaks"].is_array())
        for (const auto& e : j["breaks"]) {
            ViewBreak b;
            b.dir() = e.value("dir", std::string("x"));
            b.from() = e.value("from", 0.0);
            b.to() = e.value("to", 0.0);
            b.style() = e.value("style", std::string());
            v.breaks().push_back(std::move(b));
        }
    v.scale() = getOpt<std::string>(j, "scale");
    v.hiddenLines() = j.value("hiddenLines", false);
    v.tangentEdges() = j.value("tangentEdges", false);
    v.centerLines() = j.value("centerLines", true);
    v.pmi() = j.value("pmi", true);
    v.plane() = getOpt<Json>(j, "plane");
    v.normal() = getVec<3>(j, "normal");
    v.up() = getVec<3>(j, "up");
    v.display() = j.value("display", std::string());
    v.textures() = j.value("textures", false);
    v.flat() = j.value("flat", false);
    v.flatOverlay() = j.value("flatOverlay", std::string());
    v.exploded() = j.value("exploded", false);
    v.explodedView() = j.value("explodedView", std::string());
    v.fullImage() = j.value("fullImage", false);
    v.simplified() = j.value("simplified", false);
    if (j.contains("omit") && j["omit"].is_array()) v.omit() = j["omit"].get<std::vector<std::string>>();
    if (j.contains("environment") && j["environment"].is_array()) v.environment() = j["environment"].get<std::vector<std::string>>();
    if (j.contains("extreme") && j["extreme"].is_object())
        v.extreme() = DrawingView::Extreme{j["extreme"].value("mate", std::string()), j["extreme"].value("value", std::string())};
    v.frameScheme() = j.value("frameScheme", false);
    v.kinematicScheme() = j.value("kinematicScheme", false);
    if (j.contains("sections") && j["sections"].is_array()) v.sections() = j["sections"].get<std::vector<std::string>>();
    v.cutThickness() = getOpt<double>(j, "cutThickness");
    v.cutQuantity() = j.value("cutQuantity", std::string());
    if (j.contains("cutItems") && j["cutItems"].is_array())
        for (const auto& e : j["cutItems"])
            if (e.is_object() && e.contains("key") && e.contains("position")) {
                CutItem c;
                c.key() = e["key"].get<std::string>();
                c.position() = vec2(e["position"]);
                v.cutItems().push_back(std::move(c));
            }
    v.cutAngle() = j.value("cutAngle", 0.0);
    return v;
}

Json sheetTextToJson(const SheetText& t) {
    Json j = Json::object();
    j["id"] = t.id();
    j["position"] = vec2(t.position());
    j["text"] = t.text();
    j["height"] = t.height();
    putIfNot(j, "angle", t.angle(), 0.0);
    putNonEmpty(j, "font", t.font());
    if (!t.styles().empty()) j["styles"] = styleSpansToJson(t.styles());
    if (t.kerning()) j["kerning"] = true;
    if (t.styleFiles()) j["styleFiles"] = true;
    if (t.ligatures()) j["ligatures"] = true;
    if (t.boxWidth() > 0) j["boxWidth"] = t.boxWidth();
    if (t.boxHeight() > 0) j["boxHeight"] = t.boxHeight();
    size_t n = t.aligns().size();
    while (n > 0 && (t.aligns()[n - 1].empty() || t.aligns()[n - 1] == "left")) --n;
    if (n > 0) {
        Json a = Json::array();
        for (size_t i = 0; i < n; ++i) a.push_back(t.aligns()[i].empty() ? std::string("left") : t.aligns()[i]);
        j["aligns"] = a;
    }
    putNonEmpty(j, "anchor", t.anchor());
    if (t.frame()) j["frame"] = true;
    putNonEmpty(j, "view", t.view());
    if (t.target()) j["target"] = vec2(*t.target());
    return j;
}

SheetText sheetTextFromJson(const Json& j) {
    SheetText t;
    getTo(j, "id", t.id());
    if (j.contains("position")) t.position() = vec2(j["position"]);
    t.text() = j.value("text", std::string());
    t.height() = j.value("height", 5.0);
    t.angle() = j.value("angle", 0.0);
    t.font() = j.value("font", std::string());
    if (j.contains("styles")) t.styles() = styleSpansFromJson(j["styles"]);
    if (j.contains("kerning")) t.kerning() = j["kerning"].get<bool>();
    if (j.contains("styleFiles")) t.styleFiles() = j["styleFiles"].get<bool>();
    if (j.contains("ligatures")) t.ligatures() = j["ligatures"].get<bool>();
    t.boxWidth() = j.value("boxWidth", 0.0);
    t.boxHeight() = j.value("boxHeight", 0.0);
    if (j.contains("aligns") && j["aligns"].is_array())
        for (const auto& a : j["aligns"]) t.aligns().push_back(a.get<std::string>());
    t.anchor() = j.value("anchor", std::string());
    if (j.contains("frame")) t.frame() = j["frame"].get<bool>();
    t.view() = j.value("view", std::string());
    if (j.contains("target")) t.target() = vec2(j["target"]);
    return t;
}

Json sheetTableToJson(const SheetTable& t) {
    Json j = Json::object();
    j["id"] = t.id();
    j["position"] = vec2(t.position());
    putNonEmpty(j, "view", t.view());
    j["columns"] = t.columns();
    j["rows"] = t.rows();
    putIfNot(j, "height", t.height(), 3.5);
    putNonEmpty(j, "font", t.font());
    if (t.thinBorder()) j["border"] = "thin";
    if (t.mainGrid()) j["grid"] = "main";
    putNonEmpty(j, "bends", t.bends());
    putNonEmpty(j, "cutList", t.cutList());
    putNonEmpty(j, "weldList", t.weldList());
    putNonEmpty(j, "holes", t.holes());
    putNonEmpty(j, "holeOrigin", t.holeOrigin());
    Json cells = Json::array();
    for (const auto& c : t.cells()) {
        if (c.text.empty() && c.rowSpan <= 1 && c.colSpan <= 1) continue;
        Json cj = Json::object();
        cj["row"] = c.row;
        cj["col"] = c.col;
        putNonEmpty(cj, "text", c.text);
        if (!c.styles.empty()) cj["styles"] = styleSpansToJson(c.styles);
        putNonEmpty(cj, "align", c.align);
        if (c.rowSpan > 1) cj["rowSpan"] = c.rowSpan;
        if (c.colSpan > 1) cj["colSpan"] = c.colSpan;
        cells.push_back(std::move(cj));
    }
    if (!cells.empty()) j["cells"] = std::move(cells);
    return j;
}

SheetTable sheetTableFromJson(const Json& j) {
    SheetTable t;
    getTo(j, "id", t.id());
    if (j.contains("position")) t.position() = vec2(j["position"]);
    t.view() = j.value("view", std::string());
    if (j.contains("columns") && j["columns"].is_array()) t.columns() = j["columns"].get<std::vector<double>>();
    if (j.contains("rows") && j["rows"].is_array()) t.rows() = j["rows"].get<std::vector<double>>();
    t.height() = j.value("height", 3.5);
    t.font() = j.value("font", std::string());
    t.thinBorder() = j.value("border", std::string()) == "thin";
    t.mainGrid() = j.value("grid", std::string()) == "main";
    t.bends() = j.value("bends", std::string());
    t.cutList() = j.value("cutList", std::string());
    t.weldList() = j.value("weldList", std::string());
    t.holes() = j.value("holes", std::string());
    t.holeOrigin() = j.value("holeOrigin", std::string());
    if (j.contains("cells") && j["cells"].is_array())
        for (const auto& cj : j["cells"]) {
            SheetTableCell c;
            c.row = cj.value("row", 0);
            c.col = cj.value("col", 0);
            c.rowSpan = cj.value("rowSpan", 1);
            c.colSpan = cj.value("colSpan", 1);
            c.text = cj.value("text", std::string());
            if (cj.contains("styles")) c.styles = styleSpansFromJson(cj["styles"]);
            c.align = cj.value("align", std::string());
            t.cells().push_back(std::move(c));
        }
    return t;
}

Json sheetMarkToJson(const SheetMark& m) {
    Json j = Json::object();
    j["id"] = m.id;
    j["kind"] = m.kind;
    putNonEmpty(j, "view", m.view);
    putNonEmpty(j, "source", m.source);
    putVec(j, "position", m.position);
    putVec(j, "target", m.target);
    if (!m.group.empty()) j["group"] = m.group;
    if (!m.counts.empty()) j["counts"] = m.counts;
    putNonEmpty(j, "text", m.text);
    putFlag(j, "forbidden", m.forbidden);
    putNonEmpty(j, "direction", m.direction);
    putFlag(j, "local", m.local);
    putOpt(j, "def", m.def);
    return j;
}

SheetMark sheetMarkFromJson(const Json& j) {
    SheetMark m;
    getTo(j, "id", m.id);
    m.kind = j.value("kind", std::string("annotation"));
    m.view = j.value("view", std::string());
    m.source = j.value("source", std::string());
    m.position = getVec<2>(j, "position");
    m.target = getVec<2>(j, "target");
    if (j.contains("group") && j["group"].is_array())
        for (const auto& g : j["group"])
            if (g.is_string()) m.group.push_back(g.get<std::string>());
    if (j.contains("counts") && j["counts"].is_array())
        for (const auto& c : j["counts"])
            if (c.is_number()) m.counts.push_back(int(std::lround(c.get<double>())));
    m.text = j.value("text", std::string());
    m.forbidden = j.value("forbidden", false);
    m.direction = j.value("direction", std::string());
    m.local = j.value("local", false);
    m.def = getOpt<Json>(j, "def");
    return m;
}

Json constructionToJson(const SheetConstruction& c) {
    Json j = Json::object();
    j["id"] = c.id;
    j["kind"] = c.kind;
    j["view"] = c.view;
    Json ps = Json::array();
    for (const auto& p : c.points) {
        Json pj{{"xy", vec2(p.xy)}};
        if (!p.bind.empty()) {
            Json bj{{p.bind, p.name}};
            if (p.bind == "silhouette" || p.bind == "cut") bj["side"] = p.side;
            if (p.bind == "intersect") bj["intersect"] = Json::array({p.name, p.name2});
            putOpt(bj, "at", p.at);
            putOpt(bj, "angle", p.angle);
            pj["bind"] = bj;
        }
        ps.push_back(pj);
    }
    j["points"] = ps;
    putOpt(j, "radius", c.radius);
    putNonEmpty(j, "line", c.line);
    return j;
}

SheetConstruction constructionFromJson(const Json& j) {
    SheetConstruction c;
    getTo(j, "id", c.id);
    c.kind = j.value("kind", std::string("line"));
    c.view = j.value("view", std::string());
    getList(j, "points", c.points, [](const Json& pj) {
        ConstructionPoint p;
        if (pj.contains("xy")) p.xy = vec2(pj["xy"]);
        if (pj.contains("bind")) {
            const Json& bj = pj["bind"];
            for (const char* b : {"vertex", "center", "edge", "silhouette", "cut", "axis", "construction", "parallel", "perpendicular", "tangent"})
                if (bj.contains(b)) p.bind = b, p.name = bj[b].get<std::string>();
            if (bj.contains("intersect") && bj["intersect"].is_array() && bj["intersect"].size() == 2) {
                p.bind = "intersect";
                p.name = bj["intersect"][0].get<std::string>();
                p.name2 = bj["intersect"][1].get<std::string>();
            }
            p.at = getOpt<double>(bj, "at");
            p.angle = getOpt<double>(bj, "angle");
            p.side = bj.value("side", 0);
        }
        return p;
    });
    c.radius = getOpt<double>(j, "radius");
    c.line = j.value("line", std::string());
    return c;
}

namespace {
bool designationLike(const std::string& t) {
    size_t i = 0;
    if (t.empty() || t[0] < 'A' || t[0] > 'Z') return false;
    for (i = 1; i < t.size() && i <= 3 && ((t[i] >= 'A' && t[i] <= 'Z') || (t[i] >= 'a' && t[i] <= 'z')); ++i) {}
    return i < t.size() && t[i] >= '0' && t[i] <= '9';
}
std::string sourceParam(const std::optional<Json>& src) {
    return src && src->is_object() && src->contains("param") && (*src)["param"].is_string() ? (*src)["param"].get<std::string>() : std::string();
}
}

ModelTextForm modelTextFormOf(const SheetDimension& a) {
    static const std::string times = "\xC3\x97", chamfer = "\xC3\x97" "45\xC2\xB0";
    const std::string param = sourceParam(a.source);
    if ((a.kind == "diameter" || a.kind == "linear") && a.prefix && a.prefix->empty() && a.text && designationLike(*a.text) && !a.suffix &&
        a.refs.size() == 1 && a.refs[0].kind == "edge")
        return ModelTextForm::Thread;
    if (a.kind == "linear" && a.prefix && !a.text && !a.suffix && param.rfind("directions.", 0) == 0 && param.size() > 8 &&
        param.compare(param.size() - 8, 8, ".spacing") == 0) {
        const std::string& p = *a.prefix;
        if (p.size() > times.size() && p.compare(p.size() - times.size(), times.size(), times) == 0 &&
            std::all_of(p.begin(), p.end() - long(times.size()), [](char ch) { return ch >= '0' && ch <= '9'; }))
            return ModelTextForm::Pattern;
    }
    if (a.kind == "linear" && !a.prefix && !a.text && a.suffix && *a.suffix == chamfer && param == "distance") return ModelTextForm::Chamfer;
    return ModelTextForm::None;
}

Json dimensionToJson(const SheetDimension& a) {
    Json j = Json::object();
    j["id"] = a.id;
    j["kind"] = a.kind;
    const bool group = a.kind == "baseline" || a.kind == "chain" || a.kind == "ordinate";
    if (a.kind == "linear" || group) j["orientation"] = a.orientation;
    j["view"] = a.view;
    Json refs = Json::array();
    for (const auto& r : a.refs) {
        Json rj{{r.kind, r.name}};
        if (r.kind == "intersect") rj["intersect"] = Json::array({r.name, r.name2});
        putIfNot(rj, "side", r.side, 0);
        putNonEmpty(rj, "arc", r.arc);
        putOpt(rj, "at", r.at);
        refs.push_back(rj);
    }
    j["refs"] = refs;
    j["offset"] = a.offset;
    if (a.kind != "linear" && a.kind != "arcLength" && !group) j["angle"] = a.angle;
    putVec(j, "sector", a.sector);
    putOpt(j, "prefix", a.prefix);
    putOpt(j, "text", a.text);
    putOpt(j, "suffix", a.suffix);
    putOpt(j, "tolerance", a.tolerance);
    putFlag(j, "break", a.brk);
    putOpt(j, "fit", a.fit);
    putOpt(j, "source", a.source);
    putFlag(j, "exact", a.exact);
    putFlag(j, "bisector", a.bisector);
    putFlag(j, "shelf", a.shelf);
    putFlag(j, "reference", a.reference);
    putOpt(j, "arrows", a.arrows);
    putOpt(j, "terminator", a.terminator);
    putOpt(j, "place", a.place);
    putOpt(j, "textShift", a.textShift);
    putFlag(j, "plainSteps", a.plainSteps);
    putFlag(j, "jog", a.jog);
    putFlag(j, "stagger", a.stagger);
    putFlag(j, "commonShelf", a.commonShelf);
    putOpt(j, "holeSign", a.holeSign);
    putFlag(j, "referenceTolerance", a.referenceTolerance);
    putFlag(j, "notToScale", a.notToScale);
    if (a.limit) j["limit"] = *a.limit;
    if (a.sign) j["sign"] = *a.sign;
    if (modelTextFormOf(a) != ModelTextForm::None) j["keepText"] = true;
    return j;
}

SheetDimension dimensionFromJson(const Json& j) {
    SheetDimension a;
    getTo(j, "id", a.id);
    a.kind = j.value("kind", std::string("linear"));
    a.orientation = j.value("orientation", std::string());
    a.view = j.value("view", std::string());
    getList(j, "refs", a.refs, [](const Json& r) {
        DimensionRef dr;
        dr.kind = r.contains("vertex") ? "vertex" : r.contains("silhouette") ? "silhouette" : r.contains("cut") ? "cut"
                : r.contains("axis") ? "axis" : r.contains("center") ? "center" : r.contains("construction") ? "construction"
                : r.contains("bend") ? "bend" : r.contains("intersect") ? "intersect" : r.contains("gear") ? "gear" : "edge";
        if (dr.kind == "intersect") {
            dr.name = r["intersect"][0].get<std::string>();
            dr.name2 = r["intersect"][1].get<std::string>();
        } else {
            dr.name = r[dr.kind].get<std::string>();
        }
        dr.side = r.value("side", 0);
        dr.arc = r.value("arc", std::string());
        dr.at = getOpt<double>(r, "at");
        return dr;
    });
    if (a.kind != "linear" && a.kind != "baseline" && a.kind != "chain" && a.kind != "ordinate")
        for (auto& r : a.refs) r.arc.clear();
    a.offset = j.value("offset", 0.0);
    a.angle = j.value("angle", 0.0);
    if (j.contains("sector") && j["sector"].is_array() && j["sector"].size() == 2)
        a.sector = std::array<int, 2>{j["sector"][0].get<int>() < 0 ? -1 : 1, j["sector"][1].get<int>() < 0 ? -1 : 1};
    a.prefix = getOpt<std::string>(j, "prefix");
    a.text = getOpt<std::string>(j, "text");
    a.suffix = getOpt<std::string>(j, "suffix");
    a.tolerance = getOpt<std::string>(j, "tolerance");
    a.brk = j.value("break", false);
    a.exact = j.value("exact", false);
    a.bisector = j.value("bisector", false);
    a.shelf = j.value("shelf", false);
    a.reference = j.value("reference", false);
    a.arrows = getOpt<std::string>(j, "arrows");
    a.terminator = getOpt<std::string>(j, "terminator");
    a.place = getOpt<std::string>(j, "place");
    a.textShift = getOpt<double>(j, "textShift");
    a.plainSteps = j.value("plainSteps", false);
    a.jog = j.value("jog", false);
    a.stagger = j.value("stagger", false);
    a.commonShelf = j.value("commonShelf", false);
    a.holeSign = getOpt<std::string>(j, "holeSign");
    a.referenceTolerance = j.value("referenceTolerance", false);
    a.notToScale = j.value("notToScale", false);
    if (j.contains("limit")) a.limit = j["limit"].get<std::string>();
    if (j.contains("sign")) a.sign = j["sign"].get<std::string>();
    a.fit = getOpt<Json>(j, "fit");
    a.source = getOpt<Json>(j, "source");
    return a;
}

Json sheetToJson(const Sheet& s) {
    Json j = Json::object();
    j["id"] = s.id();
    j["name"] = s.name();
    j["format"] = s.format();
    j["orientation"] = s.orientation();
    j["scale"] = s.scale();
    putFlag(j, "scaleManual", s.scaleManual());
    if (s.cutSize()) j["cutSize"] = Json::array({(*s.cutSize())[0], (*s.cutSize())[1]});
    if (!s.titleBlock().empty()) {
        Json tb = Json::object();
        for (const auto& [k, v] : s.titleBlock()) tb[k] = v;
        j["titleBlock"] = tb;
    }
    putList(j, "views", s.views(), viewToJson);
    putList(j, "dimensions", s.dimensions(), dimensionToJson);
    putList(j, "texts", s.texts(), sheetTextToJson);
    putList(j, "marks", s.marks(), sheetMarkToJson);
    putList(j, "constructions", s.constructions(), constructionToJson);
    putList(j, "tables", s.tables(), sheetTableToJson);
    return j;
}

Sheet sheetFromJson(const Json& j) {
    Sheet s;
    getTo(j, "id", s.id());
    getTo(j, "name", s.name());
    s.format() = j.value("format", std::string("A3"));
    s.orientation() = j.value("orientation", std::string("landscape"));
    s.scale() = j.value("scale", std::string("1:1"));
    s.scaleManual() = j.value("scaleManual", false);
    if (const auto it = j.find("cutSize"); it != j.end() && it->is_array() && it->size() == 2)
        s.cutSize() = std::array<double, 2>{(*it)[0].get<double>(), (*it)[1].get<double>()};
    if (j.contains("titleBlock"))
        for (const auto& [k, v] : j["titleBlock"].items()) s.titleBlock()[k] = v.get<std::string>();
    getList(j, "views", s.views(), viewFromJson);
    getList(j, "dimensions", s.dimensions(), dimensionFromJson);
    getList(j, "texts", s.texts(), sheetTextFromJson);
    getList(j, "marks", s.marks(), sheetMarkFromJson);
    getList(j, "constructions", s.constructions(), constructionFromJson);
    getList(j, "tables", s.tables(), sheetTableFromJson);
    return s;
}

Json featureToJson(const Feature& f) {
    Json j = Json::object();
    j["id"] = f.id();
    j["type"] = featureTypeName(f.type());
    j["name"] = f.name();
    j["suppressed"] = f.suppressed();
    if (!f.suppressedBy().empty()) j["suppressedBy"] = f.suppressedBy();
    if (const auto* s = f.sketchData()) {
        if (s->plane.frame) {
            const auto& f = *s->plane.frame;
            j["plane"] = Json{{"frame", {{"origin", {f[0], f[1], f[2]}}, {"x", {f[3], f[4], f[5]}}, {"y", {f[6], f[7], f[8]}}}}};
            if (s->plane.sheetFlat) j["plane"]["sheetFlat"] = true;
        } else {
            j["plane"] = s->plane.sheetFlat     ? Json{{"sheetFlat", true}}
                         : s->plane.onCsys()    ? Json{{"csys", s->plane.csys}, {"plane", s->plane.csysPlane}}
                         : s->plane.onFeature() ? Json{{"feature", s->plane.feature}}
                         : s->plane.onFace()  ? Json{{"face", s->plane.face}}
                                              : Json{{"datum", s->plane.datum}};
        }
        Json ents = Json::array(), cons = Json::array();
        for (const auto& e : s->entities) ents.push_back(entityToJson(e));
        for (const auto& c : s->constraints) cons.push_back(constraintToJson(c));
        j["entities"] = ents;
        j["constraints"] = cons;
        if (!s->groups.empty()) {
            Json gs = Json::array();
            for (const auto& g : s->groups) gs.push_back(groupToJson(g));
            j["groups"] = gs;
        }
        if (!s->weakAnchors.empty()) j["weakAnchors"] = s->weakAnchors;
        if (!s->weakChains.empty()) j["weakChains"] = s->weakChains;
        if (const auto& u = s->underlay) {
            Json ju{{"image", base64Encode(u->bytes)}, {"mime", u->mime}, {"origin", Json::array({u->x, u->y})},
                    {"width", u->width}, {"opacity", u->opacity}};
            if (!u->visible) ju["visible"] = false;
            j["underlay"] = std::move(ju);
        }
    } else if (const auto* x = f.extrude()) {
        j["sketch"] = x->sketch();
        j["profiles"] = profilesToJson(x->profiles());
        j["direction"] = x->reverse() ? "reverse" : "normal";
        Json end = Json::object();
        end["type"] = x->endType();
        if (x->endType() == "blind" || x->endType() == "symmetric") end["depth"] = x->depth();
        if (x->endType() == "upTo") {
            end["to"] = x->upTo();
            if (!x->upToOffset().empty()) end["offset"] = x->upToOffset();
        }
        j["end"] = end;
        j["operation"] = x->operation();
        if (x->targets().empty()) j["targets"] = "all";
        else j["targets"] = x->targets();
        if (!x->tabLeft().empty() || !x->tabRight().empty()) {
            Json tab = Json::object();
            if (!x->tabLeft().empty()) tab["left"] = x->tabLeft();
            if (!x->tabRight().empty()) tab["right"] = x->tabRight();
            j["tab"] = tab;
        }
        if (!x->sheetCut().empty()) j["sheetCut"] = x->sheetCut();
        if (!x->thinThickness().empty()) {
            Json thin = {{"thickness", x->thinThickness()}};
            if (!x->thinSide().empty()) thin["side"] = x->thinSide();
            j["thin"] = thin;
        }
        if (!x->startFrom().is_null() || !x->startOffset().empty()) {
            Json start = Json::object();
            if (!x->startFrom().is_null()) start["from"] = x->startFrom();
            if (!x->startOffset().empty()) start["offset"] = x->startOffset();
            j["start"] = start;
        }
        if (!x->end2Type().empty()) {
            Json e2 = {{"type", x->end2Type()}};
            if (x->end2Type() == "blind") e2["depth"] = x->end2Depth();
            if (x->end2Type() == "upTo") {
                e2["to"] = x->end2UpTo();
                if (!x->end2Offset().empty()) e2["offset"] = x->end2Offset();
            }
            j["end2"] = e2;
        }
        if (!x->draftAngle().empty()) {
            Json dr = {{"angle", x->draftAngle()}};
            if (x->draftOutward()) dr["outward"] = true;
            j["draft"] = dr;
        }
        if (!x->draft2Angle().empty()) {
            Json dr = {{"angle", x->draft2Angle()}};
            if (x->draft2Outward()) dr["outward"] = true;
            j["draft2"] = dr;
        }
    } else if (const auto* r = f.revolve()) {
        j["sketch"] = r->sketch();
        j["profiles"] = profilesToJson(r->profiles());
        j["axis"] = revolveAxisJson(*r);
        Json angle = Json::object();
        angle["type"] = r->angleType();
        if (r->angleType() != "full") angle["value"] = r->angleValue();
        if (r->angleType() == "angle" && !r->angleValue2().empty()) angle["value2"] = r->angleValue2();
        j["angle"] = angle;
        if (r->reverse()) j["reverse"] = true;
        j["operation"] = r->operation();
        if (r->targets().empty()) j["targets"] = "all";
        else j["targets"] = r->targets();
        if (!r->thinThickness().empty()) {
            Json thin = {{"thickness", r->thinThickness()}};
            if (!r->thinSide().empty()) thin["side"] = r->thinSide();
            j["thin"] = thin;
        }
    } else if (const auto* e = f.edgeFeature()) {
        j["edges"] = e->edges();
        if (!e->faces().empty()) j["faces"] = e->faces();
        if (!e->excludeEdges().empty()) j["excludeEdges"] = e->excludeEdges();
        j[f.type() == FeatureType::Fillet ? "radius" : "distance"] = e->size();
        if (!e->mode().empty()) {
            j["mode"] = e->mode();
            j[e->mode() == "distanceAngle" ? "angle" : "distance2"] = e->size2();
            if (e->flip()) j["flip"] = true;
        }
        if (!e->variable().empty()) {
            Json var = Json::array();
            for (const auto& v : e->variable()) {
                Json pts = Json::array();
                for (const auto& p : v.points) pts.push_back({{"at", p.at}, {"radius", p.radius}});
                var.push_back({{"edge", v.edge}, {"points", pts}});
            }
            j["variable"] = var;
            if (!e->transition().empty()) j["transition"] = e->transition();
        }
        if (e->autoRound()) j["auto"] = true;
        if (!e->reduce() && f.type() == FeatureType::Fillet) j["reduce"] = false;
        if (!e->side1().empty()) j["side1"] = e->side1();
        if (!e->side2().empty()) j["side2"] = e->side2();
        if (!e->middle().empty()) j["middle"] = e->middle();
    } else if (const auto* g = f.refGeom()) {
        for (auto it = g->def().begin(); it != g->def().end(); ++it) j[it.key()] = it.value();
    } else if (const auto* p = f.pattern()) {
        for (auto it = p->def().begin(); it != p->def().end(); ++it) j[it.key()] = it.value();
        if (f.type() == FeatureType::SheetMetal && !j.contains("neighbourTrim")) j["neighbourTrim"] = Json{{"enabled", false}};
    }
    if (f.tolerances() && !f.tolerances()->empty()) j["tolerances"] = *f.tolerances();
    if (f.refHints() && !f.refHints()->empty()) j["refHints"] = *f.refHints();
    return j;
}

Json elementToJson(const Element& e);

Json documentToJson(const Document& d) {
    Json j = Json::object();
    j["format"] = "construe-document";
    j["schemaVersion"] = CURRENT_SCHEMA_VERSION;
    if (d.schemaRevision() > 0) j["schemaRevision"] = d.schemaRevision();
    if (d.savedBy()) j["savedBy"] = Json{{"app", d.savedBy()->app}, {"version", d.savedBy()->version}};
    j["units"] = Json{{"length", d.lengthUnit()}, {"angle", d.angleUnit()}};
    if (d.sketchGridStep()) j["sketchGrid"] = Json{{"step", *d.sketchGridStep()}};
    j["counters"] = Json{{"element", d.counters().element},
                         {"feature", d.counters().feature},
                         {"entity", d.counters().entity},
                         {"constraint", d.counters().constraint},
                         {"variable", d.counters().variable}};
    Json& c = j["counters"];
    putIfNot(c, "instance", d.counters().instance, 1);
    putIfNot(c, "mate", d.counters().mate, 1);
    putIfNot(c, "sheet", d.counters().sheet, 1);
    putIfNot(c, "view", d.counters().view, 1);
    putIfNot(c, "annotation", d.counters().annotation, 1);
    putIfNot(c, "dimension", d.counters().dimension, 1);
    putIfNot(c, "group", d.counters().group, 1);
    putIfNot(c, "table", d.counters().table, 1);
    putIfNot(c, "weld", d.counters().weld, 1);
    putIfNot(c, "pattern", d.counters().pattern, 1);
    putIfNot(c, "text", d.counters().text, 1);
    putIfNot(c, "mark", d.counters().mark, 1);
    putIfNot(c, "construction", d.counters().construction, 1);
    putIfNot(c, "sheetTable", d.counters().sheetTable, 1);
    putIfNot(c, "elementGroup", d.counters().elementGroup, 1);
    putIfNot(c, "explodedView", d.counters().explodedView, 1);
    putIfNot(c, "study", d.counters().study, 1);
    putIfNot(c, "motion", d.counters().motion, 1);
    Json vars = Json::array();
    for (const auto& v : d.variables()) {
        Json jv = Json::object();
        jv["id"] = v.id;
        jv["name"] = v.name;
        putIfNot(jv, "type", v.type, "float");
        jv["expr"] = v.expr;
        if (!v.values.empty()) jv["values"] = Json(v.values);
        if (v.textValues) jv["valueType"] = "string";
        if (!v.params.empty()) jv["params"] = Json(v.params);
        putOpt(jv, "comment", v.comment);
        vars.push_back(jv);
    }
    j["variables"] = vars;
    if (!d.variantTables().empty()) {
        Json ts = Json::array();
        for (const auto& t : d.variantTables()) {
            Json rows = Json::array();
            for (const auto& r : t.variants) rows.push_back(Json{{"name", r.name}, {"values", Json(r.values)}});
            ts.push_back(Json{{"id", t.id}, {"name", t.name}, {"columns", Json(t.columns)}, {"variants", rows}, {"active", t.active}});
        }
        j["variantTables"] = ts;
    }
    if (!d.elementGroups().empty()) {
        Json gs = Json::array();
        for (const auto& g : d.elementGroups()) gs.push_back(Json{{"id", g.id}, {"name", g.name}});
        j["elementGroups"] = gs;
    }
    Json els = Json::array();
    for (const auto& e : d.elements()) els.push_back(elementToJson(e));
    j["elements"] = els;
    if (!d.libraryParts().empty()) {
        Json ls = Json::array();
        for (const auto& lp : d.libraryParts()) {
            Json jl{{"id", lp.id}, {"package", lp.package}, {"fingerprint", lp.fingerprint}, {"title", lp.title},
                    {"standard", lp.standard}, {"designation", lp.designation}, {"sizesTable", lp.sizesTable}};
            putList(jl, "designations", lp.designations,
                    [](const LibraryPart::Designation& x) {
                        Json o{{"standard", x.standard}, {"designation", x.designation}};
                        if (!x.rows.empty()) o["rows"] = x.rows;
                        return o;
                    });
            if (lp.version > 0) jl["version"] = lp.version;
            if (!lp.titles.empty()) jl["titles"] = Json(lp.titles);
            if (!lp.kind.empty()) jl["kind"] = lp.kind;
            if (!lp.profile.is_null()) jl["profile"] = lp.profile;
            if (lp.noSection) jl["noSection"] = *lp.noSection;
            putFlag(jl, "kit", lp.kit);
            if (!lp.placeDiameter.variable.empty())
                jl["placeDiameter"] = Json{{"variable", lp.placeDiameter.variable}, {"min", lp.placeDiameter.min}, {"max", lp.placeDiameter.max}};
            jl["document"] = lp.document ? documentToJson(*lp.document) : Json::object();
            ls.push_back(std::move(jl));
        }
        j["libraryParts"] = ls;
    }
    if (!d.solutions().empty()) {
        Json ss = Json::array();
        for (const auto& sc : d.solutions()) {
            Json ts = Json::array();
            for (const auto& t : sc.tables) {
                Json rows = Json::array();
                for (const auto& r : t.rows) rows.push_back(Json{{"name", r.name}, {"values", Json(r.values)}});
                ts.push_back(Json{{"id", t.id}, {"columns", Json(t.columns)}, {"rows", rows}});
            }
            Json js{{"id", sc.id}, {"package", sc.package}, {"fingerprint", sc.fingerprint}, {"title", sc.title}, {"definition", sc.definition}};
            if (!ts.empty()) js["tables"] = ts;
            ss.push_back(js);
        }
        j["solutions"] = ss;
    }
    if (!d.images().empty()) {
        const std::vector<std::string> used = referencedImages(d);
        Json is = Json::array();
        for (const auto& im : d.images())
            if (std::binary_search(used.begin(), used.end(), im.id))
                is.push_back(Json{{"id", im.id}, {"data", base64Encode(im.data)}, {"width", im.width}, {"height", im.height},
                                  {"name", im.name}, {"source", im.source}, {"license", im.license}});
        if (!is.empty()) j["images"] = is;
    }
    if (d.activeIndex() > 0) j["activeElement"] = d.activeElement();
    putOpt(j, "geometryCache", d.geometryCache());
    return j;
}

void putChanges(Json& je, const std::vector<DocumentChange>& cs) {
    putList(je, "changes", cs, [](const DocumentChange& c) {
        Json j{{"number", c.number}};
        putNonEmpty(j, "sheet", c.sheet);
        putNonEmpty(j, "document", c.document);
        putNonEmpty(j, "date", c.date);
        putNonEmpty(j, "zone", c.zone);
        putNonEmpty(j, "changed", c.changed);
        putNonEmpty(j, "replaced", c.replaced);
        putNonEmpty(j, "added", c.added);
        putNonEmpty(j, "cancelled", c.cancelled);
        putNonEmpty(j, "total", c.total);
        putNonEmpty(j, "incoming", c.incoming);
        putNonEmpty(j, "description", c.description);
        putNonEmpty(j, "approver", c.approver);
        return j;
    });
}
std::vector<DocumentChange> changesFromJson(const Json& je) {
    std::vector<DocumentChange> out;
    getList(je, "changes", out, [](const Json& j) {
        DocumentChange c;
        c.number = j.value("number", std::string());
        c.sheet = j.value("sheet", std::string());
        c.document = j.value("document", std::string());
        c.date = j.value("date", std::string());
        c.zone = j.value("zone", std::string());
        c.changed = j.value("changed", std::string());
        c.replaced = j.value("replaced", std::string());
        c.added = j.value("added", std::string());
        c.cancelled = j.value("cancelled", std::string());
        c.total = j.value("total", std::string());
        c.incoming = j.value("incoming", std::string());
        c.description = j.value("description", std::string());
        c.approver = j.value("approver", std::string());
        return c;
    });
    return out;
}

void putReplacements(Json& je, const Element& e) {
    if (e.replacements().empty()) return;
    Json a = Json::array();
    for (const auto& r : e.replacements()) {
        Json names = Json::object();
        for (const auto& [from, to] : r.names) names[from] = to;
        a.push_back({{"element", r.element}, {"names", names}});
    }
    je["replacements"] = a;
}

void putTreeFields(Json& je, const Element& e) {
    if (!e.visibility().empty()) {
        Json v = Json::object();
        for (const auto& [id, shown] : e.visibility()) v[id] = shown;
        je["visibility"] = v;
    }
    putList(je, "folders", e.folders(), [](const TreeFolder& f) {
        Json j{{"id", f.id}, {"name", f.name}};
        putFlag(j, "collapsed", f.collapsed);
        j["members"] = f.members;
        return j;
    });
}

Json elementToJson(const Element& e) {
    {
        Json je = Json::object();
        je["id"] = e.id();
        je["kind"] = e.kind();
        je["name"] = e.name();
        putNonEmpty(je, "group", e.group());
        putFlag(je, "nameManual", e.isDrawing() && e.nameManual());
        putOpt(je, "designation", e.designation());
        if (e.isDrawing()) {
            putOpt(je, "standard", e.standard());
            putOpt(je, "projection", e.projection());
            putFlag(je, "sameWelds", e.sameWelds());
            putFlag(je, "weldStandardInNotes", e.weldStandardInNotes());
            putFlag(je, "weldMassInNotes", e.weldMassInNotes());
            putFlag(je, "zones", e.zones());
            putFlag(je, "hatchNarrow", e.hatchNarrow());
            putFlag(je, "hatchEdges", e.hatchEdges());
            putFlag(je, "weldedSeparate", e.weldedSeparate());
            putFlag(je, "cutSubassemblies", e.cutSubassemblies());
            putFlag(je, "bearingsFull", e.bearingsFull());
            putFlag(je, "weldsInNotes", e.weldsInNotes());
            putFlag(je, "threadToStop", e.threadToStop());
            putFlag(je, "weldsUnnumbered", e.weldsUnnumbered());
            putChanges(je, e.changes());
            if (!e.binding()) je["binding"] = false;
            putList(je, "dismissedMarks", e.dismissedMarks(), [](const DismissedMark& dm) {
                Json dj{{"kind", dm.kind}, {"model", dm.model}};
                putNonEmpty(dj, "source", dm.source);
                return dj;
            });
            Json ss = Json::array();
            for (const auto& sh : e.sheets()) ss.push_back(sheetToJson(sh));
            je["sheets"] = ss;
            return je;
        }
        if (e.isMachining()) {
            if (e.machining())
                for (auto it = e.machining()->begin(); it != e.machining()->end(); ++it) je[it.key()] = it.value();
            return je;
        }
        if (e.isSpecification()) {
            je["assembly"] = Json{{"element", e.specAssembly()}};
            if (!e.specTitleBlock().empty()) {
                Json tb = Json::object();
                for (const auto& [k, v] : e.specTitleBlock()) tb[k] = v;
                je["titleBlock"] = tb;
            }
            if (!e.specRows().empty()) je["rows"] = Json(e.specRows());
            if (!e.specExtraRows().empty()) je["extraRows"] = Json(e.specExtraRows());
            if (!e.specLanguage().empty()) je["language"] = e.specLanguage();
            if (e.specChangeLog()) je["changeLog"] = true;
            putOpt(je, "standard", e.standard());
            putChanges(je, e.changes());
            return je;
        }
        if (e.isAssembly()) {
            Json is = Json::array();
            for (const auto& in : e.instances()) {
                Json ji = Json::object();
                ji["id"] = in.id();
                ji["name"] = in.name();
                if (isLibraryRef(in.refFile()))
                    ji["ref"] = Json{{"library", in.refFile().substr(std::char_traits<char>::length(LIBRARY_REF_PREFIX))}, {"element", in.refElement()}};
                else
                    ji["ref"] = in.refFile().empty() ? Json{{"element", in.refElement()}} : Json{{"file", in.refFile()}, {"element", in.refElement()}};
                ji["position"] = vec(in.position());
                ji["rotation"] = vec(in.rotation());
                putFlag(ji, "fixed", in.fixed());
                putFlag(ji, "suppressed", in.suppressed());
                putFlag(ji, "hidden", in.hidden());
                putFlag(ji, "transparent", in.transparent());
                putOpt(ji, "color", in.color());
                if (in.appearance()) ji["appearance"] = *in.appearance();
                if (in.flex()) ji["flex"] = *in.flex();
                putList(ji, "variantRows", in.variantRows(), [](const Instance::VariantRow& r) {
                    Json j{{"table", r.table}, {"row", r.row}};
                    if (!r.variable.empty()) j["variable"] = r.variable;
                    return j;
                });
                putList(ji, "overrides", in.overrides(),
                        [](const Instance::Override& o) { return Json{{"variable", o.variable}, {"expr", o.expr}}; });
                if (!in.libraryStandard().empty()) ji["libraryStandard"] = in.libraryStandard();
                if (in.followCuts()) ji["followCuts"] = true;
                if (!in.cutPlaces().empty()) {
                    Json cp = Json::object();
                    for (const auto& [k, v] : in.cutPlaces()) cp[k] = v;
                    ji["cutPlaces"] = cp;
                }
                putList(ji, "form", in.form(), [](const Instance::FormPlacement& f) {
                    return Json{{"path", f.path}, {"position", vec(f.position)}, {"rotation", vec(f.rotation)}};
                });
                putFlag(ji, "flexible", in.flexible());
                is.push_back(ji);
            }
            je["instances"] = is;
            putList(je, "features", e.features(), [](const FeaturePtr& f) { return featureToJson(*f); });
            putList(je, "sections", e.sections(), sectionToJson);
            putList(je, "mates", e.mates(), mateToJson);
            putList(je, "welds", e.welds(), canonicalWeld);
            if (!e.annotations().empty()) je["annotations"] = Json(e.annotations());
            putList(je, "patterns", e.patterns(), instancePatternToJson);
            putList(je, "studies", e.studies(), [](const Json& s) { return s; });
            putList(je, "motions", e.motions(), motionStudyToJson);
            putList(je, "explodedViews", e.explodedViews(), [&](const Exploded& v) {
                Json x = Json::object();
                x["id"] = v.id();
                x["name"] = v.name();
                putFlag(x, "active", v.active());
                if (v.placements()) {
                    Json pl = Json::array();
                    for (const auto& p : *v.placements())
                        pl.push_back(Json{{"instance", p.instance}, {"position", vec(p.position)}, {"rotation", vec(p.rotation)}});
                    x["placements"] = pl;
                }
                putNonEmpty(x, "suppressedMates", v.suppressedMates());
                putOpt(x, "knownMates", v.knownMates());
                putFlag(x, "lines", v.lines());
                putList(x, "linePoints", v.linePoints(), [&](const ExplodeLinePoints& l) {
                    Json pts = Json::array();
                    for (const auto& q : l.points) pts.push_back(vec(q));
                    return Json{{"instance", l.instance}, {"points", pts}};
                });
                return x;
            });
            if (e.rollback().kind == Rollback::Kind::Start) je["rollback"] = "start";
            else if (e.rollback().kind == Rollback::Kind::After) je["rollback"] = e.rollback().feature;
            if (e.generated()) je["generated"] = *e.generated();
            putList(je, "instanceAppearances", e.instanceAppearances(),
                    [](const auto& x) { return Json{{"path", x.first}, {"appearance", x.second}}; });
            if (e.origin()) je["origin"] = *e.origin();
            putReplacements(je, e);
            putTreeFields(je, e);
            return je;
        }
        putFlag(je, "transparent", e.transparent());
        putFlag(je, "noSection", e.noSection());
        putOpt(je, "sheetMetal", e.sheetMetal());
        if (e.material()) je["material"] = canonicalMaterial(*e.material());
        if (e.elastic()) je["elastic"] = *e.elastic();
        if (e.sheetStock()) je["sheetStock"] = *e.sheetStock();
        putOpt(je, "color", e.color());
        putList(je, "faceColors", e.faceColors(), [](const auto& fc) { return Json{{"face", fc.first}, {"color", fc.second}}; });
        if (e.appearance()) je["appearance"] = *e.appearance();
        putList(je, "bodyAppearances", e.bodyAppearances(), [](const auto& x) { return Json{{"body", x.first}, {"appearance", x.second}}; });
        putList(je, "faceAppearances", e.faceAppearances(), [](const auto& x) { return Json{{"face", x.first}, {"appearance", x.second}}; });
        switch (e.rollback().kind) {
            case Rollback::Kind::End: je["rollback"] = nullptr; break;
            case Rollback::Kind::Start: je["rollback"] = "start"; break;
            case Rollback::Kind::After: je["rollback"] = e.rollback().feature; break;
        }
        Json fs = Json::array();
        for (const auto& f : e.features()) fs.push_back(featureToJson(*f));
        je["features"] = fs;
        putList(je, "sections", e.sections(), sectionToJson);
        putList(je, "annotations", e.annotations(), [](const Json& a) { return a; });
        putList(je, "studies", e.studies(), [](const Json& s) { return s; });
        if (e.restRoughness()) je["restRoughness"] = canonicalRestRoughness(*e.restRoughness());
        if (e.generalTolerances()) je["generalTolerances"] = canonicalGeneralTolerances(*e.generalTolerances());
        if (e.context()) {
            Json jc = Json{{"assembly", e.context()->assembly()}, {"instance", e.context()->instance()}};
            if (e.context()->frozen()) {
                Json fz = Json::array();
                for (const auto& fi : *e.context()->frozen()) {
                    Json jf{{"instance", fi.instance}, {"position", vec(fi.position)}, {"rotation", vec(fi.rotation)}, {"element", fi.element}};
                    putList(jf, "variantRows", fi.variantRows,
                            [](const Instance::VariantRow& r) { return Json{{"table", r.table}, {"row", r.row}}; });
                    putList(jf, "overrides", fi.overrides,
                            [](const Instance::Override& o) { return Json{{"variable", o.variable}, {"expr", o.expr}}; });
                    fz.push_back(std::move(jf));
                }
                jc["frozen"] = fz;
            }
            if (e.context()->detached()) jc["detached"] = true;
            je["context"] = jc;
        }
        if (e.generatedBy()) je["generatedBy"] = *e.generatedBy();
        if (e.mirrorOf()) je["mirrorOf"] = *e.mirrorOf();
        if (e.origin()) je["origin"] = *e.origin();
        putReplacements(je, e);
        putTreeFields(je, e);
        return je;
    }
}

}

SheetText sheetTextFromJsonValue(const Json& j) { return json_io::sheetTextFromJson(j); }
SheetMark sheetMarkFromJsonValue(const Json& j) { return json_io::sheetMarkFromJson(j); }
SheetConstruction sheetConstructionFromJsonValue(const Json& j) { return json_io::constructionFromJson(j); }

}
