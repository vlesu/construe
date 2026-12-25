// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_assembly/assembly.h"

#include "api/assembly_detail.h"
#include "api/core.h"
#include "api/errors.h"
#include "api/theme_host.h"
#include "api_assembly/assembly_session.h"
#include "base_geom/constants.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "library/package.h"
#include "mold/mold.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

namespace construe::api {

namespace {

struct LibRow {
    std::string name;
    std::map<std::string, std::string> cells;
    double operator()(const std::string& c) const {
        auto it = cells.find(c);
        if (it == cells.end()) return std::nan("");
        std::string t = it->second;
        if (t.size() > 3 && t.compare(t.size() - 3, 3, " mm") == 0) t.resize(t.size() - 3);
        char* end = nullptr;
        const double v = std::strtod(t.c_str(), &end);
        return end != t.c_str() && *end == 0 ? v : std::nan("");
    }
};

std::vector<LibRow> libRows(const library::Catalog& cat, const std::string& id) {
    std::vector<LibRow> out;
    const library::CatalogItem* item = cat.find(id);
    if (!item) return out;
    const auto& s = item->package.sizes;
    for (const auto& r : s.rows) {
        LibRow x{r.name, {}};
        for (size_t i = 0; i < s.columns.size() && i < r.values.size(); ++i) x.cells[s.columns[i]] = r.values[i];
        out.push_back(std::move(x));
    }
    return out;
}

Vec3 vec(const Json& j) { return Vec3(j[0].get<double>(), j[1].get<double>(), j[2].get<double>()); }

struct MoldFrame {
    Vec3 x = Vec3::UnitX(), y = Vec3::UnitY(), z = Vec3::UnitZ();
    Point3 world(double a, double b, double c) const { return a * x + b * y + c * z; }
};

regen::Motion3 placed(const Vec3& u, const Vec3& w, const Point3& at) {
    regen::Motion3 m;
    m.R.col(0) = u.normalized();
    m.R.col(1) = w.normalized();
    m.R.col(2) = m.R.col(0).cross(m.R.col(1));
    m.t = at;
    return m;
}

constexpr double MOLD_INTERFERENCE_MIN_VOLUME = 1e-3;
constexpr double MOLD_EJECT_MARGIN = 2;
constexpr double MOLD_PIN_OFFSET = 0.37;

struct Piece {
    std::string role, name;
    std::string element;
    std::string package, row;
    regen::Motion3 world;
    std::string group = "fixed";
    Vec3 slide = Vec3::Zero();
    double tanAlpha = 0;
};

void setMoldVariable(doc::Document& nd, const std::string& name, double v, const std::string& unit) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.6g %s", v, unit.c_str());
    for (auto& x : nd.variables())
        if (x.name == name) {
            x.expr = buf;
            return;
        }
    doc::Variable x;
    x.id = doc::allocate(nd, doc::IdKind::Variable);
    x.name = name, x.expr = buf;
    nd.variables().push_back(x);
}

std::optional<double> moldVariable(const doc::Document& d, const std::string& name) {
    for (const auto& x : d.variables())
        if (x.name == name) {
            char* end = nullptr;
            const double v = std::strtod(x.expr.c_str(), &end);
            if (end != x.expr.c_str()) return v;
        }
    return std::nullopt;
}

struct MoldContext {
    std::string moving, ejector;
    std::vector<std::pair<std::string, Vec3>> slides;
    std::string part, feature;
};

std::optional<MoldContext> moldContext(const doc::Document& d, const doc::Element& a) {
    MoldContext c;
    for (const auto& f : a.features()) {
        if (f->type() != doc::FeatureType::MoldPocket || !f->pattern()) continue;
        const Json& def = f->pattern()->def();
        for (const char* key : {"plate", "insert"}) {
            const std::string p = def.value(key, std::string());
            const auto s1 = p.find('/');
            if (s1 == std::string::npos) continue;
            if (c.moving.empty()) c.moving = p.substr(0, s1);
            const auto s2 = p.find('/', s1 + 1);
            if (s2 != std::string::npos && c.ejector.empty()) c.ejector = p.substr(s1 + 1, s2 - s1 - 1);
        }
        const std::string ins = def.value("insert", std::string());
        if (def.contains("travel") && std::count(ins.begin(), ins.end(), '/') == 1) {
            const Vec3 t = vec(def["travel"]);
            if (t.norm() > 0 && std::none_of(c.slides.begin(), c.slides.end(), [&](const auto& x) { return x.first == ins; }))
                c.slides.push_back({ins, t.normalized()});
        }
    }
    if (c.moving.empty()) return std::nullopt;
    for (const auto& in : a.instances())
        if (in.id() == c.moving)
            if (const int mi = d.elementIndex(in.refElement()); mi >= 0)
                for (const auto& x : d.elements()[size_t(mi)].instances())
                    if (const int ei = d.elementIndex(x.refElement()); ei >= 0 && x.refFile().empty()) {
                        const doc::Element& e = d.elements()[size_t(ei)];
                        if (e.features().empty() || e.features().front()->type() != doc::FeatureType::Derive || !e.features().front()->pattern()) continue;
                        const Json& dd = e.features().front()->pattern()->def();
                        const std::string body = dd.value("body", std::string());
                        if (body.size() > 7 && body.compare(body.size() - 2, 2, ".1") == 0) {
                            c.part = dd.value("element", std::string());
                            c.feature = body.substr(5, body.size() - 7);
                        }
                    }
    if (c.part.empty()) return std::nullopt;
    return c;
}

bool validMoldOptions(const Json& o) {
    if (!o.is_object()) return false;
    auto positive = [](const Json& v) { return v.is_number() && std::isfinite(v.get<double>()) && v.get<double>() > 0; };
    auto point = [](const Json& v) {
        return v.is_array() && v.size() == 2 && v[0].is_number() && v[1].is_number() && std::isfinite(v[0].get<double>()) && std::isfinite(v[1].get<double>());
    };
    for (auto it = o.begin(); it != o.end(); ++it) {
        const std::string& k = it.key();
        const Json& v = it.value();
        if (k == "feature") {
            if (!v.is_string()) return false;
        } else if (k == "wall" || k == "ejectorDiameter" || k == "alpha" || k == "open" || k == "eject") {
            if (!positive(v) || (k == "alpha" && v.get<double>() >= 90)) return false;
        } else if (k == "coolingDiameter") {
            if (!v.is_number() || !std::isfinite(v.get<double>()) || v.get<double>() < 0) return false;
        } else if (k == "size") {
            if (!v.is_array() || v.size() != 2 || !positive(v[0]) || !positive(v[1])) return false;
        } else if (k == "ejectors") {
            if (!v.is_array() || !std::all_of(v.begin(), v.end(), point)) return false;
        } else {
            return false;
        }
    }
    return true;
}

std::array<double, 3> shifted(const std::array<double, 3>& p, const Vec3& v) { return {p[0] + v.x(), p[1] + v.y(), p[2] + v.z()}; }

}

Result<MoldAssembly> AssemblyApi::assembleMold(const std::string& part, const Json& options) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (!validMoldOptions(options)) return badArg("options");
    const doc::Document& D = self().doc();
    const int pi = D.elementIndex(part);
    if (pi < 0 || D.elements()[size_t(pi)].kind() != "part") return notPart(part);
    const doc::Element& pe = D.elements()[size_t(pi)];
    std::string moldId = options.value("feature", std::string());
    for (const auto& f : pe.features())
        if (moldId.empty() || f->id() == moldId)
            if (f->type() == doc::FeatureType::Mold && !f->suppressed()) moldId = moldId.empty() || f->id() == moldId ? f->id() : moldId;
    if (moldId.empty() || !pe.find(moldId) || pe.find(moldId)->type() != doc::FeatureType::Mold) return Error("API_MOLD_NO_FEATURE").with("id", part);
    doc::Document pd = D;
    pd.activeElement() = part;
    auto pr = ThemeHost(self().session).elementResult(pd);
    if (!pr) return pr.error();
    if (!*pr || !(*pr)->final || !(*pr)->final->molds.count(moldId)) return Error("API_STATE_UNAVAILABLE");
    const regen::PartState& ps = *(*pr)->final;
    const Json& rep = ps.molds.at(moldId);
    MoldFrame F{vec(rep["frame"]["x"]), vec(rep["frame"]["y"]), vec(rep["frame"]["z"])};
    int axis = -1;
    for (int i = 0; i < 3; ++i)
        if (std::abs(std::abs(F.z[i]) - 1) < 1e-9) axis = i;
    if (axis < 0) return Error("API_MOLD_DIRECTION");
    const Vec3 bmin = vec(rep["blockMin"]), bmax = vec(rep["blockMax"]);
    const double zp = rep["parting"].get<double>();
    const kernel::Kernel& k = self().k_;
    BBox3 partBox;
    partBox.setEmpty();
    for (const auto& b : ps.bodies)
        if (b.id == rep["part"].get<std::string>()) {
            const BBox3 wb = kernel::measure(k).bbox(b.shape);
            for (int i = 0; i < 8; ++i) {
                const Point3 p((i & 1) ? wb.max().x() : wb.min().x(), (i & 2) ? wb.max().y() : wb.min().y(), (i & 4) ? wb.max().z() : wb.min().z());
                partBox.extend(Point3(p.dot(F.x), p.dot(F.y), p.dot(F.z)));
            }
        }
    if (partBox.isEmpty()) return Error("API_STATE_UNAVAILABLE");
    const double hv = bmax.z() - zp, hc = zp - bmin.z();
    const double bx = bmax.x() - bmin.x(), by = bmax.y() - bmin.y();
    const double cx = 0.5 * (bmin.x() + bmax.x()), cy = 0.5 * (bmin.y() + bmax.y());
    const auto cat = self().libraryCatalog();
    const bool swap = by > bx;
    const double lx = swap ? by : bx, ly = swap ? bx : by;
    const double wall = options.value("wall", 1.5 * std::max(hv, hc));
    const auto plates = libRows(*cat, "gost-22065.mold-plate");
    std::optional<std::pair<double, double>> size;
    for (const auto& r : plates) {
        const double L = r("L"), B = r("B");
        if (L < lx + 2 * wall || B < ly + 2 * wall || r("A") - r("d1") <= lx || r("A1") - r("d1") <= ly) continue;
        if (!size || L * B < size->first * size->second - 1e-9 || (std::abs(L * B - size->first * size->second) < 1e-9 && L < size->first)) size = {L, B};
    }
    if (options.contains("size") && options["size"].is_array()) size = {options["size"][0].get<double>(), options["size"][1].get<double>()};
    if (!size) return Error("API_MOLD_NO_PLATES").with("name", std::string("gost-22065.mold-plate"));
    const double L = size->first, B = size->second;
    auto plateRow = [&](const std::string& pkg, double minH, const char* hcol) -> std::optional<LibRow> {
        std::optional<LibRow> best;
        for (const auto& r : libRows(*cat, pkg))
            if (std::abs(r("L") - L) < 1e-9 && std::abs(r("B") - B) < 1e-9 && (std::isnan(minH) || r(hcol) >= minH - 1e-9))
                if (!best || r(hcol) < (*best)(hcol)) best = r;
        return best;
    };
    const auto rowA = plateRow("gost-22065.mold-plate", hv + 10, "H"), rowB = plateRow("gost-22065.mold-plate", hc + 10, "H");
    const auto rowS = plateRow("gost-22065.mold-plate", 25, "H");
    const auto rowC = plateRow("gost-22066.mold-plate", std::nan(""), "H");
    const auto rowE = plateRow("gost-22068.mold-plate", std::nan(""), "s"), rowR = plateRow("gost-22070.mold-plate", std::nan(""), "S");
    if (!rowA || !rowB || !rowS || !rowC || !rowE || !rowR) return Error("API_MOLD_NO_PLATES").with("name", std::to_string(int(L)) + "×" + std::to_string(int(B)));
    const double HA = (*rowA)("H"), HB = (*rowB)("H"), HS = (*rowS)("H"), HC = (*rowC)("H"), sE = (*rowE)("s"), sR = (*rowR)("S");
    const double A = (*rowA)("A"), A1 = (*rowA)("A1"), dG = (*rowA)("d");
    const double eject = options.value("eject", std::max(zp - partBox.min().z(), 0.0) + 10);
    std::optional<LibRow> rowSp;
    {
        double bestL = -1;
        for (const auto& r : libRows(*cat, "ost-92-1274.mold-spacer"))
            if (r("L") <= L + 1e-9 && r("L") > bestL) bestL = r("L");
        for (const auto& r : libRows(*cat, "ost-92-1274.mold-spacer"))
            if (std::abs(r("L") - bestL) < 1e-9 && r("H") >= sE + sR + eject + 10 - 1e-9 && (!rowSp || r("H") < (*rowSp)("H"))) rowSp = r;
        if (!rowSp)
            for (const auto& r : libRows(*cat, "ost-92-1274.mold-spacer"))
                if (std::abs(r("L") - bestL) < 1e-9 && (!rowSp || r("H") > (*rowSp)("H"))) rowSp = r;
    }
    if (!rowSp) return Error("API_MOLD_NO_PLATES").with("name", std::string("ost-92-1274.mold-spacer"));
    const double HSp = (*rowSp)("H"), BSp = (*rowSp)("B");
    const double zA = zp, zCt = zp + HA, zTop = zCt + HC;
    const double zB = zp - HB, zS = zB - HS, zSp = zS - HSp, zCb = zSp - HC;
    const double zRet = zSp + sR, zRetTop = zRet + sE;
    const Vec3 u = swap ? F.y : F.x;
    const Point3 C = F.world(cx, cy, 0);
    auto at = [&](double pu, double pv, double z) { return Point3(C + pu * u + pv * (u.cross(F.z)) + z * F.z); };
    auto up = [&](const Point3& p) { return placed(u, F.z, p); };
    auto down = [&](const Point3& p) { return placed(u, -F.z, p); };
    std::vector<Piece> pieces;
    auto lib = [&](const std::string& role, const std::string& name, const std::string& pkg, const LibRow& row, const regen::Motion3& m, const std::string& group) {
        Piece p;
        p.role = role, p.name = name, p.package = pkg, p.row = row.name, p.world = m, p.group = group;
        pieces.push_back(p);
    };
    struct Derived {
        std::string role, name, body, group;
    };
    std::vector<Derived> derived = {{"cavity", "Матрица", rep["cavity"].get<std::string>(), "fixed"},
                                    {"core", "Знак", rep["core"].get<std::string>(), "moving"},
                                    {"part", "Отливка", rep["part"].get<std::string>(), "ejector"}};
    std::vector<std::pair<std::string, Json>> sides;
    for (const auto& f : pe.features()) {
        if (f->suppressed() || !ps.molds.count(f->id())) continue;
        const Json& r = ps.molds.at(f->id());
        const std::string kind = r.value("kind", std::string());
        if (kind == "moldInsert") derived.push_back({"insert", "Вставка", r["body"].get<std::string>(), r.value("owner", std::string()) == rep["cavity"].get<std::string>() ? "fixed" : "moving"});
        if (kind == "moldSide" && r.value("type", std::string()) == "slider") {
            derived.push_back({"slider", "Ползун", "body:" + f->id(), "slider"});
            sides.emplace_back(f->id(), r);
        }
    }
    lib("plateA", "Плита обоймы A", "gost-22065.mold-plate", *rowA, down(at(0, 0, zA + HA)), "fixed");
    lib("clampTop", "Плита крепления верхняя", "gost-22066.mold-plate", *rowC, up(at(0, 0, zCt)), "fixed");
    lib("plateB", "Плита обоймы B", "gost-22065.mold-plate", *rowB, up(at(0, 0, zB)), "moving");
    lib("support", "Плита опорная", "gost-22065.mold-plate", *rowS, up(at(0, 0, zS)), "moving");
    for (int sgn : {-1, 1}) lib("spacer", "Брус", "ost-92-1274.mold-spacer", *rowSp, up(at(0, sgn * (B / 2 - BSp / 2), zSp)), "moving");
    lib("clampBottom", "Плита крепления нижняя", "gost-22066.mold-plate", *rowC, down(at(0, 0, zSp)), "moving");
    lib("ejectorBack", "Плита толкателедержателя", "gost-22070.mold-plate", *rowR, up(at(0, 0, zSp)), "ejector");
    lib("ejectorPlate", "Плита толкателей", "gost-22068.mold-plate", *rowE, up(at(0, 0, zRet)), "ejector");
    std::optional<LibRow> pillar, bush;
    for (const auto& r : libRows(*cat, "gost-22072.mold-pillar"))
        if (std::abs(r("d") - dG) < 1e-9 && r("l1") <= HA + 1e-9 && r("l") <= HB + HS + 1e-9)
            if (!pillar || r("l1") > (*pillar)("l1") + 1e-9 || (std::abs(r("l1") - (*pillar)("l1")) < 1e-9 && r("l") > (*pillar)("l"))) pillar = r;
    for (const auto& r : libRows(*cat, "gost-22074.mold-bush"))
        if (std::abs(r("d") - dG) < 1e-9 && r("L") <= HB + 1e-9 && (!bush || r("L") > (*bush)("L"))) bush = r;
    for (int su : {-1, 1})
        for (int sv : {-1, 1}) {
            if (pillar) lib("pillar", "Колонка", "gost-22072.mold-pillar", *pillar, down(at(su * A / 2, sv * A1 / 2, zp + (*pillar)("l1"))), "fixed");
            if (bush) lib("bush", "Втулка", "gost-22074.mold-bush", *bush, down(at(su * A / 2, sv * A1 / 2, zp)), "moving");
        }
    const double px = 0.5 * (partBox.min().x() + partBox.max().x()), py = 0.5 * (partBox.min().y() + partBox.max().y());
    std::optional<LibRow> sprue;
    for (const auto& r : libRows(*cat, "gost-22077.mold-sprue-bush"))
        if (r("L") <= zTop - partBox.max().z() + 1e-9 && (!sprue || r("L") > (*sprue)("L") + 1e-9)) sprue = r;
    if (sprue) {
        Piece p;
        p.role = "sprue", p.name = "Втулка литниковая", p.package = "gost-22077.mold-sprue-bush", p.row = sprue->name;
        p.world = placed(F.x, -F.z, F.world(px, py, zTop));
        pieces.push_back(p);
    }
    for (const auto& r : libRows(*cat, "mold.centering-ring"))
        if (std::abs(r("D") - 100) < 1e-9) {
            Piece p;
            p.role = "ring", p.name = "Кольцо центрирующее", p.package = "mold.centering-ring", p.row = r.name;
            p.world = placed(F.x, F.z, F.world(px, py, zTop));
            pieces.push_back(p);
        }
    std::vector<std::array<double, 2>> points;
    if (options.contains("ejectors"))
        for (const auto& q : options["ejectors"]) points.push_back({q[0].get<double>(), q[1].get<double>()});
    else
        for (int su : {-1, 1})
            for (int sv : {-1, 1})
                points.push_back({px + su * 0.25 * (partBox.max().x() - partBox.min().x()), py + sv * 0.25 * (partBox.max().y() - partBox.min().y())});
    const double ed = options.value("ejectorDiameter", 4.0);
    std::vector<double> ejectorLengths;
    for (const auto& r : libRows(*cat, "mold.ejector-pin"))
        if (std::abs(r("d") - ed) < 1e-9) ejectorLengths.push_back(r("L"));
    std::sort(ejectorLengths.begin(), ejectorLengths.end());
    const regen::Body* coreBody = nullptr;
    for (const auto& b : ps.bodies)
        if (b.id == rep["core"].get<std::string>()) coreBody = &b;
    std::vector<std::string> warnings;
    for (const auto& q : points) {
        double lo = bmin.z(), hi = bmax.z();
        if (coreBody)
            for (int it = 0; it < 48; ++it) {
                const double mid = 0.5 * (lo + hi);
                (kernel::geometry(k).rayHitsShape(coreBody->shape, F.world(q[0], q[1], mid), F.z, 0) ? lo : hi) = mid;
            }
        auto len = mold::nearestLength(ejectorLengths, lo - zRetTop);
        if (!len) {
            warnings.push_back("API_MOLD_EJECTOR_LENGTH");
            continue;
        }
        char row[32];
        std::snprintf(row, sizeof row, "%g×%g", ed, *len);
        for (const auto& r : libRows(*cat, "mold.ejector-pin"))
            if (r.name == row) {
                Piece p;
                p.role = "ejector", p.name = "Толкатель", p.package = "mold.ejector-pin", p.row = r.name, p.group = "ejector";
                p.world = placed(F.x, -F.z, F.world(q[0], q[1], zRetTop + r("k")));
                pieces.push_back(p);
            }
    }
    {
        std::optional<LibRow> rp;
        for (const auto& r : libRows(*cat, "mold.return-pin"))
            if (std::abs(r("d") - 10) < 1e-9 && r("L") <= zp - zRetTop + 1e-9 && (!rp || r("L") > (*rp)("L"))) rp = r;
        if (rp)
            for (int su : {-1, 1}) {
                Piece p;
                p.role = "returnPin", p.name = "Толкатель возвратный", p.package = "mold.return-pin", p.row = rp->name, p.group = "ejector";
                p.world = placed(u, -F.z, at(su * 0.5 * (0.5 * lx + 0.5 * (A - (*rowA)("d1"))), 0, zRetTop + (*rp)("k")));
                pieces.push_back(p);
            }
    }
    const double alpha = options.value("alpha", 18.0) * PI / 180;
    std::vector<std::pair<std::string, std::pair<Vec3, double>>> slideOf;
    for (const auto& [fid, r] : sides) slideOf.push_back({"body:" + fid, {vec(r["retract"]).normalized(), r["stroke"].get<double>()}});
    const Vec3 across = u.cross(F.z).normalized();
    auto slideSide = [&](const Vec3& dir) {
        return std::any_of(slideOf.begin(), slideOf.end(), [&](const auto& x) { return x.second.first.dot(dir) > 0.7; });
    };
    const double dS = L <= 180 ? 8 : L <= 220 ? 10 : L <= 320 ? 12 : L <= 400 ? 16 : 20;
    auto screwRow = [&](double lo, double hi) -> std::optional<LibRow> {
        std::optional<LibRow> best;
        for (const auto& r : libRows(*cat, "gost-r-iso-4762.screw"))
            if (std::abs(r("d") - dS) < 1e-9 && r("l") >= lo - 1e-9 && r("l") <= hi + 1e-9 && (!best || r("l") > (*best)("l"))) best = r;
        return best;
    };
    {
        std::optional<LibRow> head = screwRow(0, 1e9);
        const double kS = head ? (*head)("k") : 0;
        if (head) {
            const double rest = HC - kS;
            if (auto sc = screwRow(rest + dS, rest + std::min(1.5 * dS, HA - 3))) {
                const std::vector<std::array<double, 2>> where = {{0.5 * A, 0}, {-0.5 * A, 0}, {0, 0.5 * A1}, {0, -0.5 * A1}};
                for (const auto& w : where) {
                    if (slideSide(w[0] != 0 ? Vec3((w[0] > 0 ? 1.0 : -1.0) * u) : Vec3((w[1] > 0 ? 1.0 : -1.0) * across))) continue;
                    Piece p;
                    p.role = "screw", p.name = "Винт", p.package = "gost-r-iso-4762.screw", p.row = sc->name, p.group = "fixed";
                    p.world = up(at(w[0], w[1], zTop - kS));
                    pieces.push_back(p);
                }
            }
            const double ASp = (*rowSp)("A");
            const double pillarTip = pillar ? zp + (*pillar)("l1") - (*pillar)("L") : 1e300;
            for (int sv : {-1, 1})
                for (int su : {-1, 1}) {
                    const double pu = su * 0.5 * ASp, pv = sv * (0.5 * B - 0.5 * BSp);
                    const bool onPillar = pillar && std::hypot(pu - su * 0.5 * A, pv - sv * 0.5 * A1) < 0.5 * (*pillar)("d1") + 0.5 * dS + 1;
                    const double base = rest + HSp;
                    double deep = std::min(1.5 * dS, HS - 3);
                    if (onPillar) deep = std::min(deep, pillarTip - 1 - zS);
                    std::optional<LibRow> sc = deep >= 0.5 * dS ? screwRow(base + 0.5 * dS, base + deep) : std::nullopt;
                    if (!sc) sc = screwRow(rest + dS, base - 2);
                    if (!sc) continue;
                    Piece p;
                    p.role = "screw", p.name = "Винт", p.package = "gost-r-iso-4762.screw", p.row = sc->name, p.group = "moving";
                    p.world = down(at(pu, pv, zCb + kS));
                    pieces.push_back(p);
                }
        }
    }
    const double cd = options.value("coolingDiameter", 8.0);
    const double pillarR = pillar ? 0.5 * (*pillar)("D") : 0.5 * (*rowA)("d1");
    const double coolGap = std::min(0.5 * ly + 0.5 * cd + 3, 0.5 * A1 - pillarR - 0.5 * cd - std::max(0.5 * cd, 3.0) - 0.5);
    const double zCoolA = zp + 0.5 * std::min(hv, HA), zCoolB = zp - 0.5 * std::min(hc, HB);
    if (cd > 0) {
        std::optional<LibRow> plug;
        for (const auto& r : libRows(*cat, "gost-12202.plug"))
            if (std::abs(r("exec") - 1) < 1e-9 && r("d") >= cd + 2 - 1e-9 && (!plug || r("d") < (*plug)("d"))) plug = r;
        if (plug)
            for (int sgn : {-1, 1}) {
                if (slideSide(double(sgn) * across)) continue;
                for (const auto& [z, group] : std::vector<std::pair<double, std::string>>{{zCoolA, "fixed"}, {zCoolB, "moving"}})
                    for (int su : {-1, 1}) {
                        Piece p;
                        p.role = "plug", p.name = "Пробка", p.package = "gost-12202.plug", p.row = plug->name, p.group = group;
                        p.world = placed(F.z, double(su) * u, at(su * 0.5 * L, sgn * coolGap, z));
                        pieces.push_back(p);
                    }
            }
    }
    doc::Document nd = D;
    auto newElement = [&](const std::string& kind, const std::string& name) {
        doc::Element e;
        e.id() = doc::allocate(nd, doc::IdKind::Element);
        e.kind() = kind;
        e.name() = name;
        nd.elements().push_back(e);
        return e.id();
    };
    auto el = [&](const std::string& id) -> doc::Element& { return nd.elements()[size_t(nd.elementIndex(id))]; };
    const std::string asmId = newElement("assembly", "Форма " + pe.name());
    const std::string movId = newElement("assembly", "Подвижная половина");
    const std::string ejId = newElement("assembly", "Выталкиватель");
    MoldAssembly out;
    out.assembly = asmId;
    std::map<std::string, std::string> bodyElement;
    for (const auto& dv : derived) {
        const std::string id = newElement("part", dv.name);
        nd.activeElement() = id;
        const std::string fid = doc::allocate(nd, doc::IdKind::Feature);
        auto fj = featureJsonFromDefinition({{"type", "derive"}, {"element", part}, {"body", dv.body}}, fid, dv.name, false);
        if (!fj) return fj.error();
        auto r = applyFeatureJson(nd, fid, *fj, 0, false);
        if (!r) return r.error();
        nd = std::move(*r);
        Piece p;
        p.role = dv.role, p.name = dv.name, p.element = id, p.group = dv.group;
        for (const auto& [b, rs] : slideOf)
            if (b == dv.body) p.slide = rs.first, p.tanAlpha = std::tan(alpha);
        pieces.push_back(p);
        bodyElement[dv.body] = id;
    }
    std::map<std::string, std::vector<std::string>> paths;
    std::string movInst, ejInst;
    auto addInstance = [&](const std::string& owner, Piece& p) -> std::string {
        doc::Instance in;
        in.id() = doc::allocate(nd, doc::IdKind::Instance);
        in.name() = p.name;
        if (!p.element.empty()) {
            in.refElement() = p.element;
        } else {
            const library::CatalogItem* item = cat->find(p.package);
            if (!item) return {};
            doc::LibraryPart lp = library::embed(item->package);
            if (!nd.libraryPart(lp.id)) nd.libraryParts().push_back(lp);
            const doc::LibraryPart& c = *nd.libraryPart(lp.id);
            in.refFile() = doc::libraryRef(c.id);
            in.refElement() = item->package.element;
            in.variantRows() = {{c.sizesTable, p.row}};
            in.followCuts() = true;
        }
        const Placement pl = assembly_detail::placementOf(p.world);
        in.position() = pl.position, in.rotation() = pl.rotation;
        in.fixed() = true;
        el(owner).instances().push_back(in);
        return in.id();
    };
    {
        doc::Instance mi;
        mi.id() = doc::allocate(nd, doc::IdKind::Instance), mi.name() = "Подвижная половина", mi.refElement() = movId, mi.fixed() = true;
        el(asmId).instances().push_back(mi);
        movInst = mi.id();
        doc::Instance ei;
        ei.id() = doc::allocate(nd, doc::IdKind::Instance), ei.name() = "Выталкиватель", ei.refElement() = ejId, ei.fixed() = true;
        el(movId).instances().push_back(ei);
        ejInst = ei.id();
    }
    for (auto& p : pieces) {
        const std::string owner = p.group == "fixed" ? asmId : p.group == "ejector" ? ejId : movId;
        const std::string id = addInstance(owner, p);
        if (id.empty()) continue;
        const std::string path = p.group == "fixed" ? id : p.group == "ejector" ? movInst + "/" + ejInst + "/" + id : movInst + "/" + id;
        paths[p.role].push_back(path);
    }
    for (const auto& [body, rs] : slideOf) {
        const auto& [r, stroke] = rs;
        std::optional<LibRow> pin, wedge;
        double pinD = 1e300;
        for (const auto& x : libRows(*cat, "mold.angled-pin")) pinD = std::min(pinD, x("d"));
        for (const auto& x : libRows(*cat, "mold.locking-wedge"))
            if (x("h") <= HA + 1e-9 && (!wedge || x("b") < (*wedge)("b"))) wedge = x;
        BBox3 sb;
        sb.setEmpty();
        for (const auto& b : ps.bodies)
            if (b.id == body) sb = kernel::measure(k).bbox(b.shape);
        if (sb.isEmpty()) continue;
        const double outerHalf = 0.5 * std::abs((sb.max() - sb.min()).dot(r));
        const double pinR = 0.5 * pinD / std::cos(alpha), slideH = std::abs((sb.max() - sb.min()).dot(F.z));
        const Point3 top = Point3(0.5 * (sb.min() + sb.max())) + 0.5 * slideH * F.z + (outerHalf - pinR - 3) * r + MOLD_PIN_OFFSET * r.cross(F.z).normalized();
        const Vec3 dir = (-std::cos(alpha) * F.z + std::sin(alpha) * r).normalized();
        const double t = (zCt - top.dot(F.z)) / std::cos(alpha);
        for (const auto& x : libRows(*cat, "mold.angled-pin"))
            if (std::abs(x("d") - pinD) < 1e-9 && x("L") >= t + 0.5 * slideH / std::cos(alpha) + 3 && (!pin || x("L") < (*pin)("L"))) pin = x;
        if (pin) {
            Piece p;
            p.role = "anglePin", p.name = "Колонка наклонная", p.package = "mold.angled-pin", p.row = pin->name;
            double sink = (0.5 * (*pin)("D") * std::sin(alpha) + 0.5) / std::cos(alpha);
            if (sprue) {
                const Point3 sa = F.world(px, py, 0);
                const double need = 0.5 * (*sprue)("d") + 0.5 * (*pin)("D") + 1;
                for (int it = 0; it < 200 && sink < 0.5 * HA / std::cos(alpha); ++it) {
                    const Point3 head = top - (t - sink) * dir;
                    const Vec3 off = head - sa;
                    if ((off - off.dot(F.z) * F.z).norm() >= need) break;
                    sink += 0.5;
                }
            }
            p.world = placed(r.cross(F.z).normalized(), -dir, top - (t - (*pin)("k") - sink) * dir);
            const std::string id = addInstance(asmId, p);
            if (!id.empty()) paths["anglePin"].push_back(id);
        }
        if (wedge) {
            Piece p;
            p.role = "wedge", p.name = "Клин запирающий", p.package = "mold.locking-wedge", p.row = wedge->name;
            const double outer = 0.5 * (sb.max() - sb.min()).dot(r.cwiseAbs());
            const Point3 base = Point3(0.5 * (sb.min() + sb.max())) + (outer + 0.5 * (*wedge)("L") + 0.5 * pinD + 2) * r;
            p.world = placed(-r, F.z, Point3(base - base.dot(F.z) * F.z + zp * F.z));
            const std::string id = addInstance(asmId, p);
            if (!id.empty()) paths["wedge"].push_back(id);
        }
    }
    std::vector<std::string> features;
    auto feature = [&](const std::string& owner, const Json& def, const std::string& name) -> Status {
        nd.activeElement() = owner;
        const std::string fid = doc::allocate(nd, doc::IdKind::Feature);
        auto fj = featureJsonFromDefinition(def, fid, name, false);
        if (!fj) return fj.error();
        auto r = applyFeatureJson(nd, fid, *fj, int(el(owner).features().size()), false);
        if (!r) return r.error();
        nd = std::move(*r);
        features.push_back(fid);
        return okStatus();
    };
    auto pocket = [&](const std::string& plate, const std::string& insert, const std::string& name, const Json& travel = nullptr) -> Status {
        Json d{{"type", "moldPocket"}, {"plate", plate}, {"insert", insert}};
        if (!travel.is_null()) d["travel"] = travel;
        return feature(asmId, d, name);
    };
    auto one = [&](const std::string& role) { return paths[role].empty() ? std::string() : paths[role].front(); };
    std::vector<std::pair<std::string, std::string>> travelled;
    std::vector<std::pair<std::string, std::string>> pockets = {{one("plateA"), one("cavity")}, {one("plateB"), one("core")},
                                                                {one("plateA"), one("part")}, {one("plateB"), one("part")}};
    for (const auto& ins : paths["insert"]) pockets.push_back({one("plateA"), ins});
    for (const auto& s : paths["sprue"])
        for (const auto& t : {one("clampTop"), one("plateA"), one("cavity")}) pockets.push_back({t, s});
    for (const auto& e : paths["ejector"]) {
        for (const auto& t : {one("cavity"), one("part"), one("plateA")}) pockets.push_back({e, t});
        for (const auto& t : {one("core"), one("plateB"), one("support")}) pockets.push_back({t, e});
    }
    for (const auto& rp : paths["returnPin"])
        for (const auto& t : {one("plateB"), one("support")}) travelled.push_back({t, rp});
    for (const auto& ap : paths["anglePin"])
    {
        for (const auto& t : {one("plateB"), one("core")}) pockets.push_back({ap, t});
        for (const auto& t : {one("clampTop"), one("plateA"), one("cavity"), one("slider")}) pockets.push_back({t, ap});
    }
    for (const auto& w : paths["wedge"]) pockets.push_back({one("plateA"), w});
    {
        const auto& sp = paths["spacer"];
        for (const auto& sc : paths["screw"]) {
            const bool moving = sc.rfind(movInst + "/", 0) == 0;
            std::vector<std::string> through = moving ? std::vector<std::string>{one("clampBottom"), one("support")} : std::vector<std::string>{one("clampTop"), one("plateA")};
            if (moving)
                for (const auto& x : sp) through.push_back(x);
            for (const auto& t : through) pockets.push_back({t, sc});
        }
        for (const auto& pl : paths["plug"]) pockets.push_back({pl.rfind(movInst + "/", 0) == 0 ? one("plateB") : one("plateA"), pl});
    }
    for (const auto& [t, ins] : pockets)
        if (!t.empty() && !ins.empty())
            if (auto s = pocket(t, ins, "Карман"); !s) return s.error();
    for (const auto& [t, ins] : travelled)
        if (!t.empty() && !ins.empty())
            if (auto s = pocket(t, ins, "Карман", Json::array({eject * F.z.x(), eject * F.z.y(), eject * F.z.z()})); !s) return s.error();
    {
        size_t i = 0;
        for (const auto& [body, rs] : slideOf) {
            if (i >= paths["slider"].size()) break;
            const Vec3 tr = rs.first * (rs.second + 1);
            for (const auto& t : {one("plateB"), one("plateA")})
                if (auto s = pocket(t, paths["slider"][i], "Паз ползуна", Json::array({tr.x(), tr.y(), tr.z()})); !s) return s.error();
            ++i;
        }
    }
    if (cd > 0) {
        const Vec3 m = across;
        int ai = 0;
        for (int i = 0; i < 3; ++i)
            if (std::abs(m[i]) > 0.5) ai = i;
        const char* datum = ai == 0 ? "plane:right" : ai == 1 ? "plane:top" : "plane:front";
        const Vec3 n = Vec3::Unit(ai), ex = ai == 0 ? Vec3(-Vec3::UnitZ()) : Vec3(Vec3::UnitX());
        const double gap = coolGap;
        for (int sgn : {-1, 1}) {
            if (slideSide(double(sgn) * m)) continue;
            const double off = (C + sgn * gap * (u.cross(F.z))).dot(n);
            const bool flip = off < 0;
            nd.activeElement() = asmId;
            const std::string plane = doc::allocate(nd, doc::IdKind::Feature);
            {
                auto fj = featureJsonFromDefinition({{"type", "plane"}, {"mode", "offset"}, {"ref", {{"datum", datum}}}, {"distance", std::to_string(std::abs(off)) + " mm"}, {"flip", flip}},
                                                    plane, "Плоскость охлаждения", false);
                if (!fj) return fj.error();
                auto r = applyFeatureJson(nd, plane, *fj, int(el(asmId).features().size()), false);
                if (!r) return r.error();
                nd = std::move(*r);
            }
            const Vec3 ey = (flip ? -1.0 : 1.0) * n.cross(ex);
            Json ents = Json::array();
            int idx = 0;
            for (const double z : {zCoolA, zCoolB}) {
                const Point3 a = C + sgn * gap * (u.cross(F.z)) - (0.5 * L + 1) * u + z * F.z, b = a + (L + 2) * u;
                const std::string p1 = doc::allocate(nd, doc::IdKind::Entity), p2 = doc::allocate(nd, doc::IdKind::Entity),
                                  ln = doc::allocate(nd, doc::IdKind::Entity);
                ++idx;
                ents.push_back({{"id", p1}, {"type", "point"}, {"x", a.dot(ex)}, {"y", a.dot(ey)}});
                ents.push_back({{"id", p2}, {"type", "point"}, {"x", b.dot(ex)}, {"y", b.dot(ey)}});
                ents.push_back({{"id", ln}, {"type", "line"}, {"p1", p1}, {"p2", p2}});
            }
            const std::string sk = doc::allocate(nd, doc::IdKind::Feature);
            {
                Json def{{"type", "sketch"}, {"plane", {{"feature", plane}}}, {"entities", ents}, {"constraints", Json::array()}};
                auto fj = featureJsonFromDefinition(def, sk, "Эскиз охлаждения", false);
                if (!fj) return fj.error();
                auto r = applyFeatureJson(nd, sk, *fj, int(el(asmId).features().size()), false);
                if (!r) return r.error();
                nd = std::move(*r);
            }
            Json targets = Json::array({one("plateA"), one("plateB")});
            if (auto s = feature(asmId, {{"type", "moldCooling"}, {"sketch", sk}, {"d", std::to_string(cd) + " mm"}, {"targets", targets}, {"ends", "plug"}},
                                 "Охлаждение");
                !s)
                return s.error();
        }
    }
    const double open = options.value("open", (partBox.max().z() - partBox.min().z()) + (sprue ? (*sprue)("L") : 0.0) + 10);
    auto setVar = [&](const std::string& name, double v, const char* unit = "mm") { setMoldVariable(nd, name, v, unit); };
    setVar("open", 0);
    setVar("eject", 0);
    setVar("openStroke", open);
    setVar("ejectStroke", eject);
    setVar("alpha", options.value("alpha", 18.0), "deg");
    out.open = open, out.eject = eject;
    out.roles = paths;
    out.features = features;
    out.warnings = warnings;
    out.movingInstance = movInst, out.ejectorInstance = ejInst;
    nd.activeElement() = asmId;
    if (auto s = self().commit(std::move(nd), "undo.assembleMold", {}, asmId); !s) return s.error();
    return out;
}

namespace {

Result<Json> moldReport(Session& s, const doc::Document& d, const MoldContext& c) {
    doc::Document pd = d;
    pd.activeElement() = c.part;
    auto pr = ThemeHost(s).elementResult(pd);
    if (!pr) return pr.error();
    if (!*pr || !(*pr)->final || !(*pr)->final->molds.count(c.feature)) return Error("API_STATE_UNAVAILABLE");
    return (*pr)->final->molds.at(c.feature);
}

doc::Document moldAt(const doc::Document& d, const MoldContext& c, const Vec3& z, double open, double eject) {
    doc::Document nd = d;
    const double open0 = moldVariable(d, "open").value_or(0), eject0 = moldVariable(d, "eject").value_or(0);
    const double tanA = std::tan(moldVariable(d, "alpha").value_or(18) * PI / 180);
    doc::Element& a = nd.active();
    std::string movEl;
    for (auto& in : a.instances())
        if (in.id() == c.moving) {
            in.position() = shifted(in.position(), -(open - open0) * z);
            movEl = in.refElement();
        }
    if (const int mi = nd.elementIndex(movEl); mi >= 0)
        for (auto& in : nd.elements()[size_t(mi)].instances()) {
            if (in.id() == c.ejector) in.position() = shifted(in.position(), (eject - eject0) * z);
            for (const auto& [path, r] : c.slides)
                if (path == c.moving + "/" + in.id()) in.position() = shifted(in.position(), (open - open0) * tanA * r);
        }
    setMoldVariable(nd, "open", open, "mm");
    setMoldVariable(nd, "eject", eject, "mm");
    return nd;
}

}

Status AssemblyApi::setMoldPosition(double open, double eject) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s;
    if (!std::isfinite(open) || open < 0) return badArg("open");
    if (!std::isfinite(eject) || eject < 0) return badArg("eject");
    const doc::Document& D = self().doc();
    const auto c = moldContext(D, D.active());
    if (!c) return Error("API_MOLD_NOT_MOLD").with("id", D.active().id());
    auto rep = moldReport(self().session, D, *c);
    if (!rep) return rep.error();
    return self().commit(moldAt(D, *c, vec((*rep)["frame"]["z"]), open, eject), "undo.setMoldPosition", {}, D.active().id());
}

Result<MoldCheck> AssemblyApi::checkMold() const {
    if (auto s = self().requireAssembly(); !s) return s.error();
    const doc::Document& D = self().doc();
    const auto c = moldContext(D, D.active());
    if (!c) return Error("API_MOLD_NOT_MOLD").with("id", D.active().id());
    auto rep = moldReport(self().session, D, *c);
    if (!rep) return rep.error();
    const Vec3 z = vec((*rep)["frame"]["z"]);
    const kernel::Kernel& k = self().k_;
    MoldCheck out;
    out.open = moldVariable(D, "openStroke").value_or(0);
    out.eject = moldVariable(D, "ejectStroke").value_or(0);
    const double tanA = std::tan(moldVariable(D, "alpha").value_or(18) * PI / 180);
    auto closed = ThemeHost(self().session).elementResult(moldAt(D, *c, z, 0, 0));
    if (!closed) return closed.error();
    if (!*closed || !(*closed)->assembly) return Error("API_STATE_UNAVAILABLE");
    const regen::AssemblyState& a = *(*closed)->assembly;
    struct Leaf {
        std::string path, group;
        Vec3 slide = Vec3::Zero();
        std::vector<kernel::Shape> shapes;
        BBox3 box;
    };
    std::vector<Leaf> leaves;
    std::string partPath;
    for (const auto& e : a.instances) {
        if (!e.state || e.hidden || e.suppressed || e.error || e.kind != "part") continue;
        Leaf l;
        l.path = e.path;
        l.group = e.path.rfind(c->moving + "/" + c->ejector + "/", 0) == 0 ? "ejector" : e.path.rfind(c->moving + "/", 0) == 0 ? "moving" : "fixed";
        for (const auto& [sp, r] : c->slides)
            if (e.path == sp) l.group = "slider", l.slide = r;
        l.box.setEmpty();
        for (const auto& b : e.state->bodies)
            if (auto w = kernel::build(k).transform(b.shape, regen::toKernel(e.world))) {
                l.shapes.push_back(w->shape);
                l.box.extend(kernel::measure(k).bbox(w->shape));
            }
        if (!e.element.empty())
            if (const int ei = D.elementIndex(e.element); ei >= 0 && !D.elements()[size_t(ei)].features().empty())
                if (const auto& f = D.elements()[size_t(ei)].features().front(); f->type() == doc::FeatureType::Derive && f->pattern() &&
                                                                             f->pattern()->def().value("body", std::string()) == (*rep)["part"].get<std::string>())
                    partPath = e.path;
        leaves.push_back(std::move(l));
    }
    struct Pos {
        const char* name;
        double open, eject;
    };
    for (const Pos& p : {Pos{"closed", 0, 0}, Pos{"open", out.open, 0}, Pos{"ejected", out.open, out.eject}}) {
        auto shift = [&](const Leaf& l) {
            if (l.group == "moving") return Vec3(-p.open * z);
            if (l.group == "ejector") return Vec3(-p.open * z + p.eject * z);
            if (l.group == "slider") return Vec3(-p.open * z + p.open * tanA * l.slide);
            return Vec3(Vec3::Zero());
        };
        std::vector<std::vector<kernel::Shape>> moved(leaves.size());
        std::vector<BBox3> boxes(leaves.size());
        for (size_t i = 0; i < leaves.size(); ++i) {
            const Vec3 t = shift(leaves[i]);
            kernel::Motion m;
            m.t = t;
            boxes[i] = BBox3(leaves[i].box.min() + t, leaves[i].box.max() + t);
            for (const auto& sh : leaves[i].shapes)
                if (t.norm() == 0) moved[i].push_back(sh);
                else if (auto w = kernel::build(k).transform(sh, m)) moved[i].push_back(w->shape);
        }
        for (size_t i = 0; i < leaves.size(); ++i)
            for (size_t j = i + 1; j < leaves.size(); ++j) {
                if (leaves[i].group == leaves[j].group && std::string(p.name) != "closed") continue;
                const BBox3 bi(boxes[i].min() - Vec3::Constant(1e-6), boxes[i].max() + Vec3::Constant(1e-6));
                if (!bi.intersects(boxes[j])) continue;
                double v = 0;
                BBox3 where;
                where.setEmpty();
                for (const auto& s1 : moved[i])
                    for (const auto& s2 : moved[j])
                        if (auto r = kernel::booleans(k).boolean(kernel::BoolKind::Intersect, s1, s2)) {
                            const double dv = kernel::mass(k).volume(r->shape);
                            if (dv > MOLD_INTERFERENCE_MIN_VOLUME) {
                                v += dv;
                                where.extend(kernel::measure(k).bbox(r->shape));
                            }
                        }
                if (v > MOLD_INTERFERENCE_MIN_VOLUME)
                    out.violations.push_back({p.name, "interference", {leaves[i].path, leaves[j].path}, Point3(0.5 * (where.min() + where.max())), v, 0});
            }
    }
    const double zp = (*rep)["parting"].get<double>();
    if (!partPath.empty())
        for (const auto& l : leaves)
            if (l.path == partPath) {
                double zlo = 1e300, zhi = -1e300;
                for (int i = 0; i < 8; ++i) {
                    const Point3 q((i & 1) ? l.box.max().x() : l.box.min().x(), (i & 2) ? l.box.max().y() : l.box.min().y(), (i & 4) ? l.box.max().z() : l.box.min().z());
                    zlo = std::min(zlo, q.dot(z)), zhi = std::max(zhi, q.dot(z));
                }
                const double need = std::max(zp - zlo, 0.0) + MOLD_EJECT_MARGIN;
                if (out.eject < need - 1e-9) out.violations.push_back({"ejected", "eject", {partPath}, Point3(0.5 * (l.box.min() + l.box.max())), out.eject, need});
                const double needOpen = zhi - zlo;
                if (out.open < needOpen - 1e-9) out.violations.push_back({"open", "open", {partPath}, Point3(0.5 * (l.box.min() + l.box.max())), out.open, needOpen});
            }
    {
        doc::Document pd = D;
        pd.activeElement() = c->part;
        if (auto pr = ThemeHost(self().session).elementResult(pd); pr && *pr && (*pr)->final)
            for (const auto& [fid, r] : (*pr)->final->molds)
                if (r.value("kind", std::string()) == "moldSide" && r.value("type", std::string()) == "slider") {
                    const double stroke = r["stroke"].get<double>();
                    if (out.open * tanA < stroke - 1e-9) out.violations.push_back({"open", "slider", {fid}, Point3::Zero(), out.open * tanA, stroke});
                }
    }
    std::vector<mold::Obstacle> obstacles;
    std::vector<std::string> obstaclePaths;
    for (const auto& l : leaves) {
        for (const auto& e : a.instances)
            if (e.path == l.path && (e.name.rfind("Толкатель", 0) == 0 || e.name.rfind("Колонка", 0) == 0 || e.name.rfind("Винт", 0) == 0)) {
                double lo = 1e300, hi = -1e300;
                for (int i = 0; i < 8; ++i) {
                    const Point3 q((i & 1) ? l.box.max().x() : l.box.min().x(), (i & 2) ? l.box.max().y() : l.box.min().y(), (i & 4) ? l.box.max().z() : l.box.min().z());
                    lo = std::min(lo, q.dot(z)), hi = std::max(hi, q.dot(z));
                }
                const Point3 mid = 0.5 * (l.box.min() + l.box.max());
                const Vec3 ext = l.box.max() - l.box.min();
                const Vec3 across = ext - ext.dot(z) * z;
                obstacles.push_back({Point3(mid - mid.dot(z) * z + lo * z), Point3(mid - mid.dot(z) * z + hi * z), 0.5 * across.cwiseAbs().maxCoeff()});
                obstaclePaths.push_back(l.path);
            }
    }
    kernel::Shape partShape;
    for (const auto& l : leaves)
        if (l.path == partPath && !l.shapes.empty()) partShape = l.shapes.front();
    if ((*closed)->final)
        for (const auto& [fid, r] : (*closed)->final->molds) {
            if (r.value("kind", std::string()) != "moldCooling") continue;
            std::vector<mold::CoolingChannel> ch;
            for (const auto& x : r["channels"]) ch.push_back({Point3(vec(x["a"])), Point3(vec(x["b"]))});
            for (const auto& v : mold::coolingViolations(k, ch, r["d"].get<double>(), partShape, obstacles)) {
                std::vector<std::string> parts = {fid};
                if (v.kind == mold::CoolingCheck::Kind::Cavity) parts.push_back(partPath);
                else if (v.other >= 0 && size_t(v.other) < obstaclePaths.size()) parts.push_back(obstaclePaths[size_t(v.other)]);
                out.violations.push_back({"closed", "cooling", parts, v.at, v.distance, v.required});
            }
        }
    return out;
}

}
