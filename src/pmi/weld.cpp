// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "pmi/weld.h"
#include "pmi/pmi.h"

#include "base_geom/geom2.h"
#include "base_util/charconv.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>

namespace construe::pmi {

namespace {

const unsigned char kWeldTypes[] = {
#include "pmi/weld_types_data.inc"
};

std::vector<Point2> arcThrough(const Point2& a, const Point2& m, const Point2& b, int count) {
    const double d = 2 * (a.x() * (m.y() - b.y()) + m.x() * (b.y() - a.y()) + b.x() * (a.y() - m.y()));
    const double a2 = a.squaredNorm(), m2 = m.squaredNorm(), b2 = b.squaredNorm();
    const Point2 c((a2 * (m.y() - b.y()) + m2 * (b.y() - a.y()) + b2 * (a.y() - m.y())) / d,
                   (a2 * (b.x() - m.x()) + m2 * (a.x() - b.x()) + b2 * (m.x() - a.x())) / d);
    const double r = (a - c).norm();
    const double ta = std::atan2(a.y() - c.y(), a.x() - c.x());
    double tm = std::atan2(m.y() - c.y(), m.x() - c.x()), tb = std::atan2(b.y() - c.y(), b.x() - c.x());
    double sweep = geom2::ccwSweep(ta, tb);
    if (geom2::ccwSweep(ta, tm) > sweep) sweep -= 2 * std::numbers::pi;
    std::vector<Point2> out;
    for (int i = 0; i < count; ++i) {
        const double t = ta + sweep * i / (count - 1);
        out.emplace_back(c.x() + r * std::cos(t), c.y() + r * std::sin(t));
    }
    out.front() = a;
    out.back() = b;
    return out;
}

}

const Json& weldTypes() {
    static const Json t = [] {
        const std::string text(reinterpret_cast<const char*>(kWeldTypes), sizeof(kWeldTypes));
        return Json::parse(text);
    }();
    return t;
}

const Json* weldStandard(const std::string& id) {
    for (const auto& s : weldTypes()["standards"])
        if (s["id"] == id) return &s;
    return nullptr;
}

const Json* weldTypeInfo(const std::string& standard, const std::string& type) {
    const Json* s = weldStandard(standard);
    if (!s) return nullptr;
    for (const auto& t : (*s)["types"])
        if (t["type"] == type) return &t;
    return nullptr;
}

bool weldSpotType(const Json& type) { return type.is_object() && type.value("spot", false); }

bool weldSeamType(const Json& type) { return type.is_object() && type.value("seam", false); }

std::string weldJoining(const Json& w) {
    const Json* s = weldStandard(w.value("standard", std::string()));
    return s ? s->value("joining", std::string()) : std::string();
}

std::optional<WeldSpotMinimum> weldSpotMinimum(const std::string& process, const std::string& group, double s) {
    if (!(s > 0)) return std::nullopt;
    const Json* st = weldStandard("gost15878");
    if (!st || !st->contains("sizes")) return std::nullopt;
    std::optional<WeldSpotMinimum> best;
    for (const auto& r : (*st)["sizes"]) {
        if (r["process"] != process || r["group"] != group) continue;
        const double top = r["s"].get<double>();
        if (top < s - 1e-12 || (best && best->s <= top)) continue;
        WeldSpotMinimum m;
        m.s = top;
        m.d = r["d"].get<double>();
        m.overlapSteel = r["B"][0].get<double>();
        m.overlapLight = r["B"][1].get<double>();
        if (r.contains("t")) m.pitch = r["t"].get<double>();
        if (r.contains("c")) m.rows = r["c"].get<double>();
        best = m;
    }
    return best;
}

const char* weldRefKey(const Json& w) {
    for (const char* key : {"points", "facePoints", "faces"})
        if (w.contains(key)) return key;
    return "edges";
}

std::optional<WeldViolation> weldViolation(const Json& w) {
    auto bad = [](const std::string& name, const std::string& detail, std::vector<std::string> allowed = {}) {
        return std::optional<WeldViolation>(WeldViolation{name, detail, std::move(allowed)});
    };
    const std::string standard = w.value("standard", std::string());
    const Json* s = weldStandard(standard);
    if (!s) {
        std::vector<std::string> ids;
        for (const auto& x : weldTypes()["standards"]) ids.push_back(x["id"]);
        return bad("standard", "unknown standard", ids);
    }
    const std::string typeName = w.value("type", std::string());
    const Json* t = weldTypeInfo(standard, typeName);
    if (!t) {
        std::vector<std::string> types;
        for (const auto& x : (*s)["types"]) types.push_back(x["type"]);
        return bad("type", "not a type of standard " + standard, types);
    }
    if (w.contains("process")) {
        bool known = false;
        std::vector<std::string> codes;
        for (const auto& p : (*s)["processes"]) {
            known = known || p["code"] == w["process"];
            codes.push_back(p["code"]);
        }
        if (!known) return bad("process", "not a process of standard " + standard, codes);
    }
    const std::string leg = (*t)["leg"];
    if (leg == "none" && w.contains("leg")) return bad("leg", "not allowed for type " + typeName);
    if (leg == "required" && !w.contains("leg")) return bad("leg", "required for type " + typeName);
    if (w.contains("intermittent") && w["intermittent"].value("pattern", std::string()) == "staggered" && (*t)["sides"].get<int>() == 1)
        return bad("intermittent", "staggered not allowed for the one-sided type " + typeName, {"chain"});
    if (w.value("allAround", false) && w.value("openLine", false)) return bad("openLine", "not allowed with allAround");
    if (w.contains("reverse")) {
        const Json& r = w["reverse"];
        if ((*t)["sides"].get<int>() != 2) return bad("reverse", "not allowed for the one-sided type " + typeName);
        if (!r.is_object() || r.empty()) return bad("reverse", "at least one field");
        if (leg == "none" && r.contains("leg")) return bad("reverse", "leg not allowed for type " + typeName);
    }
    const bool spot = weldSpotType(*t), seam = weldSeamType(*t);
    if ((spot || seam) != w.contains("diameter"))
        return bad("diameter", (spot || seam ? "required for type " : "not allowed for type ") + typeName);
    if (spot)
        for (const char* key : {"intermittent", "allAround", "openLine"})
            if (w.contains(key)) return bad(key, "not allowed for type " + typeName);
    if (seam && w.contains("intermittent")) return bad("intermittent", "not allowed for type " + typeName);
    const bool line = w.contains("edges") || w.contains("faces"), single = w.contains("points") || w.contains("facePoints");
    if (spot) {
        if ((!single && !line) || (w.contains("points") && line))
            return bad("points", "exactly one of points, edges, faces", {"points", "edges", "faces"});
        if (w.contains("facePoints") && line) return bad("facePoints", "not allowed with edges or faces", {"points", "facePoints"});
        if (w.contains("spacing") != line) return bad("spacing", line ? "required with edges or faces" : "not allowed with points");
        if (w.contains("facePoints"))
            for (const auto& p : w["facePoints"])
                if (!p.is_object() || p.contains("at") == p.contains("sketchPoint"))
                    return bad("facePoints", "exactly one of at, sketchPoint", {"at", "sketchPoint"});
    } else {
        if (w.contains("points")) return bad("points", "not allowed for type " + typeName, {"edges", "faces"});
        if (w.contains("facePoints")) return bad("facePoints", "not allowed for type " + typeName, {"edges", "faces"});
        if (w.contains("spacing")) return bad("spacing", "not allowed for type " + typeName);
    }
    if (w.contains("group") && standard != "gost15878") return bad("group", "not allowed for standard " + standard);
    const bool joining = s->contains("joining");
    if (w.contains("requirement") && !joining) return bad("requirement", "only for soldering and gluing");
    if (joining)
        for (const char* key : {"intermittent", "removeReinforcement", "smooth", "roughness", "reverse", "field", "side"})
            if (w.contains(key)) return bad(key, "not allowed for soldering and gluing");
    if (!single && w.contains("edges") == w.contains("faces"))
        return bad(w.contains("faces") ? "faces" : "edges", "exactly one of edges, faces", {"edges", "faces"});
    if (w.contains("faces") && w["faces"].size() < 2) return bad("faces", "two faces at least");
    for (const char* key : {"edges", "faces", "points"}) {
        if (!w.contains(key)) continue;
        std::set<std::string> seen;
        for (const auto& e : w[key])
            if (e.is_string() && !seen.insert(e.get<std::string>()).second) return bad(key, "repeated reference");
    }
    if (w.contains("facePoints")) {
        std::set<std::string> seen;
        for (const auto& p : w["facePoints"])
            if (!seen.insert(Json::array({p.value("face", Json()), p.value("at", Json()), p.value("sketchPoint", Json::object()).value("sketch", Json()),
                                          p.value("sketchPoint", Json::object()).value("entity", Json())}).dump()).second)
                return bad("facePoints", "repeated point");
    }
    return std::nullopt;
}

std::optional<std::string> weldCheck(const Json& w) {
    if (auto v = weldViolation(w)) return v->name;
    return std::nullopt;
}

std::vector<WeldLabelItem> weldLabel(const Json& w, const WeldTexts& texts) {
    std::vector<WeldLabelItem> out;
    std::string t;
    auto flush = [&] {
        if (!t.empty()) out.push_back({WeldLabelItem::Kind::Text, t, {}});
        t.clear();
    };
    auto glyph = [&](const char* g) {
        flush();
        out.push_back({WeldLabelItem::Kind::Glyph, {}, g});
    };
    const std::string standard = w.value("standard", std::string());
    const Json* s = weldStandard(standard);
    if (s && s->contains("joining")) {
        if (w.contains("requirement") && w["requirement"].is_number_integer())
            out.push_back({WeldLabelItem::Kind::Text, "\xD0\xBF. " + std::to_string(w["requirement"].get<int>()), {}});
        return out;
    }
    if (!texts.noStandard) t = (s ? (*s)["designation"].get<std::string>() : standard) + "-";
    t += w.value("type", std::string());
    if (w.contains("process")) t += "-" + w["process"].get<std::string>();
    if (w.contains("leg")) {
        t += "-";
        glyph("leg");
        t = texts.leg.value_or("?");
    }
    if (w.contains("intermittent")) {
        const bool staggered = w["intermittent"].value("pattern", std::string()) == "staggered";
        t += "-" + texts.length.value_or("?");
        if (staggered) {
            t += "Z" + texts.pitch.value_or("?");
        } else {
            glyph("chain");
            t = texts.pitch.value_or("?");
        }
    }
    if (w.contains("diameter")) t += "-" + texts.diameter.value_or("?");
    if (w.contains("spacing") && w["spacing"].is_object()) {
        if (w["spacing"].value("pattern", std::string()) == "staggered") {
            t += "Z" + texts.pitch.value_or("?");
        } else {
            glyph("chain");
            t = texts.pitch.value_or("?");
        }
    }
    flush();
    if (w.value("removeReinforcement", false)) glyph("removeReinforcement");
    if (w.value("smooth", false)) glyph("smooth");
    if (w.value("openLine", false)) glyph("openLine");
    if (w.contains("roughness") && w["roughness"].is_object()) {
        glyph("roughness");
        t = roughnessText(w["roughness"]);
        flush();
    }
    return out;
}

std::vector<WeldLabelItem> weldReverseLabel(const Json& w, const WeldTexts& texts) {
    std::vector<WeldLabelItem> out;
    if (!w.contains("reverse") || !w["reverse"].is_object()) return out;
    const Json& r = w["reverse"];
    if (r.contains("leg")) {
        out.push_back({WeldLabelItem::Kind::Glyph, {}, "leg"});
        out.push_back({WeldLabelItem::Kind::Text, texts.reverseLeg.value_or("?"), {}});
    }
    if (r.value("removeReinforcement", false)) out.push_back({WeldLabelItem::Kind::Glyph, {}, "removeReinforcement"});
    if (r.value("smooth", false)) out.push_back({WeldLabelItem::Kind::Glyph, {}, "smooth"});
    return out;
}

std::string weldLineText(const Json& w, const WeldTexts& texts) {
    std::string out = weldLabelText(weldLabel(w, texts));
    const auto rev = weldReverseLabel(w, texts);
    if (!rev.empty()) out += " | " + weldLabelText(rev);
    return out;
}

std::string weldLabelText(const std::vector<WeldLabelItem>& items) {
    std::string out;
    for (const auto& i : items) {
        if (i.kind == WeldLabelItem::Kind::Text) out += i.text;
        else if (i.glyph == "leg") out += "⊿";
        else if (i.glyph == "removeReinforcement") out += "⌒";
        else if (i.glyph == "smooth") out += "◡";
        else if (i.glyph == "openLine") out += "⊐";
        else if (i.glyph == "chain") out += "/";
        else if (i.glyph == "roughness") out += "√";
    }
    return out;
}

WeldGlyph weldGlyph(const std::string& kind) {
    WeldGlyph g;
    if (kind == "leg") {
        g.glyph.polylines.push_back({{0.1, 0}, {0.9, 0}, {0.1, 1.0}, {0.1, 0}});
        g.advance = 1.0;
    } else if (kind == "roughness") {
        const double c = 1 / std::tan(std::numbers::pi / 3);
        const double x0 = 0.1 + c;
        g.glyph.polylines.push_back({{0.1, 1.0}, {x0, 0}, {x0 + 1.6 * c, 1.6}});
        g.glyph.polylines.push_back({{0.1, 1.0}, {x0 + c, 1.0}});
        g.advance = 1.8;
    } else if (kind == "removeReinforcement") {
        g.glyph.circles.push_back({{1.1, 0.5}, 0.5});
        g.glyph.polylines.push_back({{0.1, 0}, {2.1, 0}});
        g.advance = 2.2;
    } else if (kind == "smooth") {
        g.glyph.polylines.push_back({{0.1, 0}, {2.3, 0}});
        g.glyph.polylines.push_back(arcThrough({0.2, 1.0}, {0.7, 0}, {1.2, 1.0}, 9));
        g.glyph.polylines.push_back(arcThrough({1.2, 1.0}, {1.7, 0}, {2.2, 1.0}, 9));
        g.advance = 2.4;
    } else if (kind == "openLine") {
        g.glyph.polylines.push_back({{0.2, 1.0}, {2.2, 1.0}, {2.2, 0}, {0.2, 0}});
        g.advance = 2.4;
    } else if (kind == "chain") {
        g.glyph.polylines.push_back({{0.1, 0}, {0.1 + 1.0 / std::tan(std::numbers::pi / 3), 1.0}});
        g.advance = 0.8;
    } else if (kind == "solder") {
        g.glyph.polylines.push_back(arcThrough({-0.5, 0}, {0, 0.5}, {0.5, 0}, 9));
    } else if (kind == "glue") {
        g.glyph.polylines.push_back({{-0.3, -0.5}, {-0.3, 0.5}});
        g.glyph.polylines.push_back({{0.3, 0.5}, {-0.3, 0}, {0.3, -0.5}});
    }
    return g;
}

Glyph weldOpenLineGlyph() { return weldGlyph("openLine").glyph; }

Glyph weldFlagGlyph(bool withCircle) {
    const double y0 = withCircle ? WELD_CIRCLE_R : 0;
    Glyph g;
    g.polylines.push_back({{0, y0}, {0, y0 + 1.0}});
    g.polylines.push_back({{0, y0 + 1.0}, {-0.7, y0 + 1.0}});
    return g;
}

std::vector<std::string> weldIsoSymbols(const Json& type) {
    if (!type.is_object()) return {};
    if (weldSpotType(type)) return {"spot"};
    if (weldSeamType(type)) return {"seam"};
    const std::string joint = type.value("joint", std::string()), leg = type.value("leg", std::string());
    const int bevel = type.value("bevel", 0);
    if (type.value("description", std::string()).find("отбортов") != std::string::npos) return {};
    if (leg == "required") return {"fillet"};
    if (bevel == 2) return {"v"};
    if (bevel == 1) return {"bevel"};
    if (joint == "butt") return {"square"};
    if (leg == "optional") return {"bevel"};
    return {};
}

namespace {

std::optional<double> numberOf(const std::optional<std::string>& text) {
    if (!text) return std::nullopt;
    std::string t = *text;
    for (char& c : t)
        if (c == ',') c = '.';
    double v = 0;
    const auto r = parseDouble(t.data(), t.data() + t.size(), v);
    if (r.ec != std::errc() || r.ptr != t.data() + t.size()) return std::nullopt;
    return v;
}

}

std::optional<WeldIso> weldIso(const Json& w, const WeldTexts& texts) {
    const Json* type = weldTypeInfo(w.value("standard", std::string()), w.value("type", std::string()));
    if (!type) return std::nullopt;
    const auto symbols = weldIsoSymbols(*type);
    if (symbols.empty()) return std::nullopt;
    WeldIso out;
    out.centered = symbols.front() == "spot" || symbols.front() == "seam";
    const bool fillet = std::find(symbols.begin(), symbols.end(), "fillet") != symbols.end();
    auto side = [&](const Json& src, const std::optional<std::string>& legText) {
        WeldIsoSide sd;
        sd.symbols = symbols;
        if (out.centered) sd.size = texts.diameter.value_or("?");
        else if (fillet && src.contains("leg")) sd.size = "z" + legText.value_or("?");
        if (src.value("removeReinforcement", false)) sd.contour.push_back("flush");
        if (src.value("smooth", false)) sd.contour.push_back("smooth");
        return sd;
    };
    out.arrow = side(w, texts.leg);
    if (!out.centered && (*type).value("sides", 1) == 2) {
        if (w.contains("reverse") && w["reverse"].is_object()) {
            Json r = w["reverse"];
            if (!r.contains("leg") && w.contains("leg")) r["leg"] = w["leg"];
            out.other = side(r, r.contains("leg") && w["reverse"].contains("leg") ? texts.reverseLeg : texts.leg);
        } else {
            out.other = side(w, texts.leg);
        }
    }
    std::string length;
    if (w.contains("intermittent") && w["intermittent"].is_object()) {
        const auto l = numberOf(texts.length), t = numberOf(texts.pitch);
        const std::string e = l && t ? formatNumber(*t - *l, WELD_DECIMALS) : "?";
        length = texts.length.value_or("?") + " (" + e + ")";
        out.staggered = w["intermittent"].value("pattern", std::string()) == "staggered";
    } else if (w.contains("spacing") && w["spacing"].is_object()) {
        length = "(" + texts.pitch.value_or("?") + ")";
        out.staggered = w["spacing"].value("pattern", std::string()) == "staggered";
    }
    out.arrow.length = length;
    if (out.other) out.other->length = length;
    if (w.contains("roughness") && w["roughness"].is_object()) out.arrow.roughness = roughnessText(w["roughness"]);
    if (w.contains("process")) out.tail = w["process"].get<std::string>();
    return out;
}

WeldGlyph weldIsoGlyph(const std::string& kind) {
    WeldGlyph g;
    if (kind == "fillet") {
        g.glyph.polylines.push_back({{0, 0}, {0, 1.0}, {1.0, 0}, {0, 0}});
        g.advance = 1.0;
    } else if (kind == "square") {
        g.glyph.polylines.push_back({{0.25, 0}, {0.25, 1.0}});
        g.glyph.polylines.push_back({{0.75, 0}, {0.75, 1.0}});
        g.advance = 1.0;
    } else if (kind == "bevel") {
        g.glyph.polylines.push_back({{0.25, 0}, {0.25, 1.0}});
        g.glyph.polylines.push_back({{0.25, 0}, {0.85, 1.0}});
        g.advance = 1.0;
    } else if (kind == "v") {
        g.glyph.polylines.push_back({{0, 1.0}, {0.5, 0}, {1.0, 1.0}});
        g.advance = 1.0;
    } else if (kind == "spot") {
        g.glyph.circles.push_back({{0.5, 0}, 0.5});
        g.advance = 1.0;
    } else if (kind == "seam") {
        g.glyph.circles.push_back({{0.7, 0}, 0.5});
        g.glyph.polylines.push_back({{0, 0.25}, {1.4, 0.25}});
        g.glyph.polylines.push_back({{0, -0.25}, {1.4, -0.25}});
        g.advance = 1.4;
    } else if (kind == "flush") {
        g.glyph.polylines.push_back({{0, 0}, {1.0, 0}});
        g.advance = 1.0;
    } else if (kind == "smooth") {
        g.glyph.polylines.push_back({{0.5, 0}, {0.5, 1.0}});
        g.glyph.polylines.push_back(arcThrough({0, 0.5}, {0.25, 0.07}, {0.5, 0}, 9));
        g.glyph.polylines.push_back(arcThrough({0.5, 0}, {0.75, 0.07}, {1.0, 0.5}, 9));
        g.advance = 1.0;
    } else if (kind == "stagger") {
        g.glyph.polylines.push_back({{0, 1.0}, {0.6, 1.0}, {0, -1.0}, {0.6, -1.0}});
        g.advance = 0.8;
    } else if (kind == "flag") {
        g.glyph.polylines.push_back({{0, 0}, {0, 2.0}});
        g.glyph.filled.push_back({{0, 2.0}, {1.0, 1.6}, {0, 1.2}});
    } else if (kind == "tail") {
        g.glyph.polylines.push_back({{0, 0}, {0.7, 0.7}});
        g.glyph.polylines.push_back({{0, 0}, {0.7, -0.7}});
        g.advance = 0.9;
    }
    return g;
}

}
