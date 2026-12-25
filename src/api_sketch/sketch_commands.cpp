// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sketch/sketch_commands.h"

#include "sketch/ref_kinds.h"

#include "api/errors.h"
#include "api_sketch/sketch_feature.h"
#include "doc/schema.h"
#include "font/font.h"
#include "regen/names.h"
#include "regen/part_queries.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <regex>
#include <set>

namespace construe::api {

namespace {

bool textPathType(sketch::EntityType t) {
    using T = sketch::EntityType;
    return t == T::Line || t == T::Arc || t == T::Circle || t == T::Ellipse || t == T::EllipseArc || t == T::Bezier || t == T::BSpline;
}

bool isTempId(const std::string& s) {
    static const std::regex re("t[1-9][0-9]*");
    return std::regex_match(s, re);
}

bool isEntityType(const std::string& t) {
    return t == "point" || t == "line" || t == "circle" || t == "arc" || t == "projected" || t == "text" || t == "ellipse" ||
           t == "ellipseArc" || t == "bezier" || t == "bspline";
}

const char* const TEMP_ID_FORM = "t<N> (N >= 1)";

std::vector<std::string> kindsOf(const std::string& def) {
    const Status s = doc::Schema::document().validateDef(Json::object(), def);
    if (s) return {};
    if (const auto it = s.error().params.find("allowed"); it != s.error().params.end())
        if (const auto* v = std::get_if<std::vector<std::string>>(&it->second)) return *v;
    return {};
}
const std::vector<std::string>& entityKinds() {
    static const std::vector<std::string> k = kindsOf("entity");
    return k;
}
const std::vector<std::string>& constraintKinds() {
    static const std::vector<std::string> k = kindsOf("constraint");
    return k;
}
std::vector<std::string> itemKinds() {
    std::vector<std::string> out = entityKinds();
    out.insert(out.end(), constraintKinds().begin(), constraintKinds().end());
    return out;
}
bool isConstraintType(const std::string& t) {
    const auto& k = constraintKinds();
    return std::find(k.begin(), k.end(), t) != k.end();
}

Error itemError(const std::string& list, size_t index, const std::string& field, const std::string& detail, const std::string& id = "") {
    Error e = invalidItems(id, detail);
    e.with("index", double(index));
    e.at("/" + list + "/" + std::to_string(index) + field);
    return e;
}

Error itemSchemaError(const std::string& list, size_t index, const Error& schema, const std::string& id) {
    const std::string* detail = schema.stringParam("detail");
    const std::string* name = schema.stringParam("name");
    std::string field = schema.path.value_or("");
    if (detail && *detail == "unknown key" && name) field += "/" + doc::pointerSegment(*name);
    Error e = itemError(list, index, field, detail ? *detail : std::string("schema"), id);
    for (const char* k : {"name", "allowed"})
        if (const auto it = schema.params.find(k); it != schema.params.end()) e.params[k] = it->second;
    return e;
}

std::string valueText(const Json& v) { return v.is_string() ? v.get<std::string>() : v.dump(); }

std::string measuredValueText(double v, const std::string& type, const expr::DocumentUnits& u) {
    const bool angle = sketch::isAngleDimension(type);
    expr::Quantity q{v, angle ? expr::ANGLE : sketch::isNumberDimension(type) ? expr::DIMLESS : expr::LENGTH};
    std::string t = expr::format(q, u, 6);
    const std::string deg = "°";
    if (t.size() >= deg.size() && t.compare(t.size() - deg.size(), deg.size(), deg) == 0) t = t.substr(0, t.size() - deg.size()) + " deg";
    return t;
}

}

Result<doc::Document> withSketch(const doc::Document& base, const std::string& featureId, const sketch::SketchData& s) {
    doc::FeaturePtr f = base.active().find(featureId);
    doc::Feature nf = *f;
    sketch::SketchData sd = s;
    sd.projections.clear();
    std::erase_if(sd.weakAnchors, [&](const std::string& id) {
        const sketch::Entity* e = sd.findEntity(id);
        return !e || e->type != sketch::EntityType::Point;
    });
    std::erase_if(sd.weakChains, [&](const std::string& id) {
        const sketch::Entity* e = sd.findEntity(id);
        return !e || e->type != sketch::EntityType::Point;
    });
    nf.data() = std::move(sd);
    doc::Document nd = api_sketch::replaceFeature(base, nf);
    if (auto v = doc::validate(nd); !v) {
        const std::string* detail = v.error().stringParam("detail");
        const std::string* rid = v.error().stringParam("id");
        return invalidItems(rid ? *rid : "", v.error().code + (detail ? ": " + *detail : std::string()));
    }
    return nd;
}

Result<SketchAddResult> sketchAddItems(doc::Document& nd, const std::string& featureId, const Json& items,
                                       const ProjectionResolver& projections) {
    if (!items.is_array()) return invalidItems("", "items must be an array");
    doc::FeaturePtr f = nd.active().find(featureId);
    sketch::SketchData sd = *f->sketchData();

    std::map<std::string, std::string> map;
    std::map<std::string, std::string> tempType;
    std::map<std::string, Point2> tempXY;
    for (size_t idx = 0; idx < items.size(); ++idx) {
        const Json& it = items[idx];
        if (!it.is_object() || !it.contains("type") || !it["type"].is_string())
            return itemError("items", idx, "", "type required").with("allowed", itemKinds());
        const std::string type = it["type"];
        const bool entity = isEntityType(type);
        if (!entity && !isConstraintType(type))
            return itemError("items", idx, "/type", "unknown type").with("value", type).with("allowed", itemKinds());
        if (it.contains("id")) {
            if (!it["id"].is_string() || !isTempId(it["id"]))
                return itemError("items", idx, "/id", "bad temporary id").with("value", valueText(it["id"])).with("expected", TEMP_ID_FORM);
            const std::string tid = it["id"];
            if (map.count(tid)) return itemError("items", idx, "/id", "duplicate temporary id", tid).with("value", tid);
            map[tid] = doc::allocate(nd, entity ? doc::IdKind::Entity : doc::IdKind::Constraint);
            if (entity) tempType[tid] = type;
            if (type == "point" && it.value("x", Json()).is_number() && it.value("y", Json()).is_number())
                tempXY[tid] = Point2(it["x"].get<double>(), it["y"].get<double>());
        } else if (entity) {
            return itemError("items", idx, "", "entity id required").with("value", type).with("expected", TEMP_ID_FORM).with("allowed", entityKinds());
        } else {
            map["#" + std::to_string(idx)] = doc::allocate(nd, doc::IdKind::Constraint);
        }
    }
    std::map<std::string, std::string> ownedPoints;
    size_t idx = 0;
    auto resolveRef = [&](const std::string& ref, bool asOwnedPoint, const std::string& itemId, const std::string& field) -> Result<std::string> {
        if (asOwnedPoint) {
            auto t = tempType.find(ref);
            if (t == tempType.end() || t->second != "point")
                return itemError("items", idx, field, "curve point must be a new point of this batch", itemId).with("value", ref).with("expected", TEMP_ID_FORM);
            if (const auto [o, fresh] = ownedPoints.emplace(ref, itemId); !fresh)
                return itemError("items", idx, field, "point already owned by another curve", itemId)
                    .with("value", ref)
                    .with("ids", std::vector<std::string>{o->second, itemId});
            return map.at(ref);
        }
        if (ref == "origin") return ref;
        if (map.count(ref) && tempType.count(ref)) return map.at(ref);
        if (isTempId(ref)) return itemError("items", idx, field, "unknown temporary id " + ref, itemId).with("value", ref);
        if (sd.findEntity(ref)) return ref;
        return itemError("items", idx, field, "unknown entity " + ref, itemId).with("value", ref);
    };
    SketchAddResult out;
    std::vector<sketch::Constraint> newConstraints;
    std::vector<std::pair<size_t, std::string>> origin;
    std::vector<Json> sharedPoints;
    auto sharePoint = [&](const std::string& ref, const std::string& itemId, const std::string& key) -> Result<std::string> {
        const std::string field = "/" + key;
        Point2 at;
        std::string target;
        if (const auto t = tempType.find(ref); t != tempType.end()) {
            if (t->second != "point" || !tempXY.count(ref))
                return itemError("items", idx, field, "curve point must be a point", itemId).with("value", ref).with("expected", TEMP_ID_FORM);
            at = tempXY.at(ref), target = map.at(ref);
        } else if (const sketch::Entity* e = isTempId(ref) ? nullptr : sd.findEntity(ref); e && e->type == sketch::EntityType::Point) {
            at = Point2(e->x, e->y), target = ref;
        } else {
            return itemError("items", idx, field, isTempId(ref) ? "unknown temporary id " + ref : "curve point must be a point", itemId).with("value", ref);
        }
        const std::string np = doc::allocate(nd, doc::IdKind::Entity), nc = doc::allocate(nd, doc::IdKind::Constraint);
        sharedPoints.push_back(Json{{"id", np}, {"type", "point"}, {"x", at.x()}, {"y", at.y()}});
        newConstraints.push_back(doc::constraintFromJson(Json{{"id", nc}, {"type", "coincident"}, {"refs", {np, target}}}));
        origin.push_back({idx, itemId + "." + key + ".coincident"});
        out.response[itemId + "." + key] = np;
        out.response[itemId + "." + key + ".coincident"] = nc;
        return np;
    };
    try {
        for (idx = 0; idx < items.size(); ++idx) {
            Json it = items[idx];
            const std::string type = it["type"];
            const std::string tid = it.contains("id") ? it["id"].get<std::string>() : "#" + std::to_string(idx);
            const std::string pid = map.at(tid);
            if (it.contains("id")) out.response[tid] = pid;
            it["id"] = pid;
            if (isEntityType(type)) {
                sharedPoints.clear();
                std::map<std::string, std::string> used;
                for (const char* key : {"p1", "p2", "center", "start", "end", "anchor"}) {
                    if (!it.contains(key)) continue;
                    const std::string field = std::string("/") + key;
                    if (!it[key].is_string())
                        return itemError("items", idx, field, std::string(key) + " must be a string", tid).with("value", valueText(it[key])).with("expected", TEMP_ID_FORM);
                    const std::string ref = it[key];
                    if (const auto [u, fresh] = used.emplace(ref, key); !fresh)
                        return itemError("items", idx, field, "one point for two points of a curve", tid)
                            .with("value", ref)
                            .with("name", u->second);
                    const bool shareable = std::string(key) != "anchor" &&
                                           ((tempType.count(ref) && ownedPoints.count(ref)) || (!isTempId(ref) && !tempType.count(ref)));
                    auto r = shareable ? sharePoint(ref, tid, key) : resolveRef(ref, true, tid, field);
                    if (!r) return r.error();
                    it[key] = *r;
                }
                if (it.contains("poles")) {
                    if (!it["poles"].is_array()) return itemError("items", idx, "/poles", "poles must be an array", tid);
                    for (size_t k = 0; k < it["poles"].size(); ++k) {
                        Json& q = it["poles"][k];
                        const std::string field = "/poles/" + std::to_string(k);
                        if (!q.is_string()) return itemError("items", idx, field, "pole must be a string", tid).with("value", valueText(q));
                        auto r = resolveRef(q, true, tid, field);
                        if (!r) return r.error();
                        q = *r;
                    }
                }
                if (type == "projected") {
                    if (!it.contains("source") || !it["source"].is_string()) return invalidItems(tid, "source required");
                    const std::string src = it["source"].get<std::string>();
                    if (src.rfind("pierce:", 0) == 0) {
                        const std::string ref = src.substr(7);
                        const auto sf = nd.active().find(ref);
                        auto pn = naming::parse(naming::splitPath(ref).leaf);
                        const bool sketchRef = sf && sf->sketchData() && ref != featureId;
                        const bool edgeRef = pn && pn->kind == naming::EntityKind::Edge;
                        if (!sketchRef && !edgeRef) return invalidItems(tid, "pierce source must be another sketch or an edge name");
                    } else if (sketch::isSilhouetteSource(src) || sketch::isExtremeSource(src)) {
                        auto pn = naming::parse(naming::splitPath(sketch::projectionSourceRef(src)).leaf);
                        if (!pn || pn->kind != naming::EntityKind::Face) return invalidItems(tid, "silhouette source must be a face name");
                    } else if (src.rfind(sketch::CURVE_SOURCE_PREFIX, 0) == 0) {
                        const auto [sid, eid] = sketch::sketchCurveRef(src);
                        const auto sf = sid.empty() ? nullptr : nd.active().find(sid);
                        const auto* od = sf && sid != featureId ? sf->sketchData() : nullptr;
                        const auto* oe = od ? od->findEntity(eid) : nullptr;
                        if (sf && sf->type() == doc::FeatureType::Sketch3d) {
                            bool ok = false;
                            if (const auto* p = sf->pattern(); p && p->def().contains("entities") && p->def()["entities"].is_array())
                                for (const auto& x : p->def()["entities"])
                                    if (x.is_object() && x.value("id", std::string()) == eid) {
                                        const std::string t = x.value("type", std::string());
                                        ok = t == "line" || t == "arc" || t == "point";
                                    }
                            if (!ok) return invalidItems(tid, "curve source must be a segment, arc or point of a sketch in space");
                        } else if (!oe || !sketch::isProjectableSketchEntity(oe->type)) {
                            return invalidItems(tid, "curve source must be a segment, arc, circle or point of another sketch");
                        }
                    } else if (sketch::isAxisOfSource(src)) {
                        auto pn = naming::parse(naming::splitPath(sketch::projectionSourceRef(src)).leaf);
                        if (!pn || pn->kind == naming::EntityKind::Vertex) return invalidItems(tid, "axisof source must be a face or edge name");
                        if (!it.value("construction", false)) return invalidItems(tid, "axis projection is always construction");
                    } else if (sketch::isRefAxisSource(src)) {
                        const auto af = nd.active().find(sketch::refAxisFeature(src));
                        if (!af || af->type() != doc::FeatureType::Axis) return invalidItems(tid, "refaxis source must be an axis feature");
                        if (!it.value("construction", false)) return invalidItems(tid, "reference axis projection is always construction");
                    } else if (sketch::isRefPointSource(src)) {
                        const auto pf = nd.active().find(sketch::refPointFeature(src));
                        if (!pf || pf->type() != doc::FeatureType::Point) return invalidItems(tid, "refpoint source must be a point feature");
                    } else if (src != "sketch:x" && src != "sketch:y") {
                        auto pn = naming::parse(naming::splitPath(src).leaf);
                        if (!pn || pn->kind == naming::EntityKind::Face) return invalidItems(tid, "source must be an edge or vertex name");
                    }
                }
                if (type == "text") {
                    if (it.contains("path")) {
                        if (!it["path"].is_string() || it["path"].get<std::string>().empty()) return invalidItems(tid, "path must be a curve ID");
                        const sketch::Entity* pc = sd.findEntity(it["path"].get<std::string>());
                        if (!pc || !textPathType(pc->type)) return invalidItems(tid, "path must be a curve of the sketch");
                    }
                    for (const char* b : {"kerning", "styleFiles", "exactCurves", "ligatures"})
                        if (it.contains(b) && !it[b].is_boolean()) return invalidItems(tid, std::string(b) + " must be a boolean");
                    if (it.contains("align") && (!it["align"].is_string() || !sketch::isTextAlign(it["align"].get<std::string>())))
                        return invalidItems(tid, "align must be left, center or right");
                    if (it.contains("align") && it["align"] == "left") it.erase("align");
                    if (!it.contains("fallbackFonts")) it["fallbackFonts"] = font::textFallbackVersion();
                    else if (!it["fallbackFonts"].is_number_integer() || it["fallbackFonts"].get<int64_t>() < 1)
                        return invalidItems(tid, "fallbackFonts must be an integer >= 1");
                }
                if (auto v = doc::Schema::document().validateDef(it, "entity"); !v) return itemSchemaError("items", idx, v.error(), tid);
                for (const Json& p : sharedPoints) sd.entities.push_back(doc::entityFromJson(p));
                sd.entities.push_back(doc::entityFromJson(it));
            } else {
                if (!it.contains("refs") || !it["refs"].is_array()) return itemError("items", idx, "", "refs required", tid).with("allowed", std::vector<std::string>{"refs"});
                for (size_t k = 0; k < it["refs"].size(); ++k) {
                    Json& ref = it["refs"][k];
                    const std::string field = "/refs/" + std::to_string(k);
                    if (!ref.is_string()) return itemError("items", idx, field, "ref must be a string", tid).with("value", valueText(ref));
                    auto r = resolveRef(ref, false, tid, field);
                    if (!r) return r.error();
                    ref = *r;
                }
                Json check = it;
                if (sketch::isDimensionType(type) && !check.contains("driving")) check["driving"] = true;
                if (type == "angle" && !check.contains("branch")) check["branch"] = {{"sign", 1}, {"supplementary", false}};
                if (type == "fix" && !check.contains("target")) check["target"] = Json::array({0.0, 0.0});
                if (auto v = doc::Schema::document().validateDef(check, "constraint"); !v && v.error().path.value_or("").rfind("/refs", 0) != 0)
                    return itemSchemaError("items", idx, v.error(), tid);
                newConstraints.push_back(doc::constraintFromJson(it));
                newConstraints.back().yielded.clear();
                origin.push_back({idx, it.contains("id") && items[idx].contains("id") ? tid : std::string()});
            }
        }
    } catch (const std::exception&) {
        return itemError("items", idx, "", "item does not match its kind");
    }
    const sketch::SolvedState cur = sketch::stateOf(sd);
    if (auto wp = projections(nd, *f, sd)) sd.projections = wp->projections;
    auto badRefs = [&](size_t k, const sketch::Constraint& c, const std::vector<std::string>& given, const char* detail) {
        Error e("SKETCH_BAD_REFS");
        e.with("detail", std::string(detail)).with("type", c.type).with("index", double(origin[k].first));
        if (!origin[k].second.empty()) e.with("id", origin[k].second);
        e.with("got", sketch::refKindNames(sd, given));
        std::vector<std::string> expected;
        for (const auto& sig : sketch::refSignatureNames(c.type)) {
            std::string t;
            for (const auto& n : sig) t += (t.empty() ? "" : ", ") + n;
            expected.push_back("[" + t + "]");
        }
        if (!expected.empty()) e.with("expected", expected);
        e.at("/items/" + std::to_string(origin[k].first) + "/" + (std::string(detail) == "target" ? "target" : "refs"));
        return e;
    };
    for (size_t k = 0; k < newConstraints.size(); ++k) {
        auto& c = newConstraints[k];
        const std::vector<std::string> given = c.refs;
        auto refs = sketch::normalizeRefs(sd, c);
        if (!refs) {
            for (const auto& r : c.refs)
                if (const auto* e = sd.findEntity(r); e && e->type == sketch::EntityType::Projected && !sd.projections.count(r))
                    return Error("SKETCH_PROJECTION_LOST").with("id", r);
            return badRefs(k, c, given, "refs");
        }
        c.refs = *refs;
        if (sketch::isDimensionType(c.type) && !c.driving) c.driving = true;
        if (c.type == "fix" && c.target.empty()) {
            const sketch::Entity* e = sd.findEntity(c.refs.at(0));
            if (!e) return badRefs(k, c, given, "refs");
            if (e->type == sketch::EntityType::Point) {
                const Point2 p = cur.points.at(e->id);
                c.target = {p.x(), p.y()};
            } else if (e->type == sketch::EntityType::Circle) {
                const Point2 p = cur.points.at(e->center);
                c.target = {p.x(), p.y(), e->r};
            } else if (e->type == sketch::EntityType::Ellipse) {
                const Point2 p = cur.points.at(e->center);
                const auto it = cur.ellipses.find(e->id);
                const double rx = it != cur.ellipses.end() ? it->second.rx : e->rx, ry = it != cur.ellipses.end() ? it->second.ry : e->ry;
                const double a = it != cur.ellipses.end() ? it->second.angle : e->angle;
                c.target = {p.x(), p.y(), rx * std::cos(a), rx * std::sin(a), ry};
            } else if (e->type == sketch::EntityType::Line) {
                for (const auto* q : {&e->p1, &e->p2}) {
                    const Point2 p = cur.points.at(*q);
                    c.target.push_back(p.x()), c.target.push_back(p.y());
                }
            } else if (e->type == sketch::EntityType::Arc) {
                for (const auto* q : {&e->center, &e->start, &e->end}) {
                    const Point2 p = cur.points.at(*q);
                    c.target.push_back(p.x()), c.target.push_back(p.y());
                }
            } else if (e->type == sketch::EntityType::EllipseArc) {
                const Point2 p = cur.points.at(e->center);
                const auto it = cur.ellipses.find(e->id);
                const double rx = it != cur.ellipses.end() ? it->second.rx : e->rx, ry = it != cur.ellipses.end() ? it->second.ry : e->ry;
                const double a = it != cur.ellipses.end() ? it->second.angle : e->angle;
                c.target = {p.x(), p.y(), rx * std::cos(a), rx * std::sin(a), ry};
                for (const auto* q : {&e->start, &e->end}) {
                    const Point2 r = cur.points.at(*q);
                    c.target.push_back(r.x()), c.target.push_back(r.y());
                }
            } else {
                return badRefs(k, c, given, "target");
            }
        }
        const sketch::Entity* r1 = c.refs.size() == 2 ? sd.findEntity(c.refs[1]) : nullptr;
        bool needsBranch = (c.type == "tangent" && c.refs.size() != 3 && !(r1 && sketch::isSplineType(r1->type))) || c.type == "angle";
        if (c.type == "distance" && c.refs.size() == 2) {
            auto kindOf = [&](const std::string& r) {
                const auto* e = r == "origin" ? nullptr : sd.findEntity(r);
                if (!e) return 0;
                auto t = e->type;
                if (t == sketch::EntityType::Projected) {
                    const auto pj = sd.projections.find(r);
                    if (pj == sd.projections.end()) return 0;
                    if (pj->second.kind == sketch::Projection::Kind::Line) return 1;
                    if (pj->second.kind == sketch::Projection::Kind::Ellipse || pj->second.kind == sketch::Projection::Kind::EllipseArc) return 3;
                    if (pj->second.kind == sketch::Projection::Kind::Spline) return 4;
                    return pj->second.kind == sketch::Projection::Kind::Point ? 0 : 2;
                }
                if (t == sketch::EntityType::Ellipse || t == sketch::EntityType::EllipseArc) return 3;
                if (sketch::isSplineType(t)) return 4;
                return t == sketch::EntityType::Line ? 1 : (t == sketch::EntityType::Point ? 0 : 2);
            };
            const int k0 = kindOf(c.refs[0]), k1 = kindOf(c.refs[1]);
            const bool inside = c.arc && (*c.arc == "inside" || *c.arc == "insideFar");
            const bool curveRef = k1 >= 2;
            needsBranch = k1 == 1 || (k1 == 2 && k0 != 2) || (inside && k0 == 2 && (k1 == 2 || k1 == 3)) || (k1 >= 3 && k0 == 1);
            if (curveRef && !c.arc) c.arc = "near";
            if (!curveRef && c.arc) return invalidItems(c.id, "arc applies only to a curve");
            if (c.arc && *c.arc != "near" && *c.arc != "far" && !inside) return invalidItems(c.id, "arc must be near, far, inside or insideFar");
            if (inside && (k0 != 2 || k1 == 4)) return invalidItems(c.id, "arc inside applies only to a circle or arc with a circle, arc or ellipse");
        }
        if (needsBranch && !c.branch) {
            std::optional<double> value;
            if (sketch::isDimensionType(c.type) && c.value) {
                sketch::SketchData one = sd;
                sketch::Constraint cc = c;
                cc.driving = true;
                one.constraints = {cc};
                const auto vals = regen::dimensionValues(one, regen::variablesBefore(nd, featureId, regen::documentVariables(nd), nullptr),
                                                         regen::documentUnits(nd), "");
                if (auto it = vals.find(c.id); it != vals.end() && it->second) value = *it->second;
            }
            auto b = sketch::inferBranch(sd, c, value);
            if (!b) return b.error();
            c.branch = *b;
        }
        sd.constraints.push_back(c);
    }
    out.data = std::move(sd);
    return out;
}

namespace {

std::vector<std::string> changeKeys(const sketch::Entity* e, const sketch::Constraint* c) {
    std::vector<std::string> k{"id"};
    if (e) {
        k.push_back("construction");
        if (e->type == sketch::EntityType::Point) k.insert(k.end(), {"x", "y"});
        if (e->type == sketch::EntityType::Circle) k.push_back("r");
        if (sketch::isEllipseType(e->type)) k.insert(k.end(), {"rx", "ry", "angle"});
        if (e->type == sketch::EntityType::Text)
            k.insert(k.end(), {"text", "font", "styles", "height", "angle", "kerning", "styleFiles", "exactCurves", "fallbackFonts", "align",
                               "ligatures", "path"});
        return k;
    }
    if (sketch::isDimensionType(c->type)) {
        k.insert(k.end(), {"value", "driving", "type", "name", "labelOffset", "bound"});
        if (c->type == "distance" && c->arc) k.push_back("arc");
        if ((c->type == "distance" || c->type == "distanceX" || c->type == "distanceY") && c->refs.size() == 2) k.push_back("diametral");
        if ((c->type == "distanceX" || c->type == "distanceY") && c->refs.size() == 2) k.push_back("refs");
    } else {
        k.push_back("glyphOffset");
        if (c->type != "fix") k.push_back("auto");
    }
    k.push_back("branch");
    return k;
}

const char* changeValueType(const std::string& k) {
    for (const char* n : {"x", "y", "r", "rx", "ry", "angle", "height"})
        if (k == n) return "number";
    for (const char* b : {"construction", "driving", "diametral", "auto"})
        if (k == b) return "boolean";
    return "string";
}

}

Result<sketch::SketchData> sketchApplyUpdate(const doc::Document& nd, const std::string& featureId, const Json& changes,
                                             const sketch::SketchData* base) {
    if (!changes.is_array()) return invalidItems("", "changes must be an array");
    sketch::SketchData sd = base ? *base : *nd.active().find(featureId)->sketchData();
    const auto units = regen::documentUnits(nd);
    for (size_t index = 0; index < changes.size(); ++index) {
        const Json& ch = changes[index];
        if (!ch.is_object() || !ch.contains("id") || !ch["id"].is_string())
            return itemError("changes", index, "", "id required").with("allowed", std::vector<std::string>{"id"});
        const std::string id = ch["id"];
        sketch::Entity* e = nullptr;
        for (auto& x : sd.entities)
            if (x.id == id) e = &x;
        sketch::Constraint* c = nullptr;
        for (auto& x : sd.constraints)
            if (x.id == id) c = &x;
        if (!e && !c) return notFound(id);
        std::string k;
        try {
            for (auto it = ch.begin(); it != ch.end(); ++it) {
                k = it.key();
                const Json& v = it.value();
                if (k == "id") continue;
                if (e) {
                    if (k == "construction" && !v.get<bool>() && e->type == sketch::EntityType::Projected &&
                        sketch::isAxisProjectionSource(e->source))
                        return invalidItems(e->id, "sketch axis is always construction");
                    if (k == "construction") e->construction = v.get<bool>();
                    else if ((k == "x" || k == "y") && e->type == sketch::EntityType::Point) (k == "x" ? e->x : e->y) = v.get<double>();
                    else if (k == "r" && e->type == sketch::EntityType::Circle) {
                        const double r = v.get<double>();
                        if (!(r > 0)) return invalidItems(id, "r must be > 0");
                        e->r = r;
                    } else if (sketch::isEllipseType(e->type) && (k == "rx" || k == "ry")) {
                        const double r = v.get<double>();
                        if (!(r > 0)) return invalidItems(id, k + " must be > 0");
                        (k == "rx" ? e->rx : e->ry) = r;
                    } else if (sketch::isEllipseType(e->type) && k == "angle") {
                        e->angle = v.get<double>();
                    } else if (e->type == sketch::EntityType::Text && (k == "text" || k == "font")) {
                        const std::string sv = v.get<std::string>();
                        if (sv.empty()) return invalidItems(id, k + " must be non-empty");
                        if (k == "text") {
                            for (unsigned char ch : sv)
                                if (ch < 32 && ch != '\n') return invalidItems(id, "text must not contain control characters");
                            e->text = sv;
                            const int n = sketch::codePointCount(sv);
                            std::erase_if(e->styles, [n](font::StyleSpan& sp) {
                                sp.to = std::min(sp.to, n);
                                return sp.from >= sp.to;
                            });
                        } else {
                            e->font = sv;
                        }
                    } else if (e->type == sketch::EntityType::Text && k == "styles") {
                        std::vector<font::StyleSpan> st;
                        if (!v.is_null()) {
                            if (!v.is_array()) return invalidItems(id, "styles must be an array");
                            for (const auto& o : v) {
                                if (!o.is_object() || !o.contains("from") || !o.contains("to") || !o["from"].is_number_integer() ||
                                    !o["to"].is_number_integer())
                                    return invalidItems(id, "style must have integer from, to");
                                font::StyleSpan sp;
                                sp.from = o["from"].get<int>(), sp.to = o["to"].get<int>();
                                sp.bold = o.value("bold", false), sp.italic = o.value("italic", false), sp.underline = o.value("underline", false);
                                st.push_back(sp);
                            }
                        }
                        e->styles = std::move(st);
                    } else if (e->type == sketch::EntityType::Text && k == "height") {
                        const double h = v.get<double>();
                        if (!(h > 0)) return invalidItems(id, "height must be > 0");
                        e->height = h;
                    } else if (e->type == sketch::EntityType::Text && k == "angle") {
                        e->angle = v.get<double>();
                    } else if (e->type == sketch::EntityType::Text &&
                               (k == "kerning" || k == "styleFiles" || k == "exactCurves" || k == "ligatures")) {
                        if (!v.is_null() && !v.is_boolean()) return invalidItems(id, k + " must be a boolean");
                        (k == "kerning" ? e->kerning : k == "styleFiles" ? e->styleFiles : k == "exactCurves" ? e->exactCurves : e->ligatures) =
                            !v.is_null() && v.get<bool>();
                    } else if (e->type == sketch::EntityType::Text && k == "path") {
                        if (v.is_null()) {
                            e->path.clear();
                        } else {
                            if (!v.is_string()) return invalidItems(id, "path must be a curve ID");
                            const sketch::Entity* pc = sd.findEntity(v.get<std::string>());
                            if (!pc || !textPathType(pc->type)) return invalidItems(id, "path must be a curve of the sketch");
                            e->path = v.get<std::string>();
                        }
                    } else if (e->type == sketch::EntityType::Text && k == "fallbackFonts") {
                        if (!v.is_null() && (!v.is_number_integer() || v.get<int64_t>() < 1))
                            return invalidItems(id, "fallbackFonts must be an integer >= 1");
                        e->fallbackFonts = v.is_null() ? 0 : v.get<int>();
                    } else if (e->type == sketch::EntityType::Text && k == "align") {
                        const std::string a = v.is_null() ? std::string() : v.is_string() ? v.get<std::string>() : std::string("?");
                        if (!sketch::isTextAlign(a)) return invalidItems(id, "align must be left, center or right");
                        e->align = a == "left" ? std::string() : a;
                    } else return itemError("changes", index, "/" + doc::pointerSegment(k), "field not applicable: " + k, id).with("allowed", changeKeys(e, c));
                    continue;
                }
                const bool dim = sketch::isDimensionType(c->type);
                if (k == "value" && dim) c->value = v.get<std::string>();
                else if (k == "bound" && dim) {
                    if (v.is_null()) c->bound.reset();
                    else if (v.is_string() && (v == "min" || v == "max")) c->bound = v.get<std::string>();
                    else return invalidItems(id, "bound must be min, max or null");
                } else if (k == "driving" && dim) {
                    const bool nv = v.get<bool>();
                    if (c->driving.value_or(true) && !nv) {
                        if (auto mv = sketch::measure(sd, id)) c->value = measuredValueText(*mv, c->type, units);
                    }
                    c->driving = nv;
                } else if (k == "type" && dim) {
                    const std::string nt = v.get<std::string>();
                    const auto* re0 = sd.findEntity(c->refs.at(0));
                    const bool arc = re0 && re0->type == sketch::EntityType::Arc;
                    std::set<std::string> rd{"radius", "diameter"};
                    if (arc) rd.insert("arcLength"), rd.insert("arcAngle");
                    const std::set<std::string> dd{"distance", "distanceX", "distanceY"};
                    const std::set<std::string> ed{"semiMajor", "semiMinor", "ellipseAngle"};
                    bool ok = (rd.count(c->type) && rd.count(nt)) || (dd.count(c->type) && dd.count(nt)) || (ed.count(c->type) && ed.count(nt));
                    if (ok && dd.count(nt)) {
                        for (const auto& r : c->refs) {
                            const auto* re = sd.findEntity(r);
                            if (r != "origin" && (!re || re->type != sketch::EntityType::Point)) ok = false;
                        }
                    }
                    if (!ok) return invalidItems(id, "type change not allowed");
                    c->type = nt;
                    c->branch.reset();
                    if (!ch.contains("value"))
                        if (auto mv = sketch::measure(sd, id)) c->value = measuredValueText(*mv, nt, units);
                } else if (k == "name" && dim) {
                    if (v.is_null()) {
                        c->name.reset();
                    } else {
                        if (!v.is_string()) return invalidItems(id, "name must be a string");
                        const std::string n = v.get<std::string>();
                        bool ident = !n.empty() && (std::isalpha(static_cast<unsigned char>(n[0])) || n[0] == '_');
                        for (unsigned char ch : n) ident = ident && ch < 0x80 && (std::isalnum(ch) || ch == '_');
                        if (!ident) return Error("API_INVALID_NAME").with("name", n);
                        if (expr::isReservedName(n)) return Error("EXPR_RESERVED_NAME").with("name", n);
                        c->name = n;
                    }
                } else if (k == "labelOffset" && dim) {
                    if (v.is_null()) c->labelOffset.reset();
                    else c->labelOffset = std::array<double, 2>{v.at(0).get<double>(), v.at(1).get<double>()};
                } else if (k == "glyphOffset" && !dim) {
                    if (v.is_null()) c->glyphOffset.reset();
                    else if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number())
                        return invalidItems(id, "glyphOffset must be [dx, dy]");
                    else c->glyphOffset = std::array<double, 2>{v[0].get<double>(), v[1].get<double>()};
                } else if (k == "arc" && c->type == "distance" && c->arc) {
                    const std::string a = v.get<std::string>();
                    auto nested = [](const std::string& x) { return x == "inside" || x == "insideFar"; };
                    if (a != "near" && a != "far" && !nested(a)) return invalidItems(id, "arc must be near, far, inside or insideFar");
                    if (nested(a) != nested(*c->arc)) return invalidItems(id, "arc changes only near/far or inside/insideFar");
                    c->arc = a;
                } else if (k == "diametral" && (c->type == "distance" || c->type == "distanceX" || c->type == "distanceY") && c->refs.size() == 2) {
                    const bool nv = v.get<bool>();
                    if (nv != c->diametral && c->value && !ch.contains("value")) {
                        if (auto mv = sketch::measure(sd, id)) c->value = measuredValueText(std::abs(nv ? 2 * *mv : *mv / 2), c->type, units);
                    }
                    c->diametral = nv;
                } else if (k == "refs" && (c->type == "distanceX" || c->type == "distanceY") && c->refs.size() == 2) {
                    if (!v.is_array() || v.size() != 2 || v[0].get<std::string>() != c->refs[1] || v[1].get<std::string>() != c->refs[0])
                        return invalidItems(id, "refs must be the same two references swapped");
                    std::swap(c->refs[0], c->refs[1]);
                } else if (k == "auto" && !dim && c->type != "fix") {
                    if (v.get<bool>()) return invalidItems(id, "auto can only be cleared");
                    c->automatic = false;
                } else if (k == "branch") {
                    Json cj = doc::constraintToJsonValue(*c);
                    cj["branch"] = v;
                    c->branch = doc::constraintFromJson(cj).branch;
                } else {
                    return itemError("changes", index, "/" + doc::pointerSegment(k), "field not applicable: " + k, id).with("allowed", changeKeys(e, c));
                }
            }
        } catch (const std::exception&) {
            return itemError("changes", index, k.empty() ? std::string() : "/" + doc::pointerSegment(k), "value of a wrong type", id)
                .with("value", ch.contains(k) ? valueText(ch[k]) : std::string())
                .with("expected", changeValueType(k));
        }
    }
    return sd;
}

Result<sketch::SketchData> sketchApplyDelete(sketch::SketchData sd, const std::vector<std::string>& ids) {
    std::set<std::string> owned;
    for (const auto& e : sd.entities)
        for (const auto* p : {&e.p1, &e.p2, &e.center, &e.start, &e.end})
            if (!p->empty()) owned.insert(*p);
    for (const auto& e : sd.entities) owned.insert(e.poles.begin(), e.poles.end());
    std::set<std::string> delEntities, delConstraints;
    for (const auto& id : ids) {
        if (id == "origin") return invalidItems(id, "origin cannot be deleted");
        if (const auto* e = sd.findEntity(id)) {
            if (e->type == sketch::EntityType::Point && owned.count(id)) return invalidItems(id, "point belongs to a curve");
            delEntities.insert(id);
            for (const auto* p : {&e->p1, &e->p2, &e->center, &e->start, &e->end})
                if (!p->empty()) delEntities.insert(*p);
            delEntities.insert(e->poles.begin(), e->poles.end());
        } else if (sd.findConstraint(id)) {
            delConstraints.insert(id);
        } else {
            return notFound(id);
        }
    }
    std::erase_if(sd.entities, [&](const sketch::Entity& e) { return delEntities.count(e.id) > 0; });
    std::erase_if(sd.constraints, [&](const sketch::Constraint& c) {
        if (delConstraints.count(c.id)) return true;
        for (const auto& r : c.refs)
            if (delEntities.count(r)) return true;
        return false;
    });
    return sd;
}

}
