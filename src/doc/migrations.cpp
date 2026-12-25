// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/migrations.h"
#include "doc/schema_version.h"

#include "base_geom/math.h"
#include "doc/document.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <functional>
#include <map>
#include <set>
#include <optional>
#include <string>
#include <vector>

namespace construe::doc {

namespace {

void migrateDefaultUnits(Json& j) {
    Json migrated = Json::object();
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (it.key() == "defaultUnits") migrated["units"] = it.value();
        else migrated[it.key()] = it.value();
    }
    j = std::move(migrated);
}

void unchanged(Json&) {}

void migrateLabelsToOffsets(Json& j) {
    if (j.is_array()) {
        for (auto& x : j) migrateLabelsToOffsets(x);
        return;
    }
    if (!j.is_object()) return;
    if (j.contains("entities") && j["entities"].is_array() && j.contains("constraints") && j["constraints"].is_array()) {
        std::map<std::string, const Json*> ents;
        for (const auto& e : j["entities"])
            if (e.is_object() && e.contains("id") && e["id"].is_string()) ents[e["id"].get<std::string>()] = &e;
        auto pointOf = [&](const Json& id) -> std::optional<Point2> {
            if (!id.is_string()) return std::nullopt;
            if (id == "origin") return Point2(0, 0);
            const auto it = ents.find(id.get<std::string>());
            if (it == ents.end() || it->second->value("type", std::string()) != "point") return std::nullopt;
            const Json& e = *it->second;
            if (!e.contains("x") || !e.contains("y") || !e["x"].is_number() || !e["y"].is_number()) return std::nullopt;
            return Point2(e["x"].get<double>(), e["y"].get<double>());
        };
        auto anchorOf = [&](const Json& id) -> std::optional<Point2> {
            if (auto p = pointOf(id)) return p;
            if (!id.is_string()) return std::nullopt;
            const auto it = ents.find(id.get<std::string>());
            if (it == ents.end()) return std::nullopt;
            const Json& e = *it->second;
            const std::string t = e.value("type", std::string());
            if (t == "line" && e.contains("p1") && e.contains("p2")) {
                const auto a = pointOf(e["p1"]), b = pointOf(e["p2"]);
                if (a && b) return Point2((*a + *b) / 2);
            } else if ((t == "circle" || t == "arc" || t == "ellipse" || t == "ellipseArc") && e.contains("center")) {
                return pointOf(e["center"]);
            } else if (t == "text" && e.contains("anchor")) {
                return pointOf(e["anchor"]);
            } else if ((t == "bezier" || t == "bspline") && e.contains("poles") && e["poles"].is_array() && !e["poles"].empty()) {
                Point2 sum(0, 0);
                for (const auto& q : e["poles"]) {
                    const auto p = pointOf(q);
                    if (!p) return std::nullopt;
                    sum += *p;
                }
                return Point2(sum / double(e["poles"].size()));
            }
            return std::nullopt;
        };
        for (auto& c : j["constraints"]) {
            if (!c.is_object() || !c.contains("label")) continue;
            const Json lab = c["label"];
            c.erase("label");
            if (!lab.is_array() || lab.size() != 2 || !lab[0].is_number() || !lab[1].is_number() || !c.contains("refs") ||
                !c["refs"].is_array() || c["refs"].empty())
                continue;
            std::optional<Point2> anchor;
            if (c.value("type", std::string()) == "weight") {
                anchor = anchorOf(c["refs"][0]);
            } else {
                Point2 sum(0, 0);
                bool ok = true;
                for (const auto& r : c["refs"]) {
                    const auto a = anchorOf(r);
                    ok = ok && a.has_value();
                    if (a) sum += *a;
                }
                if (ok) anchor = Point2(sum / double(c["refs"].size()));
            }
            if (anchor) c["labelOffset"] = Json::array({lab[0].get<double>() - anchor->x(), lab[1].get<double>() - anchor->y()});
        }
    }
    for (auto it = j.begin(); it != j.end(); ++it)
        if (it->is_array() || it->is_object()) migrateLabelsToOffsets(*it);
}

void migrateNestedVersions5to6(Json& j) {
    if (!j.is_object() || !j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (nd.contains("schemaVersion") && nd["schemaVersion"].is_number() && nd["schemaVersion"].get<double>() == 5) nd["schemaVersion"] = 6;
    }
}

void migrateNestedVersions6to7(Json& j) {
    if (!j.is_object() || !j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (nd.contains("schemaVersion") && nd["schemaVersion"].is_number() && nd["schemaVersion"].get<double>() == 6) nd["schemaVersion"] = 7;
    }
}

void migrateNestedVersions7to8(Json& j) {
    if (!j.is_object() || !j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (nd.contains("schemaVersion") && nd["schemaVersion"].is_number() && nd["schemaVersion"].get<double>() == 7) nd["schemaVersion"] = 8;
    }
}

void migrateNestedVersions8to9(Json& j) {
    if (!j.is_object() || !j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (nd.contains("schemaVersion") && nd["schemaVersion"].is_number() && nd["schemaVersion"].get<double>() == 8) nd["schemaVersion"] = 9;
        migrateNestedVersions8to9(nd);
    }
}

void migrateNestedVersions9to10(Json& j) {
    if (!j.is_object() || !j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (nd.contains("schemaVersion") && nd["schemaVersion"].is_number() && nd["schemaVersion"].get<double>() == 9) nd["schemaVersion"] = 10;
        migrateNestedVersions9to10(nd);
    }
}

void migrateNestedVersions10to11(Json& j) {
    if (!j.is_object() || !j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (nd.contains("schemaVersion") && nd["schemaVersion"].is_number() && nd["schemaVersion"].get<double>() == 10) nd["schemaVersion"] = 11;
        migrateNestedVersions10to11(nd);
    }
}

void migrateNestedVersions11to12(Json& j) {
    if (!j.is_object() || !j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (nd.contains("schemaVersion") && nd["schemaVersion"].is_number() && nd["schemaVersion"].get<double>() == 11) nd["schemaVersion"] = 12;
        migrateNestedVersions11to12(nd);
    }
}

void migrateNestedVersions12to13(Json& j) {
    if (!j.is_object() || !j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (nd.contains("schemaVersion") && nd["schemaVersion"].is_number() && nd["schemaVersion"].get<double>() == 12) nd["schemaVersion"] = 13;
        migrateNestedVersions12to13(nd);
    }
}

void dropIsoZones13to14(Json& j) {
    if (!j.contains("elements") || !j["elements"].is_array()) return;
    for (auto& el : j["elements"])
        if (el.is_object() && el.value("kind", std::string()) == "drawing" && el.value("standard", std::string()) == "iso") el.erase("zones");
}

bool sameDocumentRef(const Json& in) {
    return in.is_object() && in.contains("ref") && in["ref"].is_object() && !in["ref"].contains("file") && !in["ref"].contains("library");
}
void migrateMirroredParts(Json& j) {
    if (!j.is_object() || !j.contains("elements") || !j["elements"].is_array()) return;
    Json& els = j["elements"];
    auto find = [&](const std::string& id) -> Json* {
        for (auto& e : els)
            if (e.is_object() && e.value("id", std::string()) == id) return &e;
        return nullptr;
    };
    std::set<std::string> has;
    for (const auto& e : els)
        if (e.is_object() && e.contains("mirrorOf") && e["mirrorOf"].is_object() && !e["mirrorOf"].contains("file"))
            has.insert(e["mirrorOf"].value("element", std::string()));
    std::vector<std::string> order;
    std::function<void(const std::string&, std::set<std::string>&)> collect = [&](const std::string& id, std::set<std::string>& seen) {
        const Json* e = find(id);
        if (!e || !seen.insert(id).second) return;
        const std::string kind = e->value("kind", std::string("part"));
        if (kind == "part") {
            if (!has.count(id) && std::find(order.begin(), order.end(), id) == order.end()) order.push_back(id);
            return;
        }
        if (kind != "assembly" || !e->contains("instances") || !(*e)["instances"].is_array()) return;
        for (const auto& in : (*e)["instances"])
            if (sameDocumentRef(in)) collect(in["ref"].value("element", std::string()), seen);
    };
    for (const auto& a : els) {
        if (!a.is_object() || a.value("kind", std::string()) != "assembly" || !a.contains("patterns") || !a["patterns"].is_array()) continue;
        for (const auto& p : a["patterns"]) {
            if (!p.is_object() || p.value("mode", std::string()) != "mirror" || p.value("part", std::string()) != "mirrored") continue;
            std::string src = p.value("source", std::string());
            for (int guard = 0; guard < 1000; ++guard) {
                const Json* q = nullptr;
                for (const auto& x : a["patterns"])
                    if (x.is_object() && x.value("id", std::string()) == src) q = &x;
                if (!q) break;
                src = q->value("source", std::string());
            }
            if (!a.contains("instances") || !a["instances"].is_array()) continue;
            for (const auto& in : a["instances"])
                if (in.is_object() && in.value("id", std::string()) == src && sameDocumentRef(in)) {
                    std::set<std::string> seen;
                    collect(in["ref"].value("element", std::string()), seen);
                }
        }
    }
    if (order.empty()) return;
    Json& counters = j["counters"];
    int64_t next = counters.is_object() && counters.contains("element") && counters["element"].is_number()
                       ? static_cast<int64_t>(counters["element"].get<double>())
                       : 1;
    for (const auto& id : order) {
        const Json* s = find(id);
        Json v = {{"id", "el" + std::to_string(next++)}, {"kind", "part"}, {"name", s->value("name", std::string()) + " (зеркальная)"}};
        for (const char* k : {"material", "sheetStock"})
            if (s->contains(k)) v[k] = (*s)[k];
        v["rollback"] = nullptr;
        v["features"] = Json::array();
        v["mirrorOf"] = {{"element", id}};
        els.push_back(std::move(v));
    }
    if (counters.is_object()) counters["element"] = next;
}
void listExplodedViews13to14(Json& j) {
    if (!j.contains("elements") || !j["elements"].is_array()) return;
    bool any = false;
    for (auto& e : j["elements"]) {
        if (!e.is_object() || !e.contains("exploded")) continue;
        Json x = e["exploded"];
        e.erase("exploded");
        if (!x.is_object() || x.empty()) continue;
        Json v = Json::object();
        v["id"] = "ev1";
        v["name"] = "Разнесённый вид1";
        for (auto it = x.begin(); it != x.end(); ++it) v[it.key()] = it.value();
        e["explodedViews"] = Json::array({v});
        any = true;
    }
    if (any) {
        if (!j.contains("counters") || !j["counters"].is_object()) j["counters"] = Json::object();
        j["counters"]["explodedView"] = 2;
    }
}

void markGearMatesPitchCenter(Json& j) {
    if (j.is_array()) {
        for (auto& x : j) markGearMatesPitchCenter(x);
        return;
    }
    if (!j.is_object()) return;
    if (auto ms = j.find("mates"); ms != j.end() && ms->is_array())
        for (auto& m : *ms)
            if (m.is_object() && m.contains("type") && m["type"] == "gear") m["pitchCenter"] = true;
    for (auto it = j.begin(); it != j.end(); ++it)
        if (it->is_array() || it->is_object()) markGearMatesPitchCenter(*it);
}

void migrate13to14(Json& j) {
    if (!j.is_object()) return;
    dropIsoZones13to14(j);
    migrateMirroredParts(j);
    listExplodedViews13to14(j);
    if (auto ms = j.find("elements"); ms != j.end()) markGearMatesPitchCenter(*ms);
    if (!j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (!nd.contains("schemaVersion") || !nd["schemaVersion"].is_number() || nd["schemaVersion"].get<double>() != 13) continue;
        nd["schemaVersion"] = 14;
        migrate13to14(nd);
    }
}

void migrateNestedVersions14to15(Json& j) {
    if (!j.is_object() || !j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (nd.contains("schemaVersion") && nd["schemaVersion"].is_number() && nd["schemaVersion"].get<double>() == 14) nd["schemaVersion"] = 15;
        migrateNestedVersions14to15(nd);
    }
}

void migrateNestedVersions15to16(Json& j) {
    if (!j.is_object() || !j.contains("libraryParts") || !j["libraryParts"].is_array()) return;
    for (auto& lp : j["libraryParts"]) {
        if (!lp.is_object() || !lp.contains("document") || !lp["document"].is_object()) continue;
        Json& nd = lp["document"];
        if (nd.contains("schemaVersion") && nd["schemaVersion"].is_number() && nd["schemaVersion"].get<double>() == 15) nd["schemaVersion"] = 16;
        migrateNestedVersions15to16(nd);
    }
}

}

const std::vector<Migration>& migrations() {
    static const std::vector<Migration> list = {
        {0, "migrate_0_to_1", "test-only version 0: root key defaultUnits renamed to units", migrateDefaultUnits},
        {1, "migrate_1_to_2", "content unchanged: version 2 added part properties and reference geometry", unchanged},
        {2, "migrate_2_to_3", "content unchanged: variables without a type are float", unchanged},
        {3, "migrate_3_to_4", "content unchanged: version 4 only added fields and features", unchanged},
        {4, "migrate_4_to_5", "sketch dimension label positions become offsets from the dimension anchor (FX8-SK-004)",
         migrateLabelsToOffsets},
        {5, "migrate_5_to_6",
         "mates unchanged: a mate without refModes reads bodies of revolution from the axis, as in version 5 (MATE-050); "
         "version 6 added refModes and the references axis(), center(), apex(); nested library documents of version 5 get version 6",
         migrateNestedVersions5to6},
        {6, "migrate_6_to_7",
         "content unchanged: version 7 fixes the sheet metal fields of stage 17 (S17-FMT-001); nested library documents of "
         "version 6 get version 7",
         migrateNestedVersions6to7},
        {7, "migrate_7_to_8",
         "content unchanged: version 8 marks naming version 2 (faces split along the seam of a periodic surface are one "
         "face; the open in api rewrites such references, SR-NAMING-001); nested library documents of version 7 get version 8",
         migrateNestedVersions7to8},
        {8, "migrate_8_to_9",
         "content unchanged: version 9 adds the instance flag flexible (an element assembly of the library solved with its "
         "template mates); an instance without it stays rigid; nested library documents of version 8 get version 9",
         migrateNestedVersions8to9},
        {9, "migrate_9_to_10",
         "content unchanged: version 10 adds the sketch in space (feature sketch3d); nested library documents of version 9 "
         "get version 10",
         migrateNestedVersions9to10},
        {10, "migrate_10_to_11",
         "content unchanged: version 11 adds the mate reading center (a circular edge read from its centre); a mate "
         "without it reads as before; nested library documents of version 10 get version 11",
         migrateNestedVersions10to11},
        {11, "migrate_11_to_12",
         "content unchanged: version 12 adds the sketch constraint carrierJoint (the joint of the parts of one split "
         "carrier); the joints of a sketch split before stay coincident; nested library documents of version 11 get version 12",
         migrateNestedVersions11to12},
        {12, "migrate_12_to_13",
         "content unchanged: version 13 lets the list of an assembly section that it does not cut hold instance paths "
         "(a nested instance, a child of an instance pattern, a fastener of a connection, a pattern); a list of top-level "
         "instances reads as before; nested library documents of version 12 get version 13",
         migrateNestedVersions12to13},
        {13, "migrate_13_to_14",
         "an ISO drawing loses the field zones (in version 13 it acted only for GOST, version 14 gives ISO drawings the "
         "ISO 5457 zone grid; the sheets stay without zones); a part of this document copied by a mirror instance pattern "
         "with part mirrored gets a mirrored element of its own (mirrorOf, the name <name> (зеркальная), no designation, "
         "the part's material and sheet stock); the one exploded view of an assembly (exploded) becomes the first view ev1 "
         "of the list explodedViews with the same fields, the counter explodedView passes it; gear mates get pitchCenter: "
         "true — the centre distance by the pitch circles as in version 13; the rest is unchanged: version 14 only adds "
         "fields, features and values, and a file without them reads as before; nested library documents of version 13 "
         "get the same and version 14",
         migrate13to14},
        {14, "migrate_14_to_15",
         "content unchanged: version 15 adds the element kind machining (a CNC machining of a part), mate limits, the ratio "
         "of a gear mate, the mates joint, slot and universal, motion studies of an assembly, the gear forms bevel, worm and "
         "wormWheel, one-sided sketch dimensions (bound), the part features sprocket and pulleyGroove, the assembly feature "
         "drive and the view field kinematicScheme; a file without them reads as before — mates are equalities, a gear mate "
         "takes its ratio from the teeth; nested library documents of version 14 get version 15",
         migrateNestedVersions14to15},
        {15, "migrate_15_to_16",
         "content unchanged: version 16 adds the mould features partingLine, mold, moldSide, moldInsert, moldFeed, the "
         "assembly features moldPocket and moldCooling, the derived part derive and the shrinkage of a material; a file "
         "without them reads as before; nested library documents of version 15 get version 16",
         migrateNestedVersions15to16},
    };
    return list;
}

void migrateLegacyFeatures(Json& j) {
    if (j.is_array()) {
        for (auto& x : j) migrateLegacyFeatures(x);
        return;
    }
    if (!j.is_object()) return;
    if (auto fs = j.find("features"); fs != j.end() && fs->is_array())
        for (auto& f : *fs)
            if (f.is_object() && f.contains("type") && f["type"] == "coil") {
                f["type"] = "sweep";
                f["path"] = Json{{"helix", true}};
            }
    for (auto it = j.begin(); it != j.end(); ++it)
        if (it->is_array() || it->is_object()) migrateLegacyFeatures(*it);
}

namespace {

using OptText = std::optional<std::string>;

OptText textOf(const Json& o, const char* key) {
    if (o.is_object() && o.contains(key) && o[key].is_string()) return o[key].get<std::string>();
    return std::nullopt;
}

struct OldSheet {
    std::string t = "rect";
    OptText W, D, Tx;
    Json perf;
    bool freeEnd = false;
};

struct OldEdge {
    std::string kind;
    OptText k, g;
    bool operator==(const OldEdge& o) const { return kind == o.kind && k == o.k && g == o.g; }
};

std::string paren(const std::string& x) { return "(" + x + ")"; }

OptText straightOf(const OldSheet& S) {
    if (!S.D) return std::nullopt;
    const OptText w = S.W ? S.W : S.Tx;
    if (!w) return S.D;
    return paren(*S.D) + " - " + paren(*w) + " / 2";
}

std::optional<OldEdge> perfEdgeOf(const Json& pf, const Json& sheetPerf) {
    auto pick = [&](const char* key) -> OptText {
        if (auto v = textOf(pf, key)) return v;
        return textOf(sheetPerf, key);
    };
    const OptText kind = pick("edge");
    if (!kind || (*kind != "rect" && *kind != "round")) return std::nullopt;
    return OldEdge{*kind, pick("reliefFactor"), pick("gap")};
}

std::optional<OldEdge> freeEdgeOf(const OldSheet& S) {
    if (S.freeEnd && S.t != "none") return OldEdge{"free", std::nullopt, std::nullopt};
    return std::nullopt;
}

std::optional<OldEdge> sheetEdgeOf(const OldSheet& S) {
    if (auto e = freeEdgeOf(S)) return e;
    if (S.perf.is_object() && S.perf.value("enabled", true))
        if (auto e = perfEdgeOf(S.perf, Json::object())) return e;
    return std::nullopt;
}

Json edgeBlockOf(const OldEdge& e, const OldSheet& S, bool full) {
    Json b = Json::object();
    if (full) b["enabled"] = true;
    const OptText defWidth = S.Tx ? OptText("max(0.5 * " + paren(*S.Tx) + ", 0.2 mm)") : std::nullopt;
    if (e.kind == "free") {
        if (auto w = S.W ? S.W : S.Tx) b["width"] = *w;
        if (auto g = S.D ? S.D : S.Tx) b["gap"] = *g;
        b["inner"] = S.t == "round";
    } else {
        OptText width = e.k && S.Tx ? OptText("max(" + paren(*e.k) + " * " + paren(*S.Tx) + ", 0.2 mm)") : std::nullopt;
        if (!width && full) width = defWidth;
        if (width) b["width"] = *width;
        if (e.kind == "round") {
            b["inner"] = true;
            const OptText w = width ? width : defWidth, g = e.g ? e.g : S.Tx;
            if (w && g) b["gap"] = paren(*g) + " + " + paren(*w) + " / 2";
            else if (e.g) b["gap"] = *e.g;
        } else {
            const OptText g = e.g ? e.g : full ? S.Tx : std::nullopt;
            if (g) b["gap"] = *g;
            if (full) b["inner"] = false;
        }
    }
    if (full) b["overrun"] = true, b["edge"] = false;
    else if (b.contains("inner") && !b["inner"].get<bool>()) b.erase("inner");
    return b;
}

void dropOldPerfFields(Json& f) {
    if (!f.contains("perforation") || !f["perforation"].is_object()) return;
    for (const char* k : {"edge", "reliefFactor", "gap"}) f["perforation"].erase(k);
}

void migrateSheetFeatures(Json& features) {
    OldSheet S;
    for (auto& f : features) {
        if (!f.is_object() || !f.contains("type") || !f["type"].is_string()) continue;
        const std::string type = f["type"].get<std::string>();
        if (type == "sheetMetal") {
            S = OldSheet{};
            S.Tx = textOf(f, "thickness");
            if (f.contains("relief") && f["relief"].is_object() && f["relief"].contains("type")) {
                const Json r = f["relief"];
                if (r["type"].is_string()) S.t = r["type"].get<std::string>();
                S.W = textOf(r, "width"), S.D = textOf(r, "depth");
                Json n = Json::object();
                if (S.t == "none") n["enabled"] = false;
                if (S.W) n["width"] = *S.W;
                if (S.t == "round") {
                    n["bottom"] = true;
                    if (auto d = straightOf(S)) n["depth"] = *d;
                } else if (S.D) {
                    n["depth"] = *S.D;
                }
                f["relief"] = n;
            }
            if (f.contains("perforation")) S.perf = f["perforation"];
            S.freeEnd = f.contains("freeEndRelief") && f["freeEndRelief"].is_boolean() && f["freeEndRelief"].get<bool>();
            const bool old = !f.contains("neighbourTrim");
            if (old && !f.contains("edgeRelief"))
                if (auto e = sheetEdgeOf(S)) f["edgeRelief"] = edgeBlockOf(*e, S, false);
            dropOldPerfFields(f);
            f.erase("freeEndRelief");
            if (old) f["neighbourTrim"] = Json{{"enabled", true}};
            continue;
        }
        if (type != "sheetFlange" && type != "sheetBend") continue;
        const bool hem = type == "sheetFlange" && f.contains("hem");
        if (type == "sheetFlange" && f.contains("relief") && f["relief"].is_string()) {
            const std::string r = f["relief"].get<std::string>();
            if (r == S.t) {
                f.erase("relief");
            } else {
                Json n = Json::object();
                n["enabled"] = r != "none";
                if (r == "rect") {
                    n["bottom"] = false;
                    if (S.D) n["depth"] = *S.D;
                } else if (r == "round") {
                    n["bottom"] = true;
                    if (auto d = straightOf(S)) n["depth"] = *d;
                }
                f["relief"] = n;
            }
        }
        const bool oldPerf = f.contains("perforation") && f["perforation"].is_object() &&
                             (f["perforation"].contains("edge") || f["perforation"].contains("reliefFactor") || f["perforation"].contains("gap"));
        const bool oldSheet = S.freeEnd || (S.perf.is_object() && S.perf.contains("edge"));
        if (!f.contains("edgeRelief") && (oldPerf || oldSheet)) {
            std::optional<OldEdge> own = freeEdgeOf(S);
            if (!own) {
                if (f.contains("perforation") && f["perforation"].is_object()) {
                    const Json& pf = f["perforation"];
                    if (pf.value("enabled", true)) own = perfEdgeOf(pf, S.perf.is_object() ? S.perf : Json::object());
                } else if (!hem && S.perf.is_object() && S.perf.value("enabled", true)) {
                    own = perfEdgeOf(S.perf, Json::object());
                }
            }
            const std::optional<OldEdge> ref = hem ? std::nullopt : sheetEdgeOf(S);
            if (!(own == ref)) f["edgeRelief"] = own ? edgeBlockOf(*own, S, true) : Json{{"enabled", false}};
        }
        dropOldPerfFields(f);
    }
}

}

namespace {

std::vector<std::string> onePrismExtrudes(const Json& features) {
    std::vector<std::string> out;
    auto blind = [](const Json& f, const char* key) {
        const auto it = f.find(key);
        return it != f.end() && it->is_object() && it->value("type", std::string()) == "blind";
    };
    for (const auto& f : features)
        if (f.is_object() && f.value("type", std::string()) == "extrude" && f.contains("id") && f["id"].is_string() &&
            blind(f, "end") && blind(f, "end2") && !f.contains("draft") && !f.contains("draft2"))
            out.push_back(f["id"].get<std::string>());
    return out;
}

std::string withoutSideHalves(const std::string& s, const std::vector<std::string>& ids) {
    std::string out = s;
    for (const auto& id : ids) {
        const std::string head = id + ".side(";
        size_t at = 0;
        while ((at = out.find(head, at)) != std::string::npos) {
            const bool bounded = at == 0 || !(std::isalnum(static_cast<unsigned char>(out[at - 1])) || out[at - 1] == '_');
            const size_t close = out.find(')', at + head.size());
            if (!bounded || close == std::string::npos) {
                at += head.size();
                continue;
            }
            size_t end = close + 1;
            if (end < out.size() && out[end] == '#') {
                size_t k = end + 1;
                while (k < out.size() && std::isdigit(static_cast<unsigned char>(out[k]))) ++k;
                if (k > end + 1) out.erase(end, k - end);
            }
            at = end;
        }
    }
    return out;
}

void rewriteSides(Json& j, const std::vector<std::string>& ids) {
    if (j.is_string()) {
        j = withoutSideHalves(j.get<std::string>(), ids);
        return;
    }
    if (j.is_object() && j.contains("features") && j["features"].is_array()) {
        migrateTwoSidedExtrudeSides(j);
        return;
    }
    if (j.is_array()) {
        for (auto& x : j) rewriteSides(x, ids);
        return;
    }
    if (!j.is_object()) return;
    Json out = Json::object();
    for (auto it = j.begin(); it != j.end(); ++it) {
        rewriteSides(it.value(), ids);
        const std::string key = withoutSideHalves(it.key(), ids);
        if (!out.contains(key)) out[key] = std::move(it.value());
    }
    j = std::move(out);
}

}

void migrateTwoSidedExtrudeSides(Json& j) {
    if (j.is_array()) {
        for (auto& x : j) migrateTwoSidedExtrudeSides(x);
        return;
    }
    if (!j.is_object()) return;
    const auto fs = j.find("features");
    const std::vector<std::string> ids = fs != j.end() && fs->is_array() ? onePrismExtrudes(*fs) : std::vector<std::string>{};
    if (ids.empty()) {
        for (auto it = j.begin(); it != j.end(); ++it)
            if (it->is_array() || it->is_object()) migrateTwoSidedExtrudeSides(*it);
        return;
    }
    Json out = Json::object();
    for (auto it = j.begin(); it != j.end(); ++it) {
        Json v = std::move(it.value());
        if (it.key() == "features") {
            for (auto& f : v) rewriteSides(f, ids);
        } else {
            rewriteSides(v, ids);
        }
        const std::string key = withoutSideHalves(it.key(), ids);
        if (!out.contains(key)) out[key] = std::move(v);
    }
    j = std::move(out);
}

void migrateSheetSettings(Json& j) {
    if (j.is_array()) {
        for (auto& x : j) migrateSheetSettings(x);
        return;
    }
    if (!j.is_object()) return;
    if (auto fs = j.find("features"); fs != j.end() && fs->is_array()) migrateSheetFeatures(*fs);
    for (auto it = j.begin(); it != j.end(); ++it)
        if (it->is_array() || it->is_object()) migrateSheetSettings(*it);
}

namespace {

constexpr double OWNED_CUT_SYNC_TOL = 1e-9;

bool nearJson(const Json& a, const Json& b, double tol) {
    if (a.is_number() && b.is_number()) return std::abs(a.get<double>() - b.get<double>()) <= tol;
    if (a.type() != b.type()) return false;
    if (a.is_array()) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (!nearJson(a[i], b[i], tol)) return false;
        return true;
    }
    if (a.is_object()) {
        if (a.size() != b.size()) return false;
        for (auto it = a.begin(); it != a.end(); ++it)
            if (!b.contains(it.key()) || !nearJson(it.value(), b[it.key()], tol)) return false;
        return true;
    }
    return a == b;
}

Json duplicateKey(const Json& f) {
    Json k = f;
    for (const char* x : {"id", "name", "source"}) k.erase(x);
    return k;
}

void dropDuplicateCuts(Json& el) {
    if (!el.is_object() || el.value("kind", std::string()) == "assembly") return;
    if (!el.contains("features") || !el["features"].is_array()) return;
    Json kept = Json::array();
    std::map<std::string, std::string> movedTo;
    for (const auto& f : el["features"]) {
        const bool owned = f.is_object() && f.value("type", std::string()) == "connectionCut" && f.contains("owner") && f["owner"].is_object() &&
                           !f["owner"].contains("detached");
        if (owned) {
            const Json key = duplicateKey(f);
            const bool dup = std::any_of(kept.begin(), kept.end(), [&](const Json& k) {
                return k.value("type", std::string()) == "connectionCut" && k.contains("owner") && !k["owner"].contains("detached") &&
                       nearJson(duplicateKey(k), key, OWNED_CUT_SYNC_TOL);
            });
            if (dup) {
                movedTo[f.value("id", std::string())] = kept.empty() ? std::string() : kept.back().value("id", std::string());
                continue;
            }
        }
        kept.push_back(f);
    }
    if (movedTo.empty()) return;
    el["features"] = std::move(kept);
    if (el.contains("rollback") && el["rollback"].is_string())
        if (auto it = movedTo.find(el["rollback"].get<std::string>()); it != movedTo.end())
            el["rollback"] = it->second.empty() ? Json("start") : Json(it->second);
}

}

void migrateDuplicateOwnedCuts(Json& j) {
    if (!j.is_object()) return;
    if (j.contains("elements") && j["elements"].is_array())
        for (auto& el : j["elements"]) dropDuplicateCuts(el);
    if (j.contains("libraryParts") && j["libraryParts"].is_array())
        for (auto& lp : j["libraryParts"])
            if (lp.is_object() && lp.contains("document")) migrateDuplicateOwnedCuts(lp["document"]);
}

void migrateToCurrent(Json& j) {
    const auto& list = migrations();
    for (int v = j["schemaVersion"].get<int>(); v < CURRENT_SCHEMA_VERSION; ++v) {
        list[static_cast<size_t>(v)].apply(j);
        j["schemaVersion"] = v + 1;
    }
}

}
