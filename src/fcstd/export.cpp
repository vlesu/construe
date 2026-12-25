// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fcstd/export_internal.h"
#include "fcstd/expressions.h"

#include "base_util/number_format.h"
#include "fcstd/brep_index.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "io_mesh/zip.h"
#include "kernel/kernel_topology.h"
#include "regen/tables.h"

#include <algorithm>
#include <functional>
#include <set>
#include <cmath>
#include <numbers>

namespace construe::fcstd {

namespace xp {

regen::StatePtr Ctx::stateAfter(const std::string& featureId) const {
    if (!regen) return nullptr;
    auto it = regen->after.find(featureId);
    if (it == regen->after.end()) return nullptr;
    return it->second;
}

const WrittenShape& Ctx::shapeAfter(const std::string& featureId) {
    auto it = written.find(featureId);
    if (it != written.end()) return it->second;
    WrittenShape w;
    auto st = stateAfter(featureId);
    if (st && !st->bodies.empty()) {
        kernel::Shape s = st->bodies[0].shape;
        if (st->bodies.size() > 1) {
            std::vector<kernel::Shape> shapes;
            for (const auto& b : st->bodies) shapes.push_back(b.shape);
            s = kernel::booleans(k).combine(shapes).shape;
        }
        if (auto t = kernel::exchange(k).shapeToBrep(s)) {
            w.text = *t;
            if (auto back = kernel::exchange(k).shapeFromBrep(w.text)) w.shape = *back;
            w.index = brepIndex(w.text);
        }
    }
    return written[featureId] = std::move(w);
}

std::string Ctx::shapePart(const std::string& object, const std::string& featureId) {
    const WrittenShape& w = shapeAfter(featureId);
    if (w.text.empty()) return {};
    const std::string file = object + ".Shape.brp";
    parts[file] = w.text;
    return file;
}

namespace {

double sizeTol(double size) { return FCSTD_MATCH_TOL * std::max(1.0, size); }

}

std::optional<std::vector<std::string>> Ctx::edgeSubs(const std::vector<std::string>& ourNames) {
    auto st = stateAfter(prevFeature);
    if (!st || prevSolid.empty()) return std::nullopt;
    if (!staticBase) {
        std::vector<std::string> out;
        for (const auto& n : ourNames) {
            auto el = byNames ? edgeElement(*this, n) : std::nullopt;
            if (!el || el->first != prevSolid) {
                needBase = true;
                return std::nullopt;
            }
            const std::string sub = ";" + el->second + ".";
            if (std::find(out.begin(), out.end(), sub) == out.end()) out.push_back(sub);
        }
        return out;
    }
    const WrittenShape& w = shapeAfter(prevFeature);
    if (!w.shape || !w.index) return std::nullopt;
    std::map<int, int> edgeN;
    for (size_t n = 0; n < w.index->edgeKernel.size(); ++n)
        if (w.index->edgeKernel[n] >= 0 && !edgeN.count(w.index->edgeKernel[n])) edgeN[w.index->edgeKernel[n]] = int(n) + 1;
    if (int(edgeN.size()) != kernel::topology(k).counts(*w.shape).edges) return std::nullopt;
    std::vector<std::string> out;
    for (const auto& name : ourNames) {
        const auto r = naming::resolve(name, naming::EntityKind::Edge, st->names);
        if (naming::refFate(r, true) != naming::RefFate::Resolved) return std::nullopt;
        for (const auto& ent : r.entities) {
            const auto& e = st->names.edges[size_t(ent.index)];
            const auto& body = st->bodies[size_t(e.body)].shape;
            for (int ke : e.kernelEdges) {
                const Point3 mid = kernel::measure(k).edgeMidpoint(body, ke);
                const double len = kernel::measure(k).edgeLength(body, ke);
                int found = -1;
                for (const auto& [j, n] : edgeN) {
                    if (std::abs(kernel::measure(k).edgeLength(*w.shape, j) - len) > sizeTol(len)) continue;
                    if ((kernel::measure(k).edgeMidpoint(*w.shape, j) - mid).norm() > sizeTol(len)) continue;
                    found = n;
                    break;
                }
                if (found < 0) return std::nullopt;
                const std::string sub = "Edge" + std::to_string(found);
                if (std::find(out.begin(), out.end(), sub) == out.end()) out.push_back(sub);
            }
        }
    }
    return out;
}

std::optional<std::vector<std::string>> Ctx::faceSubs(const std::vector<std::string>& ourNames) {
    auto st = stateAfter(prevFeature);
    if (!st || prevSolid.empty()) return std::nullopt;
    if (!staticBase) {
        std::vector<std::string> out;
        for (const auto& n : ourNames) {
            auto el = byNames ? faceElement(*this, n, false) : std::nullopt;
            if (!el || el->link.object != prevSolid) {
                needBase = true;
                return std::nullopt;
            }
            if (std::find(out.begin(), out.end(), el->link.sub) == out.end()) out.push_back(el->link.sub);
        }
        return out;
    }
    const WrittenShape& w = shapeAfter(prevFeature);
    if (!w.shape || !w.index || w.index->faces != kernel::topology(k).counts(*w.shape).faces) return std::nullopt;
    std::vector<std::string> out;
    for (const auto& name : ourNames) {
        const auto r = naming::resolve(name, naming::EntityKind::Face, st->names);
        if (naming::refFate(r, true) != naming::RefFate::Resolved) return std::nullopt;
        for (const auto& ent : r.entities) {
            const auto& fe = st->names.faces[size_t(ent.index)];
            const auto& body = st->bodies[size_t(fe.body)].shape;
            const auto si = kernel::geometry(k).faceSurface(body, fe.face);
            const double area = kernel::measure(k).faceArea(body, fe.face);
            const Point3 cen = kernel::measure(k).faceCentroid(body, fe.face);
            const double tol = sizeTol(std::sqrt(area));
            int found = -1;
            for (int j = 0; j < w.index->faces; ++j) {
                const auto sj = kernel::geometry(k).faceSurface(*w.shape, j);
                if (sj.kind != si.kind) continue;
                if (std::abs(kernel::measure(k).faceArea(*w.shape, j) - area) > tol * std::max(1.0, std::sqrt(area))) continue;
                if ((kernel::measure(k).faceCentroid(*w.shape, j) - cen).norm() > tol) continue;
                found = j + 1;
                break;
            }
            if (found < 0) return std::nullopt;
            const std::string sub = "Face" + std::to_string(found);
            if (std::find(out.begin(), out.end(), sub) == out.end()) out.push_back(sub);
        }
    }
    return out;
}

std::optional<double> Ctx::value(const std::string& text, std::optional<expr::Dim> expected) {
    auto q = expr::evaluateField(text, expected, vars.env(), units);
    if (!q) return std::nullopt;
    return q->value;
}

void Ctx::note(const std::string& n) {
    if (std::find(notes.begin(), notes.end(), n) == notes.end()) notes.push_back(n);
}

std::optional<std::string> Ctx::binding(const std::string& text, std::optional<expr::Dim> expected, const std::string& field, bool inSheet) {
    auto ast = expr::parse(text);
    if (!ast || expr::references(*ast).empty()) return std::nullopt;
    auto fc = translateExpression(*this, text, inSheet);
    if (!fc) {
        note("expressionFixed:" + field);
        return std::nullopt;
    }
    if (expected && !expected->dimensionless()) {
        auto q = expr::evaluateField(text, std::nullopt, vars.env(), units);
        if (q && q->dim.dimensionless()) {
            if (*expected == expr::LENGTH && units.length != expr::LengthUnit::mm)
                *fc = "(" + *fc + ") * 1 " + expr::lengthUnitName(units.length);
            else if (*expected == expr::ANGLE && units.angle != expr::AngleUnit::deg)
                *fc = "(" + *fc + ") * 1 " + expr::angleUnitName(units.angle);
        }
    }
    return fc;
}

namespace {

bool identStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool identChar(char c) { return identStart(c) || (c >= '0' && c <= '9'); }

}

std::optional<std::string> translateExpression(const Ctx& c, const std::string& s, bool inSheet) {
    auto variable = [&](const std::string& w) -> std::optional<std::string> {
        auto it = c.aliasOf.find(w);
        if (it == c.aliasOf.end()) return std::nullopt;
        auto own = c.sheetOf.find(w);
        const std::string& sheet = own == c.sheetOf.end() ? c.sheet : own->second;
        return inSheet && sheet == c.sheet ? it->second : sheet + "." + it->second;
    };
    return detail::toFreecadExpression(s, variable, c.units.angle == expr::AngleUnit::deg);
}

write::Placement originPlacement(const std::string& role) {
    write::Placement p;
    const double h = 0.5, r = std::sqrt(0.5);
    if (role == "Y_Axis" || role == "YZ_Plane") p.rotation = Eigen::Quaterniond(h, h, h, h);
    else if (role == "Z_Axis") p.rotation = Eigen::Quaterniond(h, h, -h, h);
    else if (role == "XZ_Plane") p.rotation = Eigen::Quaterniond(r, r, 0, 0);
    return p;
}

std::string datumPlaneRole(const std::string& datum) {
    return datum == "plane:front" ? "XY_Plane" : datum == "plane:top" ? "XZ_Plane" : "YZ_Plane";
}

namespace {

bool isCellAddressLike(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && ((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z'))) ++i;
    if (i == 0 || i > 3 || i == s.size()) return false;
    for (size_t j = i; j < s.size(); ++j)
        if (s[j] < '0' || s[j] > '9') return false;
    return true;
}

const std::set<std::string> FC_RESERVED = {
    "nm", "um", "mm", "cm", "dm", "m", "km", "mil", "in", "ft", "thou", "yd", "mi", "mph", "sqft", "cft", "deg", "rad", "gon",
    "M", "s", "min", "h", "A", "mA", "kA", "MA", "K", "mK", "uK", "mol", "mmol", "cd", "g", "mg", "kg", "t", "lb", "oz", "st",
    "cwt", "N", "kN", "MN", "mN", "uN", "Pa", "kPa", "MPa", "GPa", "psi", "ksi", "bar", "mbar", "Torr", "mTorr", "uTorr",
    "J", "kJ", "Ws", "kWh", "W", "mW", "kW", "VA", "V", "mV", "kV", "C", "F", "pF", "nF", "uF", "mF", "ohm", "Ohm", "kOhm",
    "MOhm", "S", "mS", "kS", "uS", "H", "mH", "uH", "T", "mT", "uT", "G", "Wb", "Hz", "kHz", "MHz", "GHz", "THz", "l", "ml",
    "yr", "eV", "keV", "MeV", "cal", "kcal", "lbf", "kip", "ms", "us", "ns", "pi", "e", "sin", "cos", "tan", "asin", "acos",
    "atan", "atan2", "sqrt", "abs", "min", "max", "floor", "ceil", "round", "trunc", "exp", "log", "log10", "pow", "mod",
    "sinh", "cosh", "tanh", "hypot", "cath", "sum", "average", "count", "stddev", "create", "list", "tuple", "vector",
    "matrix", "rotation", "placement", "str", "href", "hiddenref", "parseunit", "translationm", "rotationx", "rotationy",
    "rotationz", "minvert", "mscale", "mrotate", "mrotatex", "mrotatey", "mrotatez", "mtranslate", "cross", "dot", "angle",
    "normalize", "scale", "length", "area", "volume", "True", "False", "None"};

bool validAlias(const std::string& s) {
    if (s.empty() || !identStart(s[0])) return false;
    for (char ch : s)
        if (!identChar(ch)) return false;
    return !isCellAddressLike(s) && !FC_RESERVED.count(s);
}

std::string numberText(double v) { return canonicalNumber(detail::roundValue(v)); }

std::string columnLetters(size_t n) {
    std::string out;
    for (++n; n > 0; n = (n - 1) / 26) out.insert(out.begin(), char('A' + (n - 1) % 26));
    return out;
}

std::string fixedContent(double val, const expr::Dim& dim) {
    if (dim == expr::LENGTH) return "=" + numberText(val) + " mm";
    if (dim == expr::ANGLE) return "=" + numberText(val * 180 / std::numbers::pi) + " deg";
    return "=" + numberText(val);
}

const std::string HOLDER = "ConstrueHolderBodyOfTheTable";

void exportVariantTable(Ctx& c, const doc::VariantTable& t, const std::string& sheet, const std::vector<const doc::Variable*>& cols) {
    std::vector<std::string> notes;
    auto note = [&](const std::string& n) {
        if (std::find(notes.begin(), notes.end(), n) == notes.end()) notes.push_back(n);
    };
    size_t active = 0;
    for (size_t i = 0; i < t.variants.size(); ++i)
        if (t.variants[i].name == t.active) active = i;
    std::vector<write::Cell> cells;
    for (size_t j = 0; j < cols.size(); ++j) {
        const std::string col = columnLetters(j + 1);
        cells.push_back({col + "1", "=." + col + std::to_string(active + 2), c.aliasOf.at(cols[j]->name)});
    }
    std::vector<std::string> names;
    for (size_t i = 0; i < t.variants.size(); ++i) {
        const auto& row = t.variants[i];
        names.push_back(row.name);
        const std::string r = std::to_string(i + 2);
        cells.push_back({"A" + r, "'" + row.name, ""});
        for (size_t j = 0; j < cols.size(); ++j) {
            const doc::Variable& v = *cols[j];
            const auto k = size_t(std::find(t.columns.begin(), t.columns.end(), v.id) - t.columns.begin());
            const std::string text = k < row.values.size() ? row.values[k] : v.expr;
            std::string content;
            if (v.type == "string") {
                content = "'" + text;
            } else if (auto fc = translateExpression(c, text, false)) {
                content = "=" + *fc;
            } else {
                note("expressionFixed:" + row.name + "/" + v.name);
                auto q = expr::evaluateField(text, std::nullopt, c.vars.env(), c.units);
                content = q ? fixedContent(q->value, q->dim) : "=0";
            }
            cells.push_back({columnLetters(j + 1) + r, content, ""});
        }
    }
    const std::string last = columnLetters(cols.size());
    const bool held = c.holderOfTable.count(t.id) > 0;
    const std::string pick = held ? " + str(hiddenref(" + HOLDER + ".Configuration) + 2)" : " + str(hiddenref(Configuration) + 2)";
    write::Object o;
    o.name = sheet;
    o.type = "Spreadsheet::Sheet";
    const std::pair<std::string, std::string> bind{".cells.Bind.B1." + last + "1", "tuple(.cells; <<B>>" + pick + "; <<" + last + ">>" + pick + ")"};
    if (held) {
        o.props = {write::expressions({bind}), write::string("Label", t.name), write::cells(cells)};
        c.heldSheets.push_back({sheet, t.id, t.name, int(active), names});
    } else {
        o.props = {write::dynamic(write::enumeration("Configuration", int(active), names), "ConfigTable"),
                   write::expressions({{".Configuration.Enum", "cells[<<A2:|>>]"}, bind}), write::string("Label", t.name), write::cells(cells)};
    }
    c.objects.push_back(o);
    c.report.push_back({t.id, t.name, "variantTable", notes.empty() ? ReportKind::Transferred : ReportKind::Approximate, notes, sheet});
}

void exportVariables(Ctx& c) {
    std::vector<write::Cell> cells;
    std::set<std::string> aliases;
    for (const auto& v : c.d.variables()) {
        std::string alias = v.name;
        while (!validAlias(alias) || aliases.count(alias)) alias += "_";
        aliases.insert(alias);
        c.aliasOf[v.name] = alias;
    }
    struct TableSheet {
        const doc::VariantTable* t;
        std::string sheet;
        std::vector<const doc::Variable*> cols;
    };
    std::vector<TableSheet> tables;
    std::set<std::string> inTables;
    for (const auto& t : c.d.variantTables()) {
        TableSheet ts{&t, {}, {}};
        for (const auto& id : t.columns)
            for (const auto& v : c.d.variables())
                if (v.id == id) ts.cols.push_back(&v);
        if (ts.cols.empty() || t.variants.empty()) continue;
        for (const auto* v : ts.cols) inTables.insert(v->name);
        tables.push_back(ts);
    }
    const bool plain = inTables.size() < c.d.variables().size();
    if (plain) c.sheet = c.names.take("Variables");
    for (auto& ts : tables) {
        ts.sheet = c.names.take("Spreadsheet");
        for (const auto* v : ts.cols) c.sheetOf[v->name] = ts.sheet;
    }
    int row = 1;
    for (const auto& v : c.d.variables()) {
        const std::string& alias = c.aliasOf.at(v.name);
        c.notes.clear();
        if (alias != v.name) c.note("aliasRenamed:" + alias);
        if (v.type == "list") c.note("listAsValue");
        const auto own = c.sheetOf.find(v.name);
        if (own == c.sheetOf.end()) {
            const std::string text = c.d.effectiveExpr(v);
            std::string content;
            if (v.type == "string") {
                content = "'" + text;
            } else if (auto fc = translateExpression(c, text, true)) {
                content = "=" + *fc;
            } else {
                c.note("expressionFixed:" + v.name);
                const auto* e = c.vars.find(v.name);
                content = fixedContent(e && e->value ? e->value->value : 0, e && e->value ? e->value->dim : expr::DIMLESS);
            }
            cells.push_back({"A" + std::to_string(row), "'" + v.name, ""});
            cells.push_back({"B" + std::to_string(row), content, alias});
            ++row;
        }
        const std::string& sheet = own == c.sheetOf.end() ? c.sheet : own->second;
        c.report.push_back({v.id, v.name, "variable", c.notes.empty() ? ReportKind::Transferred : ReportKind::Approximate, c.notes,
                            sheet + "." + alias});
    }
    if (plain) {
        write::Object o;
        o.name = c.sheet;
        o.type = "Spreadsheet::Sheet";
        o.props = {write::string("Label", "Variables"), write::cells(cells)};
        c.objects.push_back(o);
    }
    for (const auto& ts : tables) exportVariantTable(c, *ts.t, ts.sheet, ts.cols);
}

std::set<std::string> holeOnlySketches(const doc::Element& el) {
    std::map<std::string, int> holes, others;
    for (const auto& fp : el.features()) {
        const auto j = doc::featureToJsonValue(*fp);
        auto use = [&](const Json& v) {
            if (v.is_string()) (fp->type() == doc::FeatureType::Hole ? holes : others)[v.get<std::string>()]++;
        };
        if (j.contains("sketch")) use(j["sketch"]);
        if (j.contains("path") && j["path"].is_object() && j["path"].contains("sketch")) use(j["path"]["sketch"]);
        if (j.contains("sections"))
            for (const auto& s : j["sections"])
                if (s.contains("sketch")) use(s["sketch"]);
        if (j.contains("axis") && j["axis"].is_object() && j["axis"].contains("sketchLine")) (void)0;
    }
    std::set<std::string> out;
    for (const auto& [n, cnt] : holes)
        if (!others.count(n)) out.insert(n);
    return out;
}

struct Attempt {
    bool ok = true;
    int failedAt = -1;
    std::string reason;
};

}

std::optional<uint32_t> rgbOf(const std::string& hex) {
    if (hex.size() != 7 || hex[0] != '#') return std::nullopt;
    uint32_t v = 0;
    for (size_t i = 1; i < 7; ++i) {
        const char ch = hex[i];
        const int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
        if (d < 0) return std::nullopt;
        v = v * 16 + uint32_t(d);
    }
    return v;
}

std::pair<write::Object, std::vector<write::Object>> makeOrigin(Ctx& c, const std::string& originName) {
    struct OriginDef {
        const char* role;
        const char* type;
        const char* label;
        const char* ours;
    };
    const OriginDef defs[] = {{"X_Axis", "App::Line", "X-axis", "axis:x"},       {"Y_Axis", "App::Line", "Y-axis", "axis:y"},
                              {"Z_Axis", "App::Line", "Z-axis", "axis:z"},       {"XY_Plane", "App::Plane", "XY-plane", "plane:front"},
                              {"XZ_Plane", "App::Plane", "XZ-plane", "plane:top"}, {"YZ_Plane", "App::Plane", "YZ-plane", "plane:right"}};
    std::vector<write::Object> originObjects;
    std::vector<std::string> originFeatures;
    for (const auto& d : defs) {
        write::Object o;
        o.name = c.names.take(d.role);
        o.type = d.type;
        o.props = {write::string("Label", d.label), write::placement("Placement", originPlacement(d.role)), write::string("Role", d.role)};
        c.originOf[d.ours] = o.name;
        originFeatures.push_back(o.name);
        originObjects.push_back(o);
    }
    {
        write::Object p;
        p.name = c.names.take("Origin");
        p.type = "App::Point";
        p.props = {write::string("Label", p.name), write::placement("Placement", {}), write::string("Role", "Origin")};
        originFeatures.push_back(p.name);
        originObjects.push_back(p);
    }
    write::Object origin;
    origin.name = originName;
    origin.type = "App::Origin";
    origin.extensions = {"App::GeoFeatureGroupExtension"};
    origin.props = {write::string("Label", "Origin"), write::linkList("OriginFeatures", originFeatures), write::placement("Placement", {})};

    return {origin, originObjects};
}

namespace {

Ctx::JointCarriers carriersOfWritten(const Ctx& c, const kernel::Shape& s, const BrepIndex& idx) {
    Ctx::JointCarriers out;
    const kernel::Counts n = kernel::topology(c.k).counts(s);
    if (n.vertices > 0) out.vertex = "Vertex1";
    for (int j = 0; j < idx.faces && j < n.faces; ++j) {
        const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(s, j);
        const std::string sub = "Face" + std::to_string(j + 1);
        if (si.kind == kernel::SurfaceInfo::Kind::Plane && out.plane.empty()) out.plane = sub;
        if (si.kind == kernel::SurfaceInfo::Kind::Cylinder) out.cylinders.push_back({si.radius, sub});
    }
    const kernel::CanonicalTopology topo = kernel::canonicalTopology(c.k, s);
    for (size_t le = 0; le < topo.logicalEdges.size() && out.line.empty(); ++le) {
        if (topo.logicalEdges[le].edges.empty() || kernel::geometry(c.k).edgeCurve(s, int(le)).kind != kernel::CurveInfo::Kind::Line) continue;
        const int ke = topo.logicalEdges[le].edges.front();
        for (size_t i = 0; i < idx.edgeKernel.size(); ++i)
            if (idx.edgeKernel[i] == ke) {
                out.line = "Edge" + std::to_string(i + 1);
                break;
            }
    }
    return out;
}

Ctx::JointCarriers carriersRebuilt(const Ctx& c, const doc::Element& el, const regen::PartState& st) {
    Ctx::JointCarriers out;
    bool faces = false, planar = true, edges = false, straight = true;
    for (const auto& b : st.bodies) {
        const kernel::Counts n = kernel::topology(c.k).counts(b.shape);
        if (n.vertices > 0) out.vertex = "Vertex1";
        for (int j = 0; j < n.faces; ++j) {
            faces = true;
            if (kernel::geometry(c.k).faceSurface(b.shape, j).kind != kernel::SurfaceInfo::Kind::Plane) planar = false;
        }
        const kernel::CanonicalTopology topo = kernel::canonicalTopology(c.k, b.shape);
        for (size_t le = 0; le < topo.logicalEdges.size(); ++le) {
            edges = true;
            if (kernel::geometry(c.k).edgeCurve(b.shape, int(le)).kind != kernel::CurveInfo::Kind::Line) straight = false;
        }
    }
    if (faces && planar) out.plane = "Face1";
    if (edges && straight) out.line = "Edge1";
    for (const auto& f : el.features()) {
        if (!out.line.empty()) break;
        const sketch::SketchData* sd = f->sketchData();
        auto obj = c.objectOf.find(f->id());
        if (!sd || obj == c.objectOf.end()) continue;
        bool lines = false;
        for (const auto& e : sd->entities) {
            if (e.construction || e.type == sketch::EntityType::Point) continue;
            if (e.type != sketch::EntityType::Line || !e.source.empty()) {
                lines = false;
                break;
            }
            lines = true;
        }
        if (lines) out.line = obj->second + ".Edge1";
    }
    return out;
}

bool isSolid(const write::Object& o) {
    return o.type.rfind("PartDesign::", 0) == 0 && o.type != "PartDesign::Plane" && o.type != "PartDesign::Line" &&
           o.type != "PartDesign::Point" && o.type != "PartDesign::Body" && o.type != "PartDesign::CoordinateSystem";
}

std::vector<write::Prop> materialProps(const doc::Element& el) {
    std::vector<write::Prop> out;
    if (!el.material() || !el.material()->is_object()) return out;
    const Json& m = *el.material();
    auto str = [&](const char* key, const char* prop) {
        if (m.contains(key) && m[key].is_string()) out.push_back(write::dynamic(write::string(prop, m[key].get<std::string>()), FCSTD_MATERIAL_GROUP));
    };
    auto real = [&](const char* key, const char* prop) {
        if (m.contains(key) && m[key].is_number()) out.push_back(write::dynamic(write::real(prop, m[key].get<double>()), FCSTD_MATERIAL_GROUP));
    };
    str("name", "MaterialName");
    real("density", "MaterialDensity");
    real("youngModulus", "MaterialYoungsModulus");
    real("poisson", "MaterialPoissonRatio");
    real("yieldStrength", "MaterialYieldStrength");
    real("tensileStrength", "MaterialTensileStrength");
    str("color", "MaterialColor");
    str("hatch", "MaterialHatch");
    str("id", "MaterialId");
    if (auto analog = regen::materialStrengthAnalog(m))
        out.push_back(write::dynamic(write::string("MaterialDescription", "прочность приближённая, по аналогии с " + *analog), FCSTD_MATERIAL_GROUP));
    if (auto uuid = detail::freecadMaterialUuid(m))
        out.push_back(write::raw("ShapeMaterial", "Materials::PropertyMaterial", "                    <PropertyMaterial uuid=\"" + *uuid + "\"/>\n"));
    return out;
}

PartColors partColors(Ctx& c, const doc::Element& el, const std::string& tipFeature) {
    PartColors out;
    std::optional<uint32_t> base;
    if (el.color()) base = rgbOf(*el.color());
    else if (el.material() && el.material()->contains("color") && (*el.material())["color"].is_string()) base = rgbOf((*el.material())["color"].get<std::string>());
    if (base) out.whole = {*base}, out.tip = {*base};
    if (el.faceColors().empty() || tipFeature.empty()) return out;
    auto st = c.stateAfter(tipFeature);
    const WrittenShape& w = c.shapeAfter(tipFeature);
    if (!st || !w.shape || !w.index || w.index->faces != kernel::topology(c.k).counts(*w.shape).faces) {
        out.lost = true;
        return out;
    }
    std::vector<uint32_t> faces(size_t(w.index->faces), base.value_or(FCSTD_DEFAULT_SHAPE_COLOR));
    bool lost = false;
    for (const auto& [name, hex] : el.faceColors()) {
        const auto rgb = rgbOf(hex);
        const auto r = naming::resolve(name, naming::EntityKind::Face, st->names);
        if (!rgb) continue;
        const auto fate = naming::refFate(r, true);
        if (fate == naming::RefFate::Lost) continue;
        if (fate != naming::RefFate::Resolved) {
            lost = true;
            continue;
        }
        for (const auto& ent : r.entities) {
            const auto& fe = st->names.faces[size_t(ent.index)];
            const auto& body = st->bodies[size_t(fe.body)].shape;
            const auto si = kernel::geometry(c.k).faceSurface(body, fe.face);
            const double area = kernel::measure(c.k).faceArea(body, fe.face);
            const Point3 cen = kernel::measure(c.k).faceCentroid(body, fe.face);
            const double tol = sizeTol(std::sqrt(area));
            int found = -1;
            for (int j = 0; j < w.index->faces && found < 0; ++j)
                if (kernel::geometry(c.k).faceSurface(*w.shape, j).kind == si.kind &&
                    std::abs(kernel::measure(c.k).faceArea(*w.shape, j) - area) <= tol * std::max(1.0, std::sqrt(area)) &&
                    (kernel::measure(c.k).faceCentroid(*w.shape, j) - cen).norm() <= tol)
                    found = j;
            if (found < 0) lost = true;
            else faces[size_t(found)] = *rgb;
        }
    }
    out.lost = lost;
    out.tip = std::move(faces);
    return out;
}

Attempt attemptPart(Ctx& c, const doc::Element& el, int baseAt, std::vector<ReportEntry>& entries, ReportEntry& bodyEntry) {
    Attempt res;
    entries.clear();
    c.objectOf.clear();
    c.originOf.clear();
    c.prevSolid.clear();
    c.prevFeature.clear();
    c.staticBase = false;
    c.extrudes.clear();
    c.nested.clear();
    c.solidRotation.clear();
    c.datumPlacement.clear();
    c.toolObjects.clear();
    const std::set<std::string> holeSketches = holeOnlySketches(el);

    const std::string bodyName = c.names.take("Body");
    const std::string originName = c.names.take("Origin");
    auto [origin, originObjects] = makeOrigin(c, originName);

    std::vector<write::Object> bodyObjects;
    std::vector<write::Object> outside;
    std::string baseLink;
    const auto& feats = el.features();
    if (baseAt >= 0) {
        const doc::Feature& bf = *feats[size_t(baseAt)];
        write::Object shapeObj;
        shapeObj.name = c.names.take("BaseShape");
        shapeObj.type = "Part::Feature";
        const std::string file = c.shapePart(shapeObj.name, bf.id());
        shapeObj.props = {write::string("Label", bf.name()), write::placement("Placement", {})};
        if (!file.empty()) shapeObj.props.push_back(write::shape("Shape", file));
        write::Object fb;
        fb.name = c.names.take("BaseFeature");
        fb.type = "PartDesign::FeatureBase";
        fb.props = {write::string("Label", "BaseFeature"), write::link("BaseFeature", shapeObj.name), write::placement("Placement", {}),
                    write::boolean("Suppressed", false)};
        const std::string file2 = c.shapePart(fb.name, bf.id());
        if (!file2.empty()) fb.props.push_back(write::shape("Shape", file2));
        baseLink = shapeObj.name;
        outside.push_back(shapeObj);
        bodyObjects.push_back(fb);
        c.prevSolid = fb.name;
        c.prevFeature = bf.id();
        c.staticBase = true;
        c.solidRotation[fb.name] = Eigen::Quaterniond::Identity();
        bodyEntry.kind = ReportKind::Approximate;
        bodyEntry.reasons.push_back("baseBody:" + bf.name());
    }

    std::string tip;
    for (int i = 0; i < static_cast<int>(feats.size()); ++i) {
        const doc::Feature& f = *feats[size_t(i)];
        ReportEntry e{f.id(), f.name(), doc::featureTypeName(f.type()), ReportKind::Transferred, {}, {}};
        c.notes.clear();
        const bool sketch = f.type() == doc::FeatureType::Sketch;
        auto status = c.regen->featureStatus.find(f.id());
        const bool failed = status != c.regen->featureStatus.end() && status->second.status == regen::FeatureStatus::Error;
        if (sketch) {
            if (failed) {
                e.kind = ReportKind::Skipped;
                e.reasons.push_back("featureError");
                entries.push_back(e);
                continue;
            }
            const std::string name = c.names.take("Sketch");
            write::Object o = exportSketch(c, f, name, holeSketches.count(f.id()) > 0);
            c.objectOf[f.id()] = name;
            e.feature = name;
            if (!c.notes.empty()) e.kind = ReportKind::Approximate, e.reasons = c.notes;
            bodyObjects.push_back(std::move(o));
            entries.push_back(e);
            continue;
        }
        if (i <= baseAt) {
            e.kind = ReportKind::BaseBody;
            e.feature = baseLink;
            entries.push_back(e);
            continue;
        }
        if (failed) {
            e.kind = ReportKind::Skipped;
            e.reasons.push_back("featureError");
            entries.push_back(e);
            continue;
        }
        const std::string base = objectBase(f);
        if (base.empty()) {
            if (f.suppressed()) {
                e.kind = ReportKind::Skipped;
                e.reasons.push_back("unsupportedType");
                entries.push_back(e);
                continue;
            }
            res.ok = false;
            res.failedAt = i;
            res.reason = "unsupportedType";
            return res;
        }
        const write::Names namesBefore = c.names;
        const std::string name = c.names.take(base);
        c.needBase = false;
        auto conv = exportFeature(c, f, name);
        if (auto* u = std::get_if<Unmapped>(&conv)) {
            c.names = namesBefore;
            if (c.needBase && !f.suppressed()) {
                const int prev = c.prevFeature.empty() ? -1 : el.indexOf(c.prevFeature);
                res.ok = false;
                res.failedAt = prev > baseAt ? prev : i;
                res.reason = prev > baseAt ? "subElementReferences" : u->reason;
                return res;
            }
            if (u->reason == "skip" || f.suppressed()) {
                e.kind = ReportKind::Skipped;
                e.reasons = c.notes;
                if (u->reason != "skip") e.reasons.push_back(u->reason);
                entries.push_back(e);
                continue;
            }
            res.ok = false;
            res.failedAt = i;
            res.reason = u->reason;
            return res;
        }
        auto& list = std::get<std::vector<write::Object>>(conv);
        for (auto& o : list) {
            const bool solid = isSolid(o) && !c.nested.count(o.name);
            if (solid) {
                o.props.push_back(write::link("BaseFeature", c.prevSolid));
                o.props.push_back(write::boolean("Suppressed", f.suppressed()));
                if (const std::string file = c.shapePart(o.name, f.id()); !file.empty()) o.props.push_back(write::shape("Shape", file));
            }
            c.objectOf[f.id()] = o.name;
            if (solid) {
                Eigen::Quaterniond rot = Eigen::Quaterniond::Identity();
                if (auto it = c.solidRotation.find(c.prevSolid); it != c.solidRotation.end()) rot = it->second;
                else if (const auto j = doc::featureToJsonValue(f); j.contains("sketch") && j["sketch"].is_string())
                    if (const int si = el.indexOf(j["sketch"].get<std::string>()); si >= 0)
                        if (const auto* sd = el.features()[size_t(si)]->sketchData()) {
                            if (c.originOf.count(sd->plane.datum)) rot = originPlacement(datumPlaneRole(sd->plane.datum)).rotation;
                            auto po = sd->plane.onFeature() ? c.objectOf.find(sd->plane.feature) : c.objectOf.end();
                            if (po != c.objectOf.end())
                                if (auto dp = c.datumPlacement.find(po->second); dp != c.datumPlacement.end()) rot = dp->second.rotation;
                        }
                c.solidRotation[o.name] = rot;
                c.prevSolid = o.name;
                c.prevFeature = f.id();
                c.staticBase = false;
                tip = o.name;
            }
            bodyObjects.push_back(o);
        }
        e.feature = list.empty() ? std::string() : list.back().name;
        if (!c.notes.empty()) e.kind = ReportKind::Approximate, e.reasons = c.notes;
        entries.push_back(e);
    }
    if (tip.empty() && baseAt >= 0) tip = c.prevSolid;

    const auto colors = partColors(c, el, tip.empty() ? std::string() : c.prevFeature);
    for (auto& o : bodyObjects)
        if (isSolid(o) && !c.nested.count(o.name)) o.colors = o.name == tip ? colors.tip : colors.whole;
    if (colors.lost) {
        bodyEntry.kind = ReportKind::Approximate;
        bodyEntry.reasons.push_back("faceColors");
    }

    write::Object body;
    body.name = bodyName;
    body.type = "PartDesign::Body";
    body.extensions = {"App::OriginGroupExtension"};
    body.visible = true;
    body.colors = colors.whole;
    std::vector<std::string> group;
    for (auto& o : bodyObjects) {
        group.push_back(o.name);
        o.visible = o.name == tip;
    }
    body.props = {write::string("Label", el.name()), write::link("BaseFeature", baseLink), write::linkList("Group", group),
                  write::link("Origin", originName), write::placement("Placement", {}), write::link("Tip", tip)};
    for (auto& mp : materialProps(el)) body.props.push_back(std::move(mp));
    if (el.material() && !detail::freecadMaterialUuid(*el.material())) {
        if (bodyEntry.kind == ReportKind::Transferred) bodyEntry.kind = ReportKind::Approximate;
        bodyEntry.reasons.push_back("materialAsProperties");
    }
    if (!tip.empty() && c.prevFeature.size())
        if (const std::string file = c.shapePart(bodyName, c.prevFeature); !file.empty()) body.props.push_back(write::shape("Shape", file));
    bodyEntry.feature = bodyName;

    for (auto& o : outside) c.objects.push_back(std::move(o));
    c.objects.push_back(std::move(body));
    c.objects.push_back(std::move(origin));
    for (auto& o : originObjects) c.objects.push_back(std::move(o));
    for (auto& o : bodyObjects) c.objects.push_back(std::move(o));
    for (auto& o : c.toolObjects) c.objects.push_back(std::move(o));
    c.toolObjects.clear();
    return res;
}

void holdTables(Ctx& c, const doc::Element& el, const std::string& body) {
    write::Object* b = nullptr;
    for (auto& o : c.objects)
        if (o.name == body) b = &o;
    if (!b) return;
    std::vector<std::pair<std::string, std::string>> exprs;
    for (auto it = c.heldSheets.begin(); it != c.heldSheets.end();) {
        auto h = c.holderOfTable.find(it->table);
        if (h == c.holderOfTable.end() || h->second != el.id()) {
            ++it;
            continue;
        }
        for (auto& o : c.objects)
            if (o.name == it->sheet)
                for (auto& pr : o.props)
                    for (size_t at = pr.xml.find(HOLDER); at != std::string::npos; at = pr.xml.find(HOLDER, at)) pr.xml.replace(at, HOLDER.size(), body);
        if (exprs.empty()) {
            b->props.push_back(write::dynamic(write::enumeration("Configuration", it->active, it->names), "ConfigTable"));
            exprs.push_back({".Configuration.Enum", it->sheet + ".cells[<<A2:|>>]"});
            c.copyOnChange.push_back({body, "Configuration"});
        }
        it = c.heldSheets.erase(it);
    }
    if (!exprs.empty()) b->props.push_back(write::expressions(exprs));
}

void exportPart(Ctx& c, const doc::Element& el) {
    ReportEntry bodyEntry{el.id(), el.name(), "part", ReportKind::Transferred, {}, {}};
    doc::Document copy = c.d;
    copy.activeElement() = el.id();
    regen::Rebuild rg(c.k);
    c.element = &el;
    c.written.clear();
    c.regen = rg.regenerate(copy, 1, nullptr, false);
    if (!c.regen) {
        bodyEntry.kind = ReportKind::Skipped;
        bodyEntry.reasons.push_back("regenFailed");
        c.report.push_back(bodyEntry);
        return;
    }
    const write::Names names0 = c.names;
    const size_t objects0 = c.objects.size(), sketches0 = c.sketches.size();
    const auto parts0 = c.parts;
    std::vector<ReportEntry> entries;
    std::map<int, std::string> baseReasons;
    int baseAt = -1;
    for (;;) {
        c.names = names0;
        c.objects.resize(objects0);
        c.sketches.resize(sketches0);
        c.parts = parts0;
        ReportEntry be = bodyEntry;
        auto a = attemptPart(c, el, baseAt, entries, be);
        if (a.ok) {
            bodyEntry = be;
            break;
        }
        baseReasons[a.failedAt] = a.reason;
        baseAt = a.failedAt;
    }
    for (auto& e : entries)
        for (size_t i = 0; i < el.features().size(); ++i)
            if (el.features()[i]->id() == e.object && baseReasons.count(int(i))) e.reasons.push_back(baseReasons[int(i)]);
    c.report.push_back(bodyEntry);
    for (auto& e : entries) c.report.push_back(e);
    c.objectOfElement[el.id()] = bodyEntry.feature;
    holdTables(c, el, bodyEntry.feature);
    for (const auto& f : el.features())
        if (f->type() == doc::FeatureType::Csys)
            if (auto it = c.objectOf.find(f->id()); it != c.objectOf.end()) c.csysObject[{el.id(), f->id()}] = it->second;
    if (c.regen->final) {
        const WrittenShape* w = c.staticBase && !c.prevFeature.empty() ? &c.shapeAfter(c.prevFeature) : nullptr;
        c.carriers[el.id()] = w && w->shape && w->index ? carriersOfWritten(c, *w->shape, *w->index) : carriersRebuilt(c, el, *c.regen->final);
    }
    if (c.regen->final) {
        double vol = 0, area = 0;
        for (const auto& b : c.regen->final->bodies) {
            const auto m = kernel::mass(c.k).massProperties(b.shape);
            vol += m.volume, area += m.area;
        }
        c.bodies[bodyEntry.feature] = {vol, area};
    }
    c.regen.reset();
    c.element = nullptr;
}

void exportBodyElement(Ctx& c, const doc::Element& el) {
    ReportEntry e{el.id(), el.name(), "body", ReportKind::Transferred, {}, {}};
    std::string brep;
    for (const auto& f : el.features())
        if (const auto* pd = f->pattern(); pd && f->type() == doc::FeatureType::Import && pd->def().contains("brep")) brep = pd->def()["brep"];
    if (brep.empty()) {
        e.kind = ReportKind::Skipped;
        e.reasons.push_back("noShape");
        c.report.push_back(e);
        return;
    }
    write::Object o;
    o.name = c.names.take("Feature");
    o.type = "Part::Feature";
    o.visible = true;
    c.parts[o.name + ".Shape.brp"] = brep;
    o.props = {write::string("Label", el.name()), write::placement("Placement", {}), write::shape("Shape", o.name + ".Shape.brp")};
    PartColors colors = partColors(c, el, {});
    if (!el.faceColors().empty() && !el.features().empty()) {
        doc::Document copy = c.d;
        copy.activeElement() = el.id();
        regen::Rebuild rg(c.k);
        c.element = &el;
        c.written.clear();
        c.regen = rg.regenerate(copy, 1, nullptr, false);
        const std::string last = el.features().back()->id();
        WrittenShape w;
        w.text = brep;
        if (auto back = kernel::exchange(c.k).shapeFromBrep(brep)) w.shape = *back;
        w.index = brepIndex(brep);
        c.written[last] = std::move(w);
        if (c.regen) colors = partColors(c, el, last);
        else colors.lost = true;
        c.regen.reset();
        c.written.clear();
        c.element = nullptr;
    }
    o.colors = el.faceColors().empty() || colors.tip.empty() ? colors.whole : colors.tip;
    for (auto& mp : materialProps(el)) o.props.push_back(std::move(mp));
    if (el.material() && !detail::freecadMaterialUuid(*el.material())) {
        e.kind = ReportKind::Approximate;
        e.reasons.push_back("materialAsProperties");
    }
    if (colors.lost) {
        e.kind = ReportKind::Approximate;
        e.reasons.push_back("faceColors");
    }
    e.feature = o.name;
    c.objectOfElement[el.id()] = o.name;
    if (auto back = kernel::exchange(c.k).shapeFromBrep(brep)) {
        if (auto idx = brepIndex(brep)) c.carriers[el.id()] = carriersOfWritten(c, *back, *idx);
    }
    c.report.push_back(e);
    c.objects.push_back(o);
}

}

VariantCopy exportVariantCopy(Ctx& c, const std::string& partId, const std::map<std::string, std::string>& rows,
                              const std::vector<doc::Instance::Override>& overrides, const std::string& qualifier) {
    VariantCopy out;
    doc::Document copy = c.d;
    for (auto& t : copy.variantTables())
        if (auto it = rows.find(t.id); it != rows.end()) t.active = it->second;
    std::set<std::string> changed;
    for (const auto& ov : overrides)
        for (const auto& v : c.d.variables())
            if (v.id == ov.variable) changed.insert(v.name);
    for (const auto& t : c.d.variantTables())
        if (rows.count(t.id))
            for (const auto& col : t.columns)
                for (const auto& v : c.d.variables())
                    if (v.id == col) changed.insert(v.name);
    for (const auto& ov : overrides) {
        auto v = std::find_if(copy.variables().begin(), copy.variables().end(), [&](const doc::Variable& x) { return x.id == ov.variable; });
        if (v == copy.variables().end()) continue;
        for (auto& t : copy.variantTables()) {
            auto col = std::find(t.columns.begin(), t.columns.end(), v->id);
            if (col == t.columns.end()) continue;
            const size_t k = size_t(col - t.columns.begin());
            t.columns.erase(col);
            for (auto& r : t.variants)
                if (k < r.values.size()) r.values.erase(r.values.begin() + std::ptrdiff_t(k));
        }
        bool asIs = true;
        if (auto ast = expr::parse(ov.expr)) {
            for (const auto& name : expr::references(*ast))
                if (name.find('.') != std::string::npos || changed.count(name) ||
                    std::none_of(c.d.variables().begin(), c.d.variables().end(), [&](const doc::Variable& x) { return x.name == name; }))
                    asIs = false;
        } else {
            asIs = false;
        }
        if (asIs) {
            v->expr = ov.expr;
            continue;
        }
        const expr::VariableEntry* e = c.vars.find(qualifier + "." + v->name);
        if (e && e->isString()) v->expr = e->text;
        else if (e && e->value.ok()) v->expr = fixedContent(e->value->value, e->value->dim).substr(1);
        else v->expr = ov.expr;
        out.fixed.push_back(v->name);
    }
    const int i = copy.elementIndex(partId);
    if (i < 0 || copy.elements()[size_t(i)].kind() != "part") return out;
    Ctx cc(copy, c.k);
    cc.options = c.options;
    cc.units = c.units;
    cc.vars = regen::documentVariables(copy);
    cc.names = std::move(c.names);
    cc.holderOfTable = c.holderOfTable;
    exportVariables(cc);
    exportPart(cc, copy.elements()[size_t(i)]);
    c.names = std::move(cc.names);
    auto it = cc.objectOfElement.find(partId);
    if (it == cc.objectOfElement.end() || it->second.empty()) {
        out.objects.clear();
        return out;
    }
    out.body = it->second;
    for (auto& o : cc.objects) {
        if (o.name == out.body) o.visible = false;
        out.objects.push_back(o.name);
        c.objects.push_back(std::move(o));
    }
    for (auto& [file, bytes] : cc.parts) c.parts[file] = std::move(bytes);
    if (auto b = cc.bodies.find(out.body); b != cc.bodies.end()) c.bodies[out.body] = b->second;
    for (auto& x : cc.copyOnChange) c.copyOnChange.push_back(x);
    return out;
}

}

namespace {

std::string withCopyOnChange(const std::string& bytes, const std::vector<std::pair<std::string, std::string>>& props) {
    auto parts = exchange::unzip(bytes);
    if (!parts.ok()) return bytes;
    for (auto& [name, data] : *parts) {
        if (name != "Document.xml") continue;
        const size_t objectData = data.find("<ObjectData");
        for (const auto& [object, prop] : props) {
            const size_t o = data.find("<Object name=\"" + object + "\"", objectData);
            if (o == std::string::npos) continue;
            const size_t end = data.find("</Object>", o);
            const size_t p = data.find("<Property name=\"" + prop + "\"", o);
            if (p == std::string::npos || p > end) continue;
            const size_t close = data.find('>', p);
            data.insert(close, " status=\"2162688\"");
        }
    }
    return exchange::zipStored(*parts);
}

}

Result<ExportResult> exportDocument(const doc::Document& d, const kernel::Kernel& k, const ExportOptions& options) {
    using namespace xp;
    Ctx c(d, k);
    c.options = &options;
    if (auto u = expr::parseLengthUnit(d.lengthUnit())) c.units.length = *u;
    if (auto u = expr::parseAngleUnit(d.angleUnit())) c.units.angle = *u;
    c.vars = regen::documentVariables(d);
    if (!options.element.empty() && d.elementIndex(options.element) < 0) return Error("API_NOT_FOUND").with("id", options.element);
    std::map<std::string, std::set<std::string>> partsOfTable;
    for (const auto& el : d.elements())
        for (const auto& in : el.instances())
            if (in.refFile().empty())
                if (const int pi = d.elementIndex(in.refElement()); pi >= 0 && d.elements()[size_t(pi)].kind() == "part")
                    for (const auto& vr : in.variantRows())
                        if (d.variantTable(vr.table)) partsOfTable[vr.table].insert(in.refElement());
    std::set<std::string> holders;
    for (const auto& [t, parts] : partsOfTable)
        if (parts.size() == 1 && holders.insert(*parts.begin()).second) c.holderOfTable[t] = *parts.begin();
    exportVariables(c);
    std::set<std::string> chosen;
    std::vector<std::string> todo;
    if (!options.element.empty()) todo.push_back(options.element);
    while (!todo.empty()) {
        const std::string id = todo.back();
        todo.pop_back();
        const int i = d.elementIndex(id);
        if (i < 0 || !chosen.insert(id).second) continue;
        for (const auto& in : d.elements()[size_t(i)].instances())
            if (in.refFile().empty()) todo.push_back(in.refElement());
    }
    auto selected = [&](const doc::Element& el) { return options.element.empty() || chosen.count(el.id()) > 0; };
    bool any = false;
    std::vector<const doc::Element*> assemblies;
    auto stop = [&] { return cancelled(options.cancel); };
    for (const auto& el : d.elements()) {
        if (!selected(el)) continue;
        if (stop()) return Error("API_CANCELLED");
        if (el.kind() == "part") {
            exportPart(c, el);
            any = true;
        } else if (el.kind() == "body") {
            exportBodyElement(c, el);
            any = true;
        } else if (el.kind() == "assembly") {
            assemblies.push_back(&el);
            any = true;
        } else {
            c.report.push_back({el.id(), el.name(), el.kind(), ReportKind::Skipped, {"notSupported:" + el.kind()}, {}});
        }
    }
    for (const auto* el : assemblies) c.objectOfElement[el->id()] = c.names.take("Assembly");
    std::vector<const doc::Element*> order;
    std::set<std::string> placed, visiting;
    std::function<void(const doc::Element*)> place = [&](const doc::Element* a) {
        if (placed.count(a->id()) || !visiting.insert(a->id()).second) return;
        for (const auto& in : a->instances())
            if (in.refFile().empty())
                for (const auto* b : assemblies)
                    if (b->id() == in.refElement()) place(b);
        visiting.erase(a->id());
        if (placed.insert(a->id()).second) order.push_back(a);
    };
    for (const auto* el : assemblies) place(el);
    for (const auto* el : order) {
        if (stop()) return Error("API_CANCELLED");
        exportAssembly(c, *el, c.objectOfElement[el->id()]);
    }
    if (stop()) return Error("API_CANCELLED");
    if (!any) return Error("FCSTD_NOTHING_TO_EXPORT");
    const std::string label = options.element.empty() ? std::string("construe") : d.elements()[size_t(d.elementIndex(options.element))].name();
    ExportResult r;
    r.bytes = write::container(c.objects, label, c.parts);
    if (!c.copyOnChange.empty()) r.bytes = withCopyOnChange(r.bytes, c.copyOnChange);
    r.report = std::move(c.report);
    r.sketches = std::move(c.sketches);
    r.bodies = std::move(c.bodies);
    r.assemblies = std::move(c.assemblies);
    r.objectOfElement = std::move(c.objectOfElement);
    return r;
}

}
