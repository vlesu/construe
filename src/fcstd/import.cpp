// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "expr/variables.h"
#include "fcstd/import_internal.h"
#include "fcstd/expressions.h"

#include "base_geom/constants.h"
#include "base_util/number_format.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "sketch/sketch.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <functional>
#include <regex>
#include <cmath>

namespace construe::fcstd {

namespace detail {

double roundValue(double v) {
    const double s = std::pow(10.0, FCSTD_VALUE_DIGITS);
    const double r = std::round(v * s) / s;
    return r == 0 ? 0.0 : r;
}

std::string mm(double v) { return canonicalNumber(roundValue(v)) + " mm"; }
std::string degValue(double degrees) { return canonicalNumber(roundValue(degrees)) + " deg"; }
std::string deg(double radians) { return degValue(radians * 180.0 / PI); }

bool parallel(const Vec3& a, const Vec3& b, double tol) {
    const double na = a.norm(), nb = b.norm();
    if (na == 0 || nb == 0) return false;
    return a.cross(b).norm() <= tol * na * nb;
}

std::string datumPlaneFor(const Point3& p, const Vec3& n) {
    for (const auto& d : sketch::datumPlaneNormals())
        if (parallel(n, d.dir) && std::abs(p.dot(d.dir)) <= FCSTD_GEOM_TOL) return d.id;
    return {};
}

std::string datumAxisParallel(const Vec3& dir, bool* reversed) {
    for (const auto& a : sketch::datumAxisDirections())
        if (parallel(dir, a.dir)) {
            if (reversed) *reversed = dir.dot(a.dir) < 0;
            return a.id;
        }
    return {};
}

std::string datumAxisFor(const Point3& p, const Vec3& dir, bool* reversed) {
    const std::string id = datumAxisParallel(dir, reversed);
    if (id.empty()) return {};
    for (const auto& a : sketch::datumAxisDirections())
        if (id == a.id && p.cross(a.dir).norm() <= FCSTD_GEOM_TOL) return id;
    return {};
}

std::optional<regen::PartResult> Ctx::regenerate(std::string* error) {
    Json j = doc::documentToJsonValue(base);
    j["elements"].push_back(element);
    auto parsed = doc::parse(j.dump());
    if (!parsed) {
        if (error) *error = parsed.error().code;
        return std::nullopt;
    }
    doc::Document d = std::move(*parsed);
    d.activeElement() = element["id"].get<std::string>();
    auto r = regen.regenerate(d, revision++, nullptr, false);
    if (!r && error) *error = "cancelled";
    return r;
}

regen::StatePtr Ctx::state() {
    if (stateValid_) return state_;
    stateValid_ = true;
    state_.reset();
    if (element["features"].empty()) return state_;
    auto r = regenerate();
    if (r) state_ = r->final;
    return state_;
}

std::optional<kernel::Shape> Ctx::fcShape(const Object& o, const std::string& property) {
    auto text = fc.shape(o, property);
    if (!text) return std::nullopt;
    auto s = kernel::exchange(k).shapeFromBrep(*text);
    if (!s) return std::nullopt;
    return *s;
}

std::optional<BrepIndex> Ctx::fcIndex(const Object& o, const std::string& property) {
    auto text = fc.shape(o, property);
    if (!text) return std::nullopt;
    return brepIndex(*text);
}

Placement Ctx::placementOf(const Object& o) const {
    if (const Property* p = o.prop("Placement"))
        if (auto pl = p->placement()) return *pl;
    return {};
}

namespace {

int subIndex(const std::string& sub, const char* kind) {
    const size_t n = std::char_traits<char>::length(kind);
    if (sub.compare(0, n, kind) != 0 || sub.size() == n) return 0;
    int v = 0;
    for (size_t i = n; i < sub.size(); ++i) {
        if (sub[i] < '0' || sub[i] > '9' || v > 1000000) return 0;
        v = v * 10 + (sub[i] - '0');
    }
    return v;
}

double sizeTol(double size) { return FCSTD_MATCH_TOL * std::max(1.0, size); }

}

std::optional<std::string> matchSubElement(const kernel::Kernel& k, const regen::PartState& st, const kernel::Shape& shape,
                                           const BrepIndex& index, const std::string& sub, const Placement& G) {
    if (const int n = subIndex(sub, "Edge"); n > 0) {
        if (static_cast<int>(std::count_if(index.edgeKernel.begin(), index.edgeKernel.end(), [](int e) { return e >= 0; })) !=
            kernel::topology(k).counts(shape).edges)
            return std::nullopt;
        if (n > static_cast<int>(index.edgeKernel.size())) return std::nullopt;
        const int ke = index.edgeKernel[size_t(n - 1)];
        if (ke < 0) return std::nullopt;
        const Point3 mid = G.apply(kernel::measure(k).edgeMidpoint(shape, ke));
        const auto [v1, v2] = kernel::topology(k).edgeVertices(shape, ke);
        const Point3 a = G.apply(kernel::measure(k).vertexPoint(shape, v1)), b = G.apply(kernel::measure(k).vertexPoint(shape, v2));
        const double len = kernel::measure(k).edgeLength(shape, ke);
        std::string found;
        double best = 0;
        for (const auto& e : st.names.edges) {
            const auto& body = st.bodies[size_t(e.body)].shape;
            auto onEdge = [&](const Point3& p) {
                for (int kk : e.kernelEdges)
                    if (kernel::geometry(k).distanceToEdge(body, kk, p) <= sizeTol(len)) return true;
                return false;
            };
            if (!onEdge(mid) || !onEdge(a) || !onEdge(b) || e.measure + sizeTol(len) < len) continue;
            const double score = std::abs(e.measure - len);
            if (found.empty() || score < best) found = e.full, best = score;
        }
        if (found.empty()) return std::nullopt;
        return found;
    }
    if (const int n = subIndex(sub, "Face"); n > 0) {
        if (index.faces != kernel::topology(k).counts(shape).faces || n > index.faces) return std::nullopt;
        const int f = n - 1;
        const auto si = kernel::geometry(k).faceSurface(shape, f);
        const double area = kernel::measure(k).faceArea(shape, f);
        const Point3 c = G.apply(kernel::measure(k).faceCentroid(shape, f));
        const Vec3 dir = G.applyDir(si.dir);
        const double tol = sizeTol(std::sqrt(area));
        for (const auto& fe : st.names.faces) {
            const auto& body = st.bodies[size_t(fe.body)].shape;
            const auto sj = kernel::geometry(k).faceSurface(body, fe.face);
            if (sj.kind != si.kind || !parallel(sj.dir, dir, 1e-7)) continue;
            if (std::abs(kernel::measure(k).faceArea(body, fe.face) - area) > tol * std::max(1.0, std::sqrt(area))) continue;
            if ((kernel::measure(k).faceCentroid(body, fe.face) - c).norm() > tol) continue;
            return fe.full;
        }
        if (si.kind != kernel::SurfaceInfo::Kind::Plane) return std::nullopt;
        const Point3 o = G.apply(si.point);
        std::optional<std::string> first;
        double sum = 0;
        for (const auto& fe : st.names.faces) {
            const auto& body = st.bodies[size_t(fe.body)].shape;
            const auto sj = kernel::geometry(k).faceSurface(body, fe.face);
            if (sj.kind != si.kind || !parallel(sj.dir, dir, 1e-7) || std::abs((sj.point - o).dot(dir.normalized())) > tol) continue;
            const Point3 cj = kernel::measure(k).faceCentroid(body, fe.face);
            if (kernel::geometry(k).distanceToFace(shape, f, Point3(G.rotation.conjugate() * (cj - G.base))) > tol) continue;
            sum += kernel::measure(k).faceArea(body, fe.face);
            if (!first) first = fe.full;
        }
        if (first && std::abs(sum - area) <= tol * std::max(1.0, std::sqrt(area))) return first;
        return std::nullopt;
    }
    if (const int n = subIndex(sub, "Vertex"); n > 0) {
        if (n > kernel::topology(k).counts(shape).vertices) return std::nullopt;
        const Point3 p = G.apply(kernel::measure(k).vertexPoint(shape, n - 1));
        for (const auto& ve : st.names.vertices)
            if ((kernel::measure(k).vertexPoint(st.bodies[size_t(ve.body)].shape, ve.vertex) - p).norm() <= sizeTol(1)) return ve.full;
    }
    return std::nullopt;
}

std::optional<std::vector<std::string>> Ctx::edgeNames(const Object& o, const std::vector<std::string>& subs) {
    auto st = state();
    if (!st) return std::nullopt;
    std::vector<std::string> out;
    if (!subs.empty() && std::all_of(subs.begin(), subs.end(), [](const std::string& s) { return s.rfind(";", 0) == 0; })) {
        for (const auto& sub : subs) {
            auto found = edgeFromElementName(*this, sub);
            if (!found) return std::nullopt;
            if (std::find(out.begin(), out.end(), *found) == out.end()) out.push_back(*found);
        }
        return out;
    }
    auto shape = fcShape(o);
    auto index = fcIndex(o);
    if (!shape || !index) return std::nullopt;
    for (const auto& sub : subs) {
        if (subIndex(sub, "Edge") <= 0) return std::nullopt;
        auto found = matchSubElement(k, *st, *shape, *index, sub, {});
        if (!found) return std::nullopt;
        if (std::find(out.begin(), out.end(), *found) == out.end()) out.push_back(*found);
    }
    return out;
}

std::optional<std::vector<std::string>> Ctx::faceNames(const Object& o, const std::vector<std::string>& subs) {
    auto st = state();
    if (!st) return std::nullopt;
    std::vector<std::string> out;
    if (!subs.empty() && std::all_of(subs.begin(), subs.end(), [](const std::string& s) { return s.rfind(";", 0) == 0; })) {
        for (const auto& sub : subs) {
            auto found = faceFromElementName(*this, sub);
            if (!found) return std::nullopt;
            auto r = naming::resolve(*found, naming::EntityKind::Face, st->names);
            if (r.status != naming::ResolveStatus::Exact || r.entities.size() != 1) return std::nullopt;
            if (std::find(out.begin(), out.end(), *found) == out.end()) out.push_back(*found);
        }
        return out;
    }
    auto shape = fcShape(o);
    auto index = fcIndex(o);
    if (!shape || !index || index->faces != kernel::topology(k).counts(*shape).faces) return std::nullopt;
    for (const auto& sub : subs) {
        if (subIndex(sub, "Face") <= 0) return std::nullopt;
        auto found = matchSubElement(k, *st, *shape, *index, sub, {});
        if (!found) return std::nullopt;
        if (std::find(out.begin(), out.end(), *found) == out.end()) out.push_back(*found);
    }
    return out;
}

std::optional<std::string> Ctx::boundExpression(const Object& o, const std::string& path) {
    for (const auto& [p, e] : expressions(o)) {
        if (p != path && p != "." + path) continue;
        if (auto conv = convertExpression(e)) return conv;
        notes.push_back("expressionFixed:" + path);
        return std::nullopt;
    }
    return std::nullopt;
}

namespace {

bool identStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool identChar(char c) { return identStart(c) || (c >= '0' && c <= '9'); }

bool isCellAddress(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && s[i] >= 'A' && s[i] <= 'Z') ++i;
    if (i == 0 || i > 2 || i == s.size()) return false;
    for (size_t j = i; j < s.size(); ++j)
        if (s[j] < '0' || s[j] > '9') return false;
    return true;
}

const std::set<std::string> FUNCTIONS = {"sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sqrt", "abs", "min", "max",
                                         "floor", "ceil", "round", "sinh", "cosh", "tanh", "exp", "log", "log10", "pow",
                                         "hypot", "trunc", "cbrt", "mod", "cath", "sum", "average"};
const std::map<std::string, std::string> UNITS = {{"mm", "mm"}, {"cm", "cm"}, {"m", "m"}, {"in", "in"},
                                                  {"ft", "ft"}, {"deg", "deg"}, {"rad", "rad"}, {"\xC2\xB0", "deg"}};

}

std::optional<std::string> Ctx::convertExpression(const std::string& s, const std::string& ownerSheet) {
    using K = ExprToken::Kind;
    std::vector<ExprToken> tokens;
    std::string pre;
    size_t i = 0;
    auto sheetByRef = [&](const std::string& ref) -> std::string {
        for (const auto& o : fc.objects)
            if ((o.type == "Spreadsheet::Sheet" || o.type == "App::VarSet") && (o.name == ref || o.label() == ref)) return o.name;
        return {};
    };
    auto variable = [&](const std::string& sheet, const std::string& key) -> std::optional<std::string> {
        auto it = variableOf.find(sheet + "." + key);
        if (it == variableOf.end()) return std::nullopt;
        return it->second;
    };
    auto push = [&](K kind, std::string text) {
        tokens.push_back({kind, std::move(text), pre});
        pre.clear();
    };
    while (i < s.size()) {
        const char ch = s[i];
        if (ch == ' ' || ch == '\t') {
            pre += ' ';
            ++i;
            continue;
        }
        if ((ch >= '0' && ch <= '9') || (ch == '.' && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '9')) {
            const size_t b = i;
            while (i < s.size() && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.')) ++i;
            if (i < s.size() && (s[i] == 'e' || s[i] == 'E') && i + 1 < s.size() &&
                ((s[i + 1] >= '0' && s[i + 1] <= '9') || ((s[i + 1] == '-' || s[i + 1] == '+') && i + 2 < s.size()))) {
                ++i;
                if (s[i] == '-' || s[i] == '+') ++i;
                while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
            }
            std::string number = s.substr(b, i - b);
            size_t j = i;
            while (j < s.size() && s[j] == ' ') ++j;
            for (const auto& [fcu, ours] : UNITS) {
                if (s.compare(j, fcu.size(), fcu) == 0 && (j + fcu.size() >= s.size() || !identChar(s[j + fcu.size()]))) {
                    number += " " + ours;
                    i = j + fcu.size();
                    break;
                }
            }
            if (j < s.size() && identStart(s[j]) && i < j) {
                size_t e = j;
                while (e < s.size() && identChar(s[e])) ++e;
                const std::string w = s.substr(j, e - j);
                if (!FUNCTIONS.count(w) && w != "pi") return std::nullopt;
            }
            push(K::Number, number);
            continue;
        }
        if (ch == '<' && s.compare(i, 2, "<<") == 0) {
            const size_t e = s.find(">>", i + 2);
            if (e == std::string::npos) return std::nullopt;
            const std::string sheet = sheetByRef(s.substr(i + 2, e - i - 2));
            i = e + 2;
            if (sheet.empty() || i >= s.size() || s[i] != '.') return std::nullopt;
            ++i;
            const size_t b = i;
            while (i < s.size() && identChar(s[i])) ++i;
            auto v = variable(sheet, s.substr(b, i - b));
            if (!v) return std::nullopt;
            push(K::Reference, *v);
            continue;
        }
        if (identStart(ch)) {
            const size_t b = i;
            while (i < s.size() && identChar(s[i])) ++i;
            const std::string w = s.substr(b, i - b);
            size_t j = i;
            while (j < s.size() && s[j] == ' ') ++j;
            if (i < s.size() && s[i] == '.') {
                const std::string sheet = sheetByRef(w);
                ++i;
                const size_t b2 = i;
                while (i < s.size() && identChar(s[i])) ++i;
                if (sheet.empty() || (i < s.size() && s[i] == '.')) return std::nullopt;
                auto v = variable(sheet, s.substr(b2, i - b2));
                if (!v) return std::nullopt;
                push(K::Reference, *v);
            } else if (j < s.size() && s[j] == '(') {
                if (!FUNCTIONS.count(w)) return std::nullopt;
                push(K::Function, w);
            } else if (w == "pi") {
                push(K::Pi, "pi");
            } else if (!ownerSheet.empty()) {
                auto v = variable(ownerSheet, w);
                if (!v) return std::nullopt;
                push(K::Reference, *v);
            } else {
                return std::nullopt;
            }
            continue;
        }
        if (ch == '<' || ch == '>' || ch == '=' || ch == '!') {
            const bool two = i + 1 < s.size() && s[i + 1] == '=';
            if (ch == '=' && !two) return std::nullopt;
            push(K::Operator, s.substr(i, two ? 2 : 1));
            i += two ? 2 : 1;
            continue;
        }
        switch (ch) {
            case '+': case '-': case '*': case '/': case '^': case '%': push(K::Operator, std::string(1, ch)); break;
            case '(': push(K::Open, "("); break;
            case ')': push(K::Close, ")"); break;
            case ',': case ';': push(K::Comma, ","); break;
            case '?': push(K::Question, "?"); break;
            case ':': push(K::Colon, ":"); break;
            default: return std::nullopt;
        }
        ++i;
    }
    auto out = fromFreecadTokens(tokens);
    if (!out) return std::nullopt;
    *out += pre;
    if (!expr::parse(*out)) return std::nullopt;
    return out;
}

bool isAssemblyAuxGroup(const Object& o) {
    return o.type == "Assembly::BomGroup" || o.type == "Assembly::ViewGroup" || o.type == "Assembly::SimulationGroup";
}

namespace {

bool exprOfHas(const std::map<std::string, std::string>& m, const std::string& k) { return m.count(k) > 0; }

std::vector<Cell> varSetCells(const Object& o, std::vector<std::string>& unsupported) {
    std::map<std::string, std::string> exprOf;
    for (const auto& [path, e] : expressions(o)) exprOf[path] = e;
    std::vector<Cell> out;
    for (const auto& p : o.properties) {
        if (!p.node || !p.node->attr("group")) continue;
        std::string unit;
        if (p.type == "App::PropertyLength" || p.type == "App::PropertyDistance") unit = " mm";
        else if (p.type == "App::PropertyAngle") unit = " deg";
        else if (p.type == "App::PropertyString" && !exprOfHas(exprOf, p.name)) {
            if (auto t = p.string()) out.push_back({p.name, "'" + *t, p.name});
            else unsupported.push_back(p.name);
            continue;
        } else if (p.type != "App::PropertyFloat" && p.type != "App::PropertyInteger") {
            unsupported.push_back(p.name);
            continue;
        }
        std::string content;
        if (auto it = exprOf.find(p.name); it != exprOf.end()) content = "=" + it->second;
        else if (auto v = p.number()) content = canonicalNumber(roundValue(*v)) + unit;
        else {
            unsupported.push_back(p.name);
            continue;
        }
        out.push_back({p.name, content, p.name});
    }
    return out;
}

size_t columnIndex(const std::string& letters) {
    size_t n = 0;
    for (char ch : letters) n = n * 26 + size_t(ch - 'A' + 1);
    return n - 1;
}
std::optional<std::pair<size_t, int>> splitAddress(const std::string& a) {
    size_t i = 0;
    while (i < a.size() && a[i] >= 'A' && a[i] <= 'Z') ++i;
    if (i == 0 || i == a.size() || i > 3) return std::nullopt;
    for (size_t j = i; j < a.size(); ++j)
        if (a[j] < '0' || a[j] > '9') return std::nullopt;
    return std::make_pair(columnIndex(a.substr(0, i)), std::stoi(a.substr(i)));
}
std::string columnName(size_t n) {
    std::string out;
    for (++n; n > 0; n = (n - 1) / 26) out.insert(out.begin(), char('A' + (n - 1) % 26));
    return out;
}

struct ConfigTable {
    size_t nameCol = 0, x1 = 0, x2 = 0;
    int startRow = 0, bindRow = 0;
    std::vector<std::string> variants;
    size_t active = 0;
    std::string holder;
    bool covers(size_t col, int row) const {
        return (col == nameCol || (col >= x1 && col <= x2)) && (row == bindRow || row >= startRow);
    }
};

std::string withoutSpaces(const std::string& s) {
    std::string out;
    for (char ch : s)
        if (ch != ' ' && ch != '\t') out += ch;
    return out;
}

std::optional<ConfigTable> configTable(const FcDocument& fc, const Object& o, const std::vector<Cell>& list) {
    if (o.type != "Spreadsheet::Sheet") return std::nullopt;
    std::smatch m;
    ConfigTable t;
    bool haveEnum = false, haveBind = false;
    static const std::regex enumRe(R"(^cells\[<<([A-Z]{1,3})([0-9]+):\|>>\]$)");
    static const std::regex pathRe(R"(^\.cells\.Bind\.([A-Z]{1,3})([0-9]+)\.([A-Z]{1,3})([0-9]+)$)");
    static const std::regex tupleRe(
        R"(^tuple\(\.cells;<<([A-Z]{1,3})>>\+str\(hiddenref\((?:([A-Za-z_][A-Za-z0-9_]*)\.)?Configuration\)\+([0-9]+)\);<<([A-Z]{1,3})>>\+str\(hiddenref\((?:([A-Za-z_][A-Za-z0-9_]*)\.)?Configuration\)\+([0-9]+)\)\)$)");
    std::string tupleCols[2];
    int tupleRows[2] = {0, 0};
    std::string holders[2];
    for (const auto& [path, e] : expressions(o)) {
        const std::string x = withoutSpaces(e);
        if (std::regex_match(path, m, pathRe)) {
            if (m[2] != m[4]) return std::nullopt;
            t.x1 = columnIndex(m[1]);
            t.x2 = columnIndex(m[3]);
            t.bindRow = std::stoi(m[2]);
            std::smatch mt;
            if (!std::regex_match(x, mt, tupleRe)) return std::nullopt;
            tupleCols[0] = mt[1], tupleCols[1] = mt[4];
            tupleRows[0] = std::stoi(mt[3]), tupleRows[1] = std::stoi(mt[6]);
            holders[0] = mt[2], holders[1] = mt[5];
            haveBind = true;
        }
    }
    if (!haveBind || holders[0] != holders[1]) return std::nullopt;
    const Object* h = &o;
    if (!holders[0].empty()) {
        h = fc.find(holders[0]);
        if (!h) return std::nullopt;
    }
    t.holder = h->name;
    const Property* p = h->prop("Configuration");
    if (!p || p->type != "App::PropertyEnumeration") return std::nullopt;
    for (const auto& [path, e] : expressions(*h)) {
        if (path != ".Configuration.Enum") continue;
        std::string x = withoutSpaces(e);
        if (h != &o) {
            const std::string byLabel = "<<" + o.label() + ">>.", byName = o.name + ".";
            if (x.rfind(byLabel, 0) == 0) x = x.substr(byLabel.size());
            else if (x.rfind(byName, 0) == 0) x = x.substr(byName.size());
            else continue;
        }
        if (std::regex_match(x, m, enumRe)) {
            t.nameCol = columnIndex(m[1]);
            t.startRow = std::stoi(m[2]);
            haveEnum = true;
        }
    }
    if (!haveEnum || t.x1 > t.x2 || t.bindRow >= t.startRow) return std::nullopt;
    if (columnIndex(tupleCols[0]) != t.x1 || columnIndex(tupleCols[1]) != t.x2 || tupleRows[0] != t.startRow ||
        tupleRows[1] != t.startRow)
        return std::nullopt;
    if (p->node)
        if (const auto* l = p->node->child("CustomEnumList"))
            for (const auto& en : l->children)
                if (en.name == "Enum")
                    if (const auto* v = en.attr("value")) t.variants.push_back(*v);
    if (t.variants.empty()) {
        std::map<int, std::string> names;
        for (const auto& cell : list)
            if (auto a = splitAddress(cell.address); a && a->first == t.nameCol && a->second >= t.startRow)
                names[a->second] = cell.content;
        for (int r = t.startRow; names.count(r); ++r) {
            const std::string& n = names[r];
            t.variants.push_back(!n.empty() && n[0] == '\'' ? n.substr(1) : n);
        }
    }
    std::set<std::string> seen;
    for (const auto& n : t.variants)
        if (n.empty() || !seen.insert(n).second) return std::nullopt;
    if (t.variants.empty()) return std::nullopt;
    const auto idx = p->number();
    t.active = idx && *idx >= 0 && size_t(*idx) < t.variants.size() ? size_t(*idx) : 0;
    return t;
}

void importVariables(Ctx& c) {
    struct Pending {
        std::string sheet, key, name, content;
        ReportEntry* entry;
        int table = -1;
        size_t col = 0;
    };
    struct Table {
        std::string sheet, label;
        ConfigTable cfg;
        std::map<std::pair<size_t, int>, std::string> contents;
        std::vector<std::string> columns;
        std::vector<std::vector<std::string>> values;
    };
    std::vector<Table> tables;
    std::vector<Pending> pending;
    std::set<std::string> names;
    for (const auto& o : c.fc.objects) {
        if (o.type != "Spreadsheet::Sheet" && o.type != "App::VarSet") continue;
        if (c.copyObjects.count(o.name)) continue;
        ReportEntry e{o.name, o.label(), o.type, ReportKind::Transferred, {}, {}};
        std::vector<std::string> unsupported;
        auto list = o.type == "App::VarSet" ? varSetCells(o, unsupported) : cells(o);
        for (const auto& n : unsupported) e.kind = ReportKind::Approximate, e.reasons.push_back("cellNotConverted:" + n);
        c.report.push_back(e);
        const size_t entryIndex = c.report.size() - 1;
        if (auto cfg = configTable(c.fc, o, list)) {
            Table t{o.name, o.label(), *cfg, {}, {}, {}};
            std::vector<Cell> rest;
            for (const auto& cell : list) {
                const auto a = splitAddress(cell.address);
                if (!a || !cfg->covers(a->first, a->second)) {
                    rest.push_back(cell);
                    continue;
                }
                t.contents[*a] = cell.content;
                if (a->second != cfg->bindRow || a->first == cfg->nameCol || cell.alias.empty()) continue;
                std::string name = cell.alias;
                if (names.count(name) || expr::isReservedName(name)) name += "_" + o.name;
                names.insert(name);
                c.variableOf[o.name + "." + cell.alias] = name;
                c.variableOf[o.name + "." + cell.address] = name;
                Pending pc{o.name, cell.address, name, cell.content, nullptr};
                pc.table = int(tables.size());
                pc.col = a->first;
                pending.push_back(pc);
            }
            tables.push_back(std::move(t));
            list = std::move(rest);
        }
        for (const auto& cell : list) {
            std::string name = cell.alias.empty() ? std::string() : cell.alias;
            if (name.empty()) continue;
            if (names.count(name) || expr::isReservedName(name)) name += "_" + o.name;
            names.insert(name);
            c.variableOf[o.name + "." + cell.alias] = name;
            c.variableOf[o.name + "." + cell.address] = name;
            pending.push_back({o.name, cell.address, name, cell.content, nullptr});
            (void)entryIndex;
        }
        for (const auto& cell : list) {
            if (!cell.alias.empty()) continue;
            const std::string name = o.name + "_" + cell.address;
            if (names.count(name)) continue;
            names.insert(name);
            c.variableOf[o.name + "." + cell.address] = name;
            pending.push_back({o.name, cell.address, name, cell.content, nullptr});
        }
    }
    std::map<std::string, size_t> entryOfSheet;
    for (size_t i = 0; i < c.report.size(); ++i) entryOfSheet[c.report[i].object] = i;
    std::set<std::string> dropped;
    for (const auto& p : pending) {
        if (p.table >= 0) {
            Table& t = tables[size_t(p.table)];
            auto& entry = c.report[entryOfSheet[p.sheet]];
            auto contentAt = [&](int row) {
                auto it = t.contents.find({p.col, row});
                return it == t.contents.end() ? std::string() : it->second;
            };
            auto convert = [&](const std::string& content, bool text) -> std::optional<std::string> {
                const bool isText = !content.empty() && content[0] == '\'';
                if (isText != text) return std::nullopt;
                if (text) return content.substr(1);
                if (content.empty()) return std::nullopt;
                return c.convertExpression(content[0] == '=' ? content.substr(1) : content, p.sheet);
            };
            const int activeRow = t.cfg.startRow + int(t.cfg.active);
            const std::string activeContent = contentAt(activeRow);
            const bool text = !activeContent.empty() && activeContent[0] == '\'';
            const auto activeValue = convert(activeContent, text);
            if (!activeValue) {
                dropped.insert(p.name);
                entry.kind = ReportKind::Approximate;
                entry.reasons.push_back("cellNotConverted:" + p.key);
                continue;
            }
            doc::Variable v;
            v.id = c.allocate(doc::IdKind::Variable);
            v.name = p.name;
            if (text) v.type = "string";
            v.expr = *activeValue;
            std::vector<std::string> values;
            for (size_t i = 0; i < t.cfg.variants.size(); ++i) {
                const int row = t.cfg.startRow + int(i);
                auto val = convert(contentAt(row), text);
                if (!val) {
                    entry.kind = ReportKind::Approximate;
                    entry.reasons.push_back("cellNotConverted:" + columnName(p.col) + std::to_string(row));
                    val = *activeValue;
                }
                values.push_back(*val);
            }
            t.columns.push_back(v.id);
            t.values.push_back(std::move(values));
            c.base.variables().push_back(v);
            continue;
        }
        std::string content = p.content;
        if (!content.empty() && content[0] == '\'') {
            if (p.name == p.sheet + "_" + p.key) {
                dropped.insert(p.name);
                continue;
            }
            doc::Variable v;
            v.id = c.allocate(doc::IdKind::Variable);
            v.name = p.name;
            v.type = "string";
            v.expr = content.substr(1);
            c.base.variables().push_back(v);
            continue;
        }
        if (!content.empty() && content[0] == '=') content = content.substr(1);
        auto conv = c.convertExpression(content, p.sheet);
        auto& entry = c.report[entryOfSheet[p.sheet]];
        if (!conv) {
            dropped.insert(p.name);
            if (p.name != p.sheet + "_" + p.key) {
                entry.kind = ReportKind::Approximate;
                entry.reasons.push_back("cellNotConverted:" + p.key);
            }
            continue;
        }
        doc::Variable v;
        v.id = c.allocate(doc::IdKind::Variable);
        v.name = p.name;
        v.expr = *conv;
        c.base.variables().push_back(v);
    }
    for (auto it = c.variableOf.begin(); it != c.variableOf.end();)
        it = dropped.count(it->second) ? c.variableOf.erase(it) : std::next(it);
    for (const auto& t : tables) {
        if (t.columns.empty()) continue;
        doc::VariantTable vt;
        vt.id = c.allocate(doc::IdKind::Table);
        vt.name = t.label;
        vt.columns = t.columns;
        for (size_t i = 0; i < t.cfg.variants.size(); ++i) {
            doc::VariantRow r{t.cfg.variants[i], {}};
            for (const auto& col : t.values) r.values.push_back(col[i]);
            vt.variants.push_back(std::move(r));
        }
        vt.active = t.cfg.variants[t.cfg.active];
        c.tableOfSheet[t.sheet] = vt.id;
        if (t.cfg.holder != t.sheet) c.tableOfHolder[t.cfg.holder] = {vt.id, t.cfg.variants, t.cfg.active};
        c.base.variantTables().push_back(std::move(vt));
    }
}

}

void markCopyObjects(Ctx& c) {
    for (const auto& o : c.fc.objects) {
        if (o.type != "App::Link") continue;
        const Property* mode = o.prop("LinkCopyOnChange");
        const Property* gp = o.prop("LinkCopyOnChangeGroup");
        const auto m = mode ? mode->number() : std::nullopt;
        if (!m || *m == 0 || !gp || gp->link().empty()) continue;
        const Object* g = c.fc.find(gp->link());
        if (!g) continue;
        c.copyObjects.insert(g->name);
        if (const Property* el = g->prop("ElementList"))
            for (const auto& n : el->linkList()) c.copyObjects.insert(n);
    }
}

namespace {

struct ConfigKey {
    std::vector<std::string> variants, aliases;
    size_t active = 0;
};

std::optional<ConfigKey> configKey(const FcDocument& fc, const Object& o) {
    const auto list = cells(o);
    auto cfg = configTable(fc, o, list);
    if (!cfg) return std::nullopt;
    ConfigKey k{cfg->variants, {}, cfg->active};
    for (const auto& cell : list)
        if (auto a = splitAddress(cell.address); a && a->second == cfg->bindRow && a->first >= cfg->x1 && a->first <= cfg->x2 && !cell.alias.empty())
            k.aliases.push_back(cell.alias);
    std::sort(k.aliases.begin(), k.aliases.end());
    return k;
}

}

std::vector<doc::Instance::VariantRow> copyVariantRows(Ctx& c, const Object& link) {
    std::vector<doc::Instance::VariantRow> out;
    const Property* gp = link.prop("LinkCopyOnChangeGroup");
    const Object* g = gp ? c.fc.find(gp->link()) : nullptr;
    const Property* el = g ? g->prop("ElementList") : nullptr;
    if (!el) return out;
    std::set<std::string> used;
    for (const auto& n : el->linkList()) {
        const Object* copy = c.fc.find(n);
        if (!copy || copy->type != "Spreadsheet::Sheet") continue;
        auto key = configKey(c.fc, *copy);
        if (!key) continue;
        for (const auto& [sheet, table] : c.tableOfSheet) {
            const Object* orig = c.fc.find(sheet);
            auto ok = orig ? configKey(c.fc, *orig) : std::nullopt;
            if (!ok || ok->variants != key->variants || ok->aliases != key->aliases || used.count(table)) continue;
            used.insert(table);
            if (key->active != ok->active) out.push_back({table, key->variants[key->active]});
            break;
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.table < b.table; });
    return out;
}

std::vector<doc::Instance::Override> copyOverrides(Ctx& c, const Object& link) {
    std::vector<doc::Instance::Override> out;
    const Property* gp = link.prop("LinkCopyOnChangeGroup");
    const Object* g = gp ? c.fc.find(gp->link()) : nullptr;
    const Property* el = g ? g->prop("ElementList") : nullptr;
    if (!el) return out;
    std::map<std::string, std::string> sheetOf;
    std::vector<const Object*> plain;
    std::string sourcePlain;
    for (const auto& o : c.fc.objects)
        if (o.type == "Spreadsheet::Sheet" && !c.copyObjects.count(o.name) && !configTable(c.fc, o, cells(o))) {
            if (!sourcePlain.empty()) return out;
            sourcePlain = o.name;
        }
    for (const auto& n : el->linkList()) {
        const Object* copy = c.fc.find(n);
        if (!copy || copy->type != "Spreadsheet::Sheet") continue;
        auto key = configKey(c.fc, *copy);
        if (!key) {
            plain.push_back(copy);
            if (!sourcePlain.empty()) sheetOf[copy->name] = sourcePlain;
            continue;
        }
        for (const auto& [sheet, table] : c.tableOfSheet) {
            const Object* orig = c.fc.find(sheet);
            auto ok = orig ? configKey(c.fc, *orig) : std::nullopt;
            if (ok && ok->variants == key->variants) {
                sheetOf[copy->name] = sheet;
                break;
            }
        }
    }
    if (plain.size() != 1) return out;
    auto renamed = [&](std::string text) {
        for (const auto& [from, to] : sheetOf) {
            const std::string f = from + ".";
            for (size_t pos = 0; (pos = text.find(f, pos)) != std::string::npos;) {
                const bool start = pos == 0 || !(std::isalnum(static_cast<unsigned char>(text[pos - 1])) || text[pos - 1] == '_');
                if (start) {
                    text.replace(pos, f.size(), to + ".");
                    pos += to.size() + 1;
                } else {
                    pos += f.size();
                }
            }
        }
        return text;
    };
    std::set<std::string> columns;
    for (const auto& t : c.base.variantTables())
        for (const auto& id : t.columns) columns.insert(id);
    for (const auto& cell : cells(*plain[0])) {
        if (cell.alias.empty()) continue;
        std::string name;
        if (auto it = c.variableOf.find(sourcePlain + "." + cell.alias); it != c.variableOf.end()) name = it->second;
        else
            for (const auto& [sheet, table] : c.tableOfSheet)
                if (auto jt = c.variableOf.find(sheet + "." + cell.alias); jt != c.variableOf.end()) name = jt->second;
        auto v = std::find_if(c.base.variables().begin(), c.base.variables().end(), [&](const doc::Variable& x) { return x.name == name; });
        if (name.empty() || v == c.base.variables().end()) continue;
        std::optional<std::string> conv;
        if (!cell.content.empty() && cell.content[0] == '\'') conv = cell.content.substr(1);
        else if (!cell.content.empty())
            conv = c.convertExpression(renamed(cell.content[0] == '=' ? cell.content.substr(1) : cell.content), sourcePlain);
        if (!conv) continue;
        if (columns.count(v->id) || *conv != v->expr) out.push_back({v->id, *conv});
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.variable < b.variable; });
    return out;
}

namespace {

void dropUnusedCellVariables(Ctx& c) {
    std::set<std::string> aliasNames;
    for (const auto& [key, name] : c.variableOf)
        if (key.find('.') != std::string::npos && name.find('_') == std::string::npos) aliasNames.insert(name);
    const std::string all = doc::serialize([&] {
        doc::Document d = c.base;
        d.variables().clear();
        return d;
    }());
    std::vector<doc::Variable> kept;
    for (const auto& v : c.base.variables()) {
        bool cellVar = false;
        for (const auto& o : c.fc.objects)
            if (o.type == "Spreadsheet::Sheet" && v.name.rfind(o.name + "_", 0) == 0 && isCellAddress(v.name.substr(o.name.size() + 1)))
                cellVar = true;
        if (!cellVar) {
            kept.push_back(v);
            continue;
        }
        bool used = false;
        auto refers = [&](const std::string& text) {
            auto ast = expr::parse(text);
            return ast && expr::references(*ast).count(v.name) > 0;
        };
        for (const auto& w : c.base.variables())
            if (w.name != v.name && refers(w.expr)) used = true;
        if (!used && all.find(v.name) != std::string::npos) used = true;
        if (used) kept.push_back(v);
    }
    c.base.variables() = std::move(kept);
}

}

bool isOriginFeature(const Object& o) {
    return o.type == "App::Origin" || o.type == "App::Line" || o.type == "App::Plane" || o.type == "App::Point";
}

bool isSketch(const Object& o) { return o.type == "Sketcher::SketchObject"; }

std::string hexColor(uint32_t rgb) {
    static const char* d = "0123456789ABCDEF";
    std::string s = "#";
    for (int i = 5; i >= 0; --i) s.push_back(d[(rgb >> (4 * i)) & 0xf]);
    return s;
}

namespace {

bool sameBody(const kernel::Kernel& k, const regen::PartState& st, const kernel::Shape& fcShape) {
    const auto mf = kernel::mass(k).massProperties(fcShape);
    double vol = 0, area = 0;
    Vec3 moment = Vec3::Zero();
    for (const auto& b : st.bodies) {
        const auto m = kernel::mass(k).massProperties(b.shape);
        vol += m.volume, area += m.area, moment += m.volume * m.centroid;
    }
    const double relV = std::abs(vol - mf.volume) / std::max(1e-9, std::abs(mf.volume));
    const double relA = std::abs(area - mf.area) / std::max(1e-9, std::abs(mf.area));
    const double size = std::cbrt(std::max(1e-9, std::abs(mf.volume)));
    const Point3 cen = vol > 0 ? Point3(moment / vol) : Point3::Zero();
    return relV <= FCSTD_VOLUME_REL_TOL * 10 && relA <= FCSTD_VOLUME_REL_TOL * 10 &&
           (cen - mf.centroid).norm() <= sizeTol(size) * 10;
}

struct BodyAttempt {
    bool ok = true;
    int failedAt = -1;
    std::string reason;
};

std::vector<const Object*> bodyFeatures(const Ctx& c, const Object& body) {
    std::set<std::string> nested;
    std::vector<const Object*> out;
    const Property* g = body.prop("Group");
    if (!g) return out;
    for (const auto& n : g->linkList())
        if (const Object* o = c.fc.find(n); o && o->type == "PartDesign::MultiTransform")
            if (const Property* t = o->prop("Transformations"))
                for (const auto& s : t->linkList()) nested.insert(s);
    for (const auto& n : g->linkList()) {
        const Object* o = c.fc.find(n);
        if (!o || nested.count(n) || isOriginFeature(*o)) continue;
        out.push_back(o);
    }
    return out;
}

std::set<std::string> holeOnlySketches(const Ctx& c, const std::vector<const Object*>& feats) {
    std::map<std::string, int> holes, others;
    for (const Object* o : feats) {
        for (const char* p : {"Profile", "Spine", "Sections"}) {
            const Property* pr = o->prop(p);
            if (!pr) continue;
            std::vector<std::string> names;
            if (pr->type == "App::PropertyLinkSub") names.push_back(pr->linkSub().object);
            else if (pr->type == "App::PropertyLinkSubList")
                for (const auto& l : pr->linkSubList()) names.push_back(l.object);
            else if (pr->type == "App::PropertyLinkList") names = pr->linkList();
            for (const auto& n : names) (o->type == "PartDesign::Hole" ? holes : others)[n]++;
        }
    }
    std::set<std::string> out;
    for (const auto& [n, cnt] : holes)
        if (!others.count(n)) out.insert(n);
    (void)c;
    return out;
}

ReportEntry entryOf(const Object& o, ReportKind kind) { return {o.name, o.label(), o.type, kind, {}, {}}; }

void addFeatureJson(Ctx& c, Json f) {
    c.element["features"].push_back(std::move(f));
    c.touch();
}

bool appendElement(Ctx& c, const Json& el) {
    Json j = doc::documentToJsonValue(c.base);
    j["elements"].push_back(el);
    if (el.contains("name") && el["name"].is_string())
        j["elements"].back()["name"] = doc::uniqueElementName(c.base, el["name"].get<std::string>());
    auto d = doc::parse(j.dump());
    if (!d) return false;
    const auto activeBefore = c.base.activeElement();
    c.base = std::move(*d);
    c.base.activeElement() = activeBefore;
    return true;
}

BodyAttempt attemptBody(Ctx& c, const Object& body, const std::vector<const Object*>& feats, int baseAt,
                        std::vector<ReportEntry>& entries) {
    BodyAttempt res;
    c.sketches.clear();
    c.featureOf.clear();
    c.planeOf.clear();
    c.element["features"] = Json::array();
    c.touch();
    entries.clear();
    const std::set<std::string> holeSketches = holeOnlySketches(c, feats);

    const Object* baseObj = nullptr;
    if (baseAt >= 0) baseObj = feats[size_t(baseAt)];
    else if (const Property* bf = body.prop("BaseFeature"); bf && !bf->link().empty())
        baseObj = c.fc.find(bf->link());
    if (baseObj) {
        auto shapeText = c.fc.shape(*baseObj);
        auto shape = shapeText ? kernel::exchange(c.k).shapeFromBrep(*shapeText) : Result<kernel::Shape>(Error("FCSTD_NO_SHAPE"));
        auto brep = shape ? kernel::exchange(c.k).shapeToBrep(*shape) : Result<std::string>(shape.error());
        if (!brep) {
            res.ok = false;
            res.failedAt = baseAt;
            res.reason = "noShape";
            return res;
        }
        const std::string fid = c.allocate(doc::IdKind::Feature);
        addFeatureJson(c, Json{{"id", fid}, {"type", "import"}, {"name", doc::nameBase("feature.import")}, {"suppressed", false}, {"brep", *brep}, {"source", baseObj->label()}});
    }

    auto emitSketch = [&](const Object& o, ReportEntry& e) -> bool {
        c.notes.clear();
        auto sk = convertSketch(c, o, holeSketches);
        if (!sk) {
            e.kind = ReportKind::Skipped;
            e.reasons.push_back("sketch:" + sk.error().code);
            return false;
        }
        e.feature = (*sk)["id"].get<std::string>();
        addFeatureJson(c, *sk);
        if (!c.notes.empty()) e.kind = ReportKind::Approximate, e.reasons = c.notes;
        return true;
    };
    for (int i = 0; i < static_cast<int>(feats.size()); ++i) {
        const Object& o = *feats[size_t(i)];
        ReportEntry e = entryOf(o, ReportKind::Transferred);
        if (i <= baseAt) {
            if (isSketch(o)) emitSketch(o, e);
            else e.kind = ReportKind::BaseBody;
            entries.push_back(e);
            continue;
        }
        if (isSketch(o)) {
            emitSketch(o, e);
            entries.push_back(e);
            continue;
        }
        c.notes.clear();
        c.alternative.reset();
        auto conv = convertFeature(c, o);
        if (auto* u = std::get_if<Unmapped>(&conv)) {
            if (u->reason == "skip") {
                e.kind = ReportKind::Skipped;
                e.reasons = c.notes;
                entries.push_back(e);
                continue;
            }
            res.ok = false;
            res.failedAt = i;
            res.reason = u->reason;
            return res;
        }
        auto shape = c.fcShape(o);
        auto check = [&](const std::vector<Json>& list) {
            for (const auto& f : list) addFeatureJson(c, f);
            auto r = c.regenerate();
            const bool datum = list.back()["type"] == "plane" || list.back()["type"] == "csys";
            bool good = r.has_value() && (shape.has_value() || datum);
            if (good)
                for (const auto& f : list) {
                    auto it = r->featureStatus.find(f["id"].get<std::string>());
                    if (it == r->featureStatus.end() || it->second.status == regen::FeatureStatus::Error) good = false;
                }
            if (good && list.size() && !datum && list.back()["type"] != "axis")
                good = r->final && sameBody(c.k, *r->final, *shape);
            return good;
        };
        const auto& list = std::get<std::vector<Json>>(conv);
        bool good = check(list);
        if (!good && c.alternative && c.alternative->size() == list.size()) {
            auto& feats = c.element["features"];
            feats.erase(feats.end() - static_cast<std::ptrdiff_t>(list.size()), feats.end());
            c.touch();
            good = check(*c.alternative);
        }
        if (!list.empty()) e.feature = list.back()["id"].get<std::string>();
        if (!good) {
            res.ok = false;
            res.failedAt = i;
            res.reason = "shapeMismatch";
            return res;
        }
        if (!c.notes.empty()) e.kind = ReportKind::Approximate, e.reasons = c.notes;
        entries.push_back(e);
    }
    return res;
}

void applyColors(Ctx& c, const Object& body, ReportEntry& entry) {
    const Property* tp = body.prop("Tip");
    const std::string tip = tp ? tp->link() : std::string();
    auto it = c.colorsOf.find(tip);
    const Object* shaped = c.fc.find(tip);
    if (it == c.colorsOf.end()) it = c.colorsOf.find(body.name), shaped = &body;
    if (it == c.colorsOf.end() || !shaped) return;
    const std::vector<uint32_t>& colors = it->second;
    std::map<uint32_t, size_t> count;
    for (uint32_t v : colors) ++count[v];
    uint32_t base = colors[0];
    for (const auto& [v, n] : count)
        if (n > count[base]) base = v;
    if (base != FCSTD_DEFAULT_SHAPE_COLOR) c.element["color"] = hexColor(base);
    if (colors.size() == 1 || count.size() == 1) return;
    c.touch();
    Json faces = Json::array();
    bool lost = false;
    for (size_t i = 0; i < colors.size(); ++i) {
        if (colors[i] == base) continue;
        auto names = c.faceNames(*shaped, {"Face" + std::to_string(i + 1)});
        if (!names || names->size() != 1) {
            lost = true;
            continue;
        }
        faces.push_back(Json{{"face", (*names)[0]}, {"color", hexColor(colors[i])}});
    }
    if (!faces.empty()) c.element["faceColors"] = faces;
    if (lost) {
        if (entry.kind == ReportKind::Transferred) entry.kind = ReportKind::Approximate;
        entry.reasons.push_back("faceColors");
    }
}

}

namespace {
const unsigned char kFreecadMaterialsData[] = {
#include "fcstd/freecad_materials_data.inc"
};
}

const Json* freecadLibraryMaterial(const std::string& uuid) {
    static const Json t = Json::parse(std::string(reinterpret_cast<const char*>(kFreecadMaterialsData), sizeof(kFreecadMaterialsData)));
    for (const auto& m : t["materials"])
        if (m["uuid"] == uuid) return &m;
    return nullptr;
}

Json freecadMaterialCopy(const Json& card) {
    Json m = Json::object();
    for (const char* k : {"name", "density", "youngModulus", "poisson", "yieldStrength", "tensileStrength", "color", "hatch"}) m[k] = card[k];
    return m;
}

std::optional<std::string> freecadMaterialUuid(const Json& material) {
    if (!material.is_object() || material.contains("id")) return std::nullopt;
    static const Json t = Json::parse(std::string(reinterpret_cast<const char*>(kFreecadMaterialsData), sizeof(kFreecadMaterialsData)));
    const nlohmann::json mine = nlohmann::json::parse(material.dump());
    for (const auto& card : t["materials"])
        if (nlohmann::json::parse(freecadMaterialCopy(card).dump()) == mine) return card["uuid"].get<std::string>();
    return std::nullopt;
}

namespace {

std::optional<Json> readMaterial(const Object& o, ReportEntry& entry) {
    auto note = [&](const std::string& r) {
        if (entry.kind == ReportKind::Transferred) entry.kind = ReportKind::Approximate;
        entry.reasons.push_back(r);
    };
    const Property* np = o.prop("MaterialName");
    if (!np) {
        if (const Property* sm = o.prop("ShapeMaterial"); sm && sm->node)
            if (const auto* pm = sm->node->child("PropertyMaterial")) {
                const std::string* u = pm->attr("uuid");
                const std::string uuid = u ? *u : std::string();
                if (const Json* card = freecadLibraryMaterial(uuid)) return freecadMaterialCopy(*card);
                if (!uuid.empty() && uuid != FCSTD_DEFAULT_MATERIAL_UUID) note("materialFreecad:" + uuid);
            }
        return std::nullopt;
    }
    auto num = [&](const char* name) -> std::optional<double> {
        const Property* p = o.prop(name);
        return p ? p->number() : std::nullopt;
    };
    auto str = [&](const char* name) -> std::optional<std::string> {
        const Property* p = o.prop(name);
        return p ? p->string() : std::nullopt;
    };
    const auto name = np->string();
    const auto rho = num("MaterialDensity"), E = num("MaterialYoungsModulus"), nu = num("MaterialPoissonRatio"),
               yield = num("MaterialYieldStrength"), ult = num("MaterialTensileStrength");
    const auto color = str("MaterialColor"), hatch = str("MaterialHatch"), id = str("MaterialId");
    auto isColor = [](const std::string& s) {
        if (s.size() != 7 || s[0] != '#') return false;
        for (size_t i = 1; i < 7; ++i)
            if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'A' && s[i] <= 'F'))) return false;
        return true;
    };
    auto isId = [](const std::string& s) {
        if (s.empty()) return false;
        for (char ch : s)
            if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'))) return false;
        return true;
    };
    static const std::set<std::string> hatches = {"metal", "nonmetal", "wood", "stone", "glass", "liquid", "ceramic", "concrete", "ground", "mesh", "backfill"};
    const bool ok = name && !name->empty() && rho && *rho > 0 && E && *E > 0 && nu && *nu >= 0 && *nu < 0.5 && ult && *ult > 0 &&
                    (!yield || *yield > 0) && color && isColor(*color) && (!hatch || hatches.count(*hatch)) && (!id || isId(*id));
    if (!ok) {
        note("materialIncomplete");
        return std::nullopt;
    }
    Json m = Json::object();
    if (id) m["id"] = *id;
    m["name"] = *name;
    m["density"] = *rho;
    m["youngModulus"] = *E;
    m["poisson"] = *nu;
    m["yieldStrength"] = yield ? Json(*yield) : Json(nullptr);
    m["tensileStrength"] = *ult;
    m["color"] = *color;
    if (hatch) m["hatch"] = *hatch;
    return m;
}

void importBody(Ctx& c, const Object& body) {
    const auto feats = bodyFeatures(c, body);
    const std::string elId = c.allocate(doc::IdKind::Element);
    c.element = Json{{"id", elId}, {"kind", "part"}, {"name", body.label()}, {"rollback", nullptr}, {"features", Json::array()}};
    std::vector<ReportEntry> entries;
    int baseAt = -1;
    std::map<int, std::string> baseReasons;
    const doc::Counters counters0 = c.base.counters();
    for (;;) {
        c.base.counters() = counters0;
        c.base.counters().element = std::max(c.base.counters().element, counters0.element);
        auto a = attemptBody(c, body, feats, baseAt, entries);
        if (a.ok) break;
        baseReasons[a.failedAt] = a.reason;
        if (a.failedAt < 0 || a.failedAt <= baseAt) {
            c.base.counters() = counters0;
            c.element["features"] = Json::array();
            entries.clear();
            for (const Object* o : feats) {
                ReportEntry e = entryOf(*o, ReportKind::Skipped);
                e.reasons.push_back("noShape");
                entries.push_back(e);
            }
            break;
        }
        baseAt = a.failedAt;
    }
    for (auto& e : entries) {
        for (size_t i = 0; i < feats.size(); ++i)
            if (feats[i]->name == e.object && baseReasons.count(int(i))) e.reasons.push_back(baseReasons[int(i)]);
    }
    ReportEntry be = entryOf(body, ReportKind::Transferred);
    be.feature = elId;
    c.elementOf[body.name] = elId;
    for (const auto& [object, feature] : c.featureOf)
        if (const Object* o = c.fc.find(object); o && o->type == "PartDesign::CoordinateSystem") c.csysOf[object] = {elId, feature};
    if (const Property* bf = body.prop("BaseFeature"); bf && !bf->link().empty()) {
        be.kind = ReportKind::Approximate;
        be.reasons.push_back("baseFeature:" + bf->link());
    }
    c.report.push_back(be);
    const size_t beIndex = c.report.size() - 1;
    if (const Property* bf = body.prop("BaseFeature"); bf && !bf->link().empty())
        if (const Object* bo = c.fc.find(bf->link())) {
            ReportEntry e = entryOf(*bo, ReportKind::BaseBody);
            e.feature = elId;
            c.report.push_back(e);
        }
    for (auto& e : entries) c.report.push_back(e);
    applyColors(c, body, c.report[size_t(beIndex)]);
    if (auto m = readMaterial(body, c.report[size_t(beIndex)])) c.element["material"] = *m;
    if (!appendElement(c, c.element)) {
        c.element["features"] = Json::array();
        appendElement(c, c.element);
    }
}

void importLooseSolid(Ctx& c, const Object& o) {
    auto shape = c.fcShape(o);
    ReportEntry e = entryOf(o, ReportKind::BaseBody);
    if (!shape) {
        e.kind = ReportKind::Skipped;
        e.reasons.push_back("noShape");
        c.report.push_back(e);
        return;
    }
    auto brep = kernel::exchange(c.k).shapeToBrep(*shape);
    if (!brep) {
        e.kind = ReportKind::Skipped;
        e.reasons.push_back("noShape");
        c.report.push_back(e);
        return;
    }
    const std::string elId = c.allocate(doc::IdKind::Element);
    const std::string fid = c.allocate(doc::IdKind::Feature);
    Json el{{"id", elId}, {"kind", "body"}, {"name", o.label()}, {"rollback", nullptr},
            {"features", Json::array({Json{{"id", fid}, {"type", "import"}, {"name", doc::nameBase("feature.import")}, {"suppressed", false}, {"brep", *brep},
                                           {"source", o.label()}}})}};
    if (auto ci = c.colorsOf.find(o.name); ci != c.colorsOf.end()) {
        const std::vector<uint32_t>& colors = ci->second;
        std::map<uint32_t, size_t> count;
        for (uint32_t v : colors) ++count[v];
        uint32_t base = colors[0];
        for (const auto& [v, n] : count)
            if (n > count[base]) base = v;
        if (base != FCSTD_DEFAULT_SHAPE_COLOR) el["color"] = hexColor(base);
        if (count.size() > 1) {
            c.element = el;
            c.touch();
            Json faces = Json::array();
            bool lost = false;
            for (size_t i = 0; i < colors.size(); ++i) {
                if (colors[i] == base) continue;
                auto names = c.faceNames(o, {"Face" + std::to_string(i + 1)});
                if (!names || names->size() != 1) {
                    lost = true;
                    continue;
                }
                faces.push_back(Json{{"face", (*names)[0]}, {"color", hexColor(colors[i])}});
            }
            if (!faces.empty()) el["faceColors"] = faces;
            if (lost) e.reasons.push_back("faceColors");
            c.element = Json();
            c.touch();
        }
    }
    {
        ReportEntry me = e;
        me.kind = ReportKind::Transferred;
        if (auto m = readMaterial(o, me)) el["material"] = *m;
        for (const auto& r : me.reasons)
            if (std::find(e.reasons.begin(), e.reasons.end(), r) == e.reasons.end()) e.reasons.push_back(r);
    }
    if (!appendElement(c, el)) {
        e.kind = ReportKind::Skipped;
        e.reasons.push_back("invalid");
        c.report.push_back(e);
        return;
    }
    e.feature = elId;
    c.elementOf[o.name] = elId;
    c.report.push_back(e);
}

}
}

std::vector<std::string> linkedFiles(const FcDocument& fc) {
    std::vector<std::string> out;
    for (const auto& o : fc.objects) {
        if (o.type != "App::Link") continue;
        const Property* lp = o.prop("LinkedObject");
        const std::string f = lp ? lp->xlinkSub().file : std::string();
        if (!f.empty() && std::find(out.begin(), out.end(), f) == out.end()) out.push_back(f);
    }
    return out;
}

Result<ImportResult> importDocument(const FcDocument& fc, const kernel::Kernel& k, const ImportOptions& options) {
    using namespace detail;
    Ctx c(fc, k);
    c.options = options;
    c.base = doc::createNew("mm", "deg");
    c.base.elements().clear();
    c.base.counters() = doc::Counters{};
    c.colorsOf = shapeAppearances(fc);
    c.linkColorOf = linkColors(fc);
    markCopyObjects(c);
    importVariables(c);

    std::set<std::string> inBody;
    for (const auto& o : fc.objects) {
        if (o.type != "PartDesign::Body") continue;
        inBody.insert(o.name);
        if (const Property* g = o.prop("Group"))
            for (const auto& n : g->linkList()) inBody.insert(n);
        if (const Property* bf = o.prop("BaseFeature"); bf && !bf->link().empty()) inBody.insert(bf->link());
        if (const Property* org = o.prop("Origin"); org && !org->link().empty()) inBody.insert(org->link());
    }
    std::set<std::string> inAssembly;
    for (const auto& o : fc.objects) {
        if (o.type != "Assembly::AssemblyObject") continue;
        inAssembly.insert(o.name);
        if (const Property* org = o.prop("Origin"); org && !org->link().empty()) inAssembly.insert(org->link());
        if (const Property* g = o.prop("Group"))
            for (const auto& n : g->linkList()) {
                const Object* m = fc.find(n);
                if (!m || m->type == "PartDesign::Body" || (m->type.rfind("Part::", 0) == 0 && fc.shape(*m))) continue;
                inAssembly.insert(n);
                if (m->type == "Assembly::JointGroup" || m->type == "Assembly::AssemblyLink" || isAssemblyAuxGroup(*m))
                    if (const Property* jg = m->prop("Group"))
                        for (const auto& j : jg->linkList()) inAssembly.insert(j);
                if (m->type == "Assembly::AssemblyLink")
                    if (const Property* org = m->prop("Origin"); org && !org->link().empty()) inAssembly.insert(org->link());
            }
    }
    std::set<std::string> toolBodies;
    for (const auto& o : fc.objects)
        if (o.type == "PartDesign::Boolean" && inBody.count(o.name))
            if (const Property* g = o.prop("Group"))
                for (const auto& n : g->linkList())
                    if (const Object* m = fc.find(n); m && m->type == "PartDesign::Body") toolBodies.insert(n);
    for (const auto& o : fc.objects) {
        if (c.copyObjects.count(o.name)) continue;
        if (o.type == "PartDesign::Body" && toolBodies.count(o.name)) {
            ReportEntry e = entryOf(o, ReportKind::Skipped);
            e.reasons.push_back("booleanTool");
            c.report.push_back(e);
        } else if (o.type == "PartDesign::Body") {
            importBody(c, o);
        } else if (o.type == "Spreadsheet::Sheet" || o.type == "App::VarSet" || isOriginFeature(o) || inBody.count(o.name) ||
                   inAssembly.count(o.name)) {
            continue;
        } else if (o.type.rfind("Part::", 0) == 0 && fc.shape(o)) {
            importLooseSolid(c, o);
        } else {
            ReportEntry e = entryOf(o, ReportKind::Skipped);
            e.reasons.push_back("unsupportedType");
            c.report.push_back(e);
        }
    }
    std::set<std::string> doneAssemblies, visiting;
    std::function<void(const Object&)> assemblyFirst = [&](const Object& a) {
        if (doneAssemblies.count(a.name) || !visiting.insert(a.name).second) return;
        if (const Property* g = a.prop("Group"))
            for (const auto& n : g->linkList())
                if (const Object* m = fc.find(n); m && (m->type == "App::Link" || m->type == "Assembly::AssemblyLink"))
                    if (const Property* lp = m->prop("LinkedObject"); lp && lp->xlinkSub().file.empty())
                        if (const Object* t = fc.find(lp->xlinkSub().object); t && t->type == "Assembly::AssemblyObject")
                            assemblyFirst(*t);
        visiting.erase(a.name);
        if (doneAssemblies.insert(a.name).second) importAssembly(c, a);
    };
    for (const auto& o : fc.objects)
        if (o.type == "Assembly::AssemblyObject") assemblyFirst(o);
    if (c.base.elements().empty()) return Error("FCSTD_NO_OBJECTS");
    dropUnusedCellVariables(c);
    if (auto st = doc::validate(c.base); !st) return st.error();
    std::map<std::string, size_t> order;
    for (size_t i = 0; i < fc.objects.size(); ++i) order[fc.objects[i].name] = i;
    std::stable_sort(c.report.begin(), c.report.end(),
                     [&](const ReportEntry& a, const ReportEntry& b) { return order[a.object] < order[b.object]; });
    return ImportResult{std::move(c.base), std::move(c.report), std::move(c.elementOf)};
}

Result<ImportResult> importFcstd(const std::string& bytes, const kernel::Kernel& k) {
    auto fc = readFcstd(bytes);
    if (!fc) return fc.error();
    return importDocument(*fc, k);
}

}
