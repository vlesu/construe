// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/primitive_builders.h"
#include "drawing_cut/frame_cut_list.h"
#include "drawing_annotate/sheet_parts.h"
#include "drawing_annotate/specification.h"
#include "drawing_views/render.h"
#include "drawing_annotate/sheet_marks.h"
#include "drawing_views/standard.h"
#include "drawing_annotate/designation.h"
#include "drawing_annotate/title_block.h"
#include "kernel/kernel_mass.h"
#include "base_geom/constants.h"
#include "doc/traverse.h"
#include "pmi/pmi.h"
#include "regen/sheet_part.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/connections.h"
#include "sheet/model.h"
#include "sheet/features.h"
#include "sheet/bodies.h"
#include "sheet/layouts.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

namespace construe::drawing {

SheetTableGrid contract::sheetTableGrid(const doc::Sheet& sheet, const doc::SheetTable& t) {
    Point2 p(t.position()[0], t.position()[1]);
    if (!t.view().empty())
        for (const auto& v : sheet.views())
            if (v.id() == t.view()) p += Point2(v.position()[0], v.position()[1]);
    SheetTableGrid g;
    g.xs.push_back(p.x());
    for (double w : t.columns()) g.xs.push_back(g.xs.back() + w);
    g.ys.push_back(p.y());
    for (double h : t.rows()) g.ys.push_back(g.ys.back() - h);
    return g;
}

std::vector<SheetTableArea> contract::sheetTableAreas(const doc::SheetTable& t) {
    const int nr = int(t.rows().size()), nc = int(t.columns().size());
    std::vector<int> owner(size_t(nr * nc), -1);
    for (size_t i = 0; i < t.cells().size(); ++i) {
        const auto& c = t.cells()[i];
        for (int r = c.row; r < std::min(nr, c.row + std::max(1, c.rowSpan)); ++r)
            for (int k = c.col; k < std::min(nc, c.col + std::max(1, c.colSpan)); ++k)
                if (r >= 0 && k >= 0) owner[size_t(r * nc + k)] = int(i);
    }
    std::vector<SheetTableArea> out;
    for (int r = 0; r < nr; ++r)
        for (int k = 0; k < nc; ++k) {
            const int o = owner[size_t(r * nc + k)];
            if (o < 0) out.push_back({r, k, 1, 1, -1});
            else if (t.cells()[size_t(o)].row == r && t.cells()[size_t(o)].col == k)
                out.push_back({r, k, std::max(1, t.cells()[size_t(o)].rowSpan), std::max(1, t.cells()[size_t(o)].colSpan), o});
        }
    return out;
}

std::optional<SheetTableArea> contract::sheetTableCellAt(const SheetTableGrid& g, const doc::SheetTable& t, const Point2& at) {
    if (g.xs.size() < 2 || g.ys.size() < 2) return std::nullopt;
    if (at.x() < g.xs.front() || at.x() > g.xs.back() || at.y() > g.ys.front() || at.y() < g.ys.back()) return std::nullopt;
    int col = 0, row = 0;
    while (col + 2 < int(g.xs.size()) && at.x() > g.xs[size_t(col) + 1]) ++col;
    while (row + 2 < int(g.ys.size()) && at.y() < g.ys[size_t(row) + 1]) ++row;
    for (const auto& a : sheetTableAreas(t))
        if (row >= a.row && row < a.row + a.rowSpan && col >= a.col && col < a.col + a.colSpan) return a;
    return std::nullopt;
}

namespace {

size_t codePointCount(const std::string& s) {
    size_t n = 0;
    for (unsigned char ch : s) n += (ch & 0xC0) != 0x80;
    return n;
}

void normalize(doc::SheetTable& t) {
    std::erase_if(t.cells(), [](const doc::SheetTableCell& c) { return c.text.empty() && c.rowSpan <= 1 && c.colSpan <= 1; });
    std::sort(t.cells().begin(), t.cells().end(), [](const auto& a, const auto& b) { return std::tie(a.row, a.col) < std::tie(b.row, b.col); });
}

doc::SheetTableCell& cellAt(doc::SheetTable& t, int row, int col) {
    for (auto& c : t.cells())
        if (c.row == row && c.col == col) return c;
    doc::SheetTableCell added;
    added.row = row, added.col = col;
    t.cells().push_back(added);
    return t.cells().back();
}

}

Result<doc::SheetTable> contract::editTable(const doc::SheetTable& in, const Json& op) {
    const std::string kind = op.is_object() && op.contains("op") && op["op"].is_string() ? op["op"].get<std::string>() : std::string();
    const Error bad = Error("DRAWING_TABLE_EDIT").with("op", kind);
    if (!in.holes().empty()) return Error("DRAWING_HOLE_TABLE_EDIT").with("id", in.id());
    doc::SheetTable t = in;
    const int nr = int(t.rows().size()), nc = int(t.columns().size());
    auto num = [&](const char* k, int& v) {
        if (!op.contains(k) || !op[k].is_number_integer()) return false;
        v = op[k].get<int>();
        return true;
    };
    auto areaOf = [&](int r, int c) -> std::optional<SheetTableArea> {
        for (const auto& a : sheetTableAreas(t))
            if (r >= a.row && r < a.row + a.rowSpan && c >= a.col && c < a.col + a.colSpan) return a;
        return std::nullopt;
    };
    int row = 0, col = 0;
    if (kind == "cell" || kind == "split") {
        if (!num("row", row) || !num("col", col) || row < 0 || row >= nr || col < 0 || col >= nc) return bad;
        const auto a = areaOf(row, col);
        if (!a) return bad;
        doc::SheetTableCell& c = cellAt(t, a->row, a->col);
        if (kind == "split") {
            c.rowSpan = c.colSpan = 1;
        } else {
            if (op.contains("text")) {
                c.text = op["text"].is_string() ? op["text"].get<std::string>() : std::string();
                if (!op.contains("styles")) c.styles.clear();
            }
            if (op.contains("styles")) c.styles = op["styles"].is_array() ? doc::styleSpansFromJson(op["styles"]) : std::vector<font::StyleSpan>{};
            if (op.contains("align")) {
                const std::string al = op["align"].is_string() ? op["align"].get<std::string>() : std::string();
                if (!al.empty() && al != "left" && al != "center" && al != "right") return bad;
                c.align = al == "left" ? std::string() : al;
            }
        }
    } else if (kind == "merge") {
        int rs = 0, cs = 0;
        if (!num("row", row) || !num("col", col) || !num("rowSpan", rs) || !num("colSpan", cs)) return bad;
        if (row < 0 || col < 0 || rs < 1 || cs < 1 || rs * cs < 2 || row + rs > nr || col + cs > nc) return bad;
        std::vector<SheetTableArea> inside;
        for (const auto& a : sheetTableAreas(t)) {
            const bool meets = a.row < row + rs && a.row + a.rowSpan > row && a.col < col + cs && a.col + a.colSpan > col;
            if (!meets) continue;
            if (a.row < row || a.col < col || a.row + a.rowSpan > row + rs || a.col + a.colSpan > col + cs) return bad;
            inside.push_back(a);
        }
        doc::SheetTableCell m;
        m.row = row, m.col = col, m.rowSpan = rs, m.colSpan = cs;
        bool alignSet = false;
        for (const auto& a : inside) {
            if (a.cell < 0) continue;
            const auto& c = t.cells()[size_t(a.cell)];
            if (a.row == row && a.col == col && !alignSet) m.align = c.align;
            if (c.text.empty()) continue;
            if (!alignSet) m.align = c.align, alignSet = true;
            if (!m.text.empty()) m.text += "\n";
            const int off = int(codePointCount(m.text));
            for (auto sp : c.styles) {
                sp.from += off;
                sp.to += off;
                m.styles.push_back(sp);
            }
            m.text += c.text;
        }
        std::erase_if(t.cells(), [&](const doc::SheetTableCell& c) {
            return c.row >= row && c.row < row + rs && c.col >= col && c.col < col + cs;
        });
        t.cells().push_back(std::move(m));
    } else if (kind == "paste") {
        if (!num("row", row) || !num("col", col) || row < 0 || row >= nr || col < 0 || col >= nc) return bad;
        if (!op.contains("text") || !op["text"].is_string()) return bad;
        std::vector<std::vector<std::string>> grid(1, std::vector<std::string>(1));
        for (char ch : op["text"].get<std::string>()) {
            if (ch == '\r') continue;
            if (ch == '\n') grid.emplace_back(1);
            else if (ch == '\t') grid.back().emplace_back();
            else grid.back().back().push_back(ch);
        }
        if (grid.size() > 1 && grid.back().size() == 1 && grid.back()[0].empty()) grid.pop_back();
        size_t width = 0;
        for (const auto& l : grid) width = std::max(width, l.size());
        if (grid.size() == 1 && width == 1 && grid[0][0].empty()) return t;
        while (int(t.rows().size()) < row + int(grid.size())) t.rows().push_back(t.rows().back());
        while (int(t.columns().size()) < col + int(width)) t.columns().push_back(t.columns().back());
        for (size_t i = 0; i < grid.size(); ++i)
            for (size_t j = 0; j < grid[i].size(); ++j) {
                const int r = row + int(i), c = col + int(j);
                const auto a = areaOf(r, c);
                if (!a || a->row != r || a->col != c) continue;
                doc::SheetTableCell& cell = cellAt(t, r, c);
                cell.text = grid[i][j];
                cell.styles.clear();
            }
    } else if (kind == "insertRow" || kind == "insertColumn" || kind == "deleteRow" || kind == "deleteColumn") {
        int index = 0;
        const bool rows = kind == "insertRow" || kind == "deleteRow", ins = kind.rfind("insert", 0) == 0;
        auto& sizes = rows ? t.rows() : t.columns();
        const int n = int(sizes.size());
        if (!num("index", index) || index < 0 || index > (ins ? n : n - 1) || (!ins && n <= 1)) return bad;
        if (ins) {
            sizes.insert(sizes.begin() + index, sizes[size_t(std::min(index, n - 1))]);
            for (auto& c : t.cells()) {
                int& at = rows ? c.row : c.col;
                int& span = rows ? c.rowSpan : c.colSpan;
                if (at >= index) ++at;
                else if (at + span > index) ++span;
            }
        } else {
            sizes.erase(sizes.begin() + index);
            std::vector<doc::SheetTableCell> kept;
            for (auto c : t.cells()) {
                int& at = rows ? c.row : c.col;
                int& span = rows ? c.rowSpan : c.colSpan;
                if (at > index) --at;
                else if (at + span > index) {
                    if (span == 1) continue;
                    --span;
                }
                kept.push_back(std::move(c));
            }
            t.cells() = std::move(kept);
        }
    } else {
        return bad;
    }
    normalize(t);
    return t;
}

namespace {

struct TableBends {
    std::shared_ptr<const sheet::FlatPattern> pattern;
    std::shared_ptr<const sheet::Model> model;
    bool notFlat = false;
};

TableBends tableBends(const doc::Sheet& sheet, const doc::SheetTable& t, const ModelProvider* models) {
    TableBends out;
    if (!models) return out;
    const auto tri = viewTriad(sheet, t.bends());
    if (!tri || !tri->base) return out;
    const doc::DrawingView& base = *tri->base;
    if (!base.flat()) {
        out.notFlat = true;
        return out;
    }
    auto st = models->model(base.refFile(), regen::viewModelKeyElement(base));
    if (!st || !*st) return out;
    if (!regen::hasFlatPattern(**st)) {
        out.notFlat = true;
        return out;
    }
    auto fp = regen::flatPatternOf(models->kernel(), *st);
    if (!fp) return out;
    out.pattern = *fp;
    out.model = (*st)->sheet->model;
    return out;
}

std::vector<size_t> mainBends(const TableBends& b) {
    std::vector<size_t> out;
    if (!b.pattern) return out;
    const auto groups = b.model ? sheet::bendLineGroups(*b.model) : std::vector<sheet::BendLineGroup>();
    for (size_t i = 0; i < b.pattern->bends.size(); ++i)
        if (groups.size() != b.pattern->bends.size() || groups[i].main) out.push_back(i);
    return out;
}

std::string bendNumber(double v) { return pmi::formatNumber(v, BEND_TABLE_DECIMALS); }

doc::SheetTable filledBendTable(const doc::Element& drawing, const doc::SheetTable& t, const TableBends& b) {
    const bool iso = drawingStandard(drawing) == font::DrawingStandard::Iso;
    doc::SheetTable out = t;
    const double head = t.rows().empty() ? SHEET_TABLE_DEFAULT_ROW_MM : t.rows()[0];
    const double row = t.rows().size() > 1 ? t.rows()[1] : head;
    const std::vector<size_t> mains = mainBends(b);
    const size_t n = mains.size();
    out.rows().assign(1, head);
    out.rows().insert(out.rows().end(), n, row);
    out.cells().clear();
    const int nc = int(out.columns().size());
    auto put = [&](int r, int c, std::string text) {
        if (c < nc) out.cells().push_back({r, c, 1, 1, std::move(text), {}, "center"});
    };
    const std::array<const char*, 5> header = iso ? std::array<const char*, 5>{"Bend", "Direction", "Angle", "Radius", "Bend length"}
                                                  : std::array<const char*, 5>{"Гиб", "Направление", "Угол", "Радиус", "Длина развёртки"};
    for (int c = 0; c < 5; ++c) put(0, c, header[size_t(c)]);
    const auto groups = b.model ? sheet::bendLineGroups(*b.model) : std::vector<sheet::BendLineGroup>();
    for (size_t i = 0; i < n; ++i) {
        const sheet::BendLine& bl = b.pattern->bends[mains[i]];
        double ba = 0;
        if (mains[i] < groups.size() && groups[mains[i]].zone >= 0) ba = b.model->pieces[size_t(groups[mains[i]].zone)].ba;
        const int r = int(i) + 1;
        put(r, 0, (iso ? "B" : "Г") + std::to_string(r));
        put(r, 1, iso ? (bl.up ? "Up" : "Down") : (bl.up ? "вверх" : "вниз"));
        put(r, 2, bendNumber(bl.angle * 180 / PI) + "°");
        put(r, 3, bendNumber(bl.radius));
        put(r, 4, bendNumber(ba));
    }
    return out;
}

void appendBendMarks(const doc::Sheet& sheet, const doc::SheetTable& t, const TableBends& b, const doc::Element& drawing,
                     SheetGraphics& out) {
    if (!b.pattern || !b.model || b.pattern->bends.empty()) return;
    const ViewPlacement* vp = findPlacement(out, t.bends());
    const auto tri = viewTriad(sheet, t.bends());
    if (!vp || !tri) return;
    const Transform3& root = b.model->root;
    const Vec3 N = root.linear() * Vec3::UnitZ();
    if (1 - std::abs(tri->n.dot(N)) > BEND_VIEW_PARALLEL_TOL) return;
    const bool iso = drawingStandard(drawing) == font::DrawingStandard::Iso;
    const double T = b.model->params.thickness, h = t.height();
    const std::string role = "table:" + t.id() + ":bend";
    auto toSheet = [&](const Point2& q) {
        const Point3 P = root * Vec3(q.x(), q.y(), T);
        return vp->toSheet(Point2(P.dot(tri->r), P.dot(tri->u)));
    };
    for (const auto& bl : b.pattern->bends) out.primitives.push_back(makeLine(toSheet(bl.a), toSheet(bl.b), LineType::DashDotDot, Weight::Thin, role));
    const std::vector<size_t> mains = mainBends(b);
    for (size_t i = 0; i < mains.size(); ++i) {
        const auto& bl = b.pattern->bends[mains[i]];
        const Point2 A = toSheet(bl.a), B = toSheet(bl.b);
        Point2 nrm(0, 1);
        if ((B - A).norm() > 1e-9) {
            const Point2 d = (B - A).normalized();
            nrm = Point2(-d.y(), d.x());
            if (nrm.y() < -1e-9 || (std::abs(nrm.y()) <= 1e-9 && nrm.x() > 0)) nrm = -nrm;
        }
        const Point2 at = (A + B) / 2 + (BEND_LABEL_GAP_MM + h / 2) * nrm;
        out.primitives.push_back(makeText(at, (iso ? "B" : "Г") + std::to_string(i + 1), h, "center middle", role));
    }
}

std::vector<std::vector<std::string>> cutTableTextsImpl(const doc::Document* d, const doc::Element& drawing, const doc::SheetTable& t,
                                                        const ModelProvider* models, bool* missing) {
    const bool iso = drawingStandard(drawing) == font::DrawingStandard::Iso;
    std::vector<std::vector<std::string>> out;
    out.push_back(iso ? std::vector<std::string>{"Item", "Name", "Length", "Cut angles", "Qty", "Unit mass, kg", "Mass, kg"}
                      : std::vector<std::string>{"Поз.", "Наименование", "Длина", "Углы реза", "Кол.", "Масса 1 шт., кг", "Масса, кг"});
    if (!d || !models) return out;
    const int ai = d->elementIndex(t.cutList());
    if (ai < 0 || !d->elements()[size_t(ai)].isAssembly()) {
        if (missing) *missing = true;
        return out;
    }
    auto st = models->model("", t.cutList());
    if (!st || !*st) return out;
    const CutList list = assemblyCutList(*d, t.cutList(), st->get(), models->kernel());
    const SpecContent spec = assemblySpecContent(*d, t.cutList(), *models);
    auto num = [](double v, int dec) { return pmi::formatNumber(v, dec); };
    auto angle = [&](const CutAngles& a) { return a.bevel != 0 ? num(a.plan, CUT_TABLE_DECIMALS) + "/" + num(a.bevel, CUT_TABLE_DECIMALS) : num(a.plan, CUT_TABLE_DECIMALS); };
    for (const auto& r : list.rows) {
        std::string pos = std::to_string(r.position);
        if (!r.members.empty())
            for (const auto& it : spec.items)
                if (it.key == "frame:" + r.members.front() && !it.position.empty()) pos = it.position;
        std::vector<std::string> row{pos, cutRowName(r), "", "", std::to_string(r.quantity), "", ""};
        if (!r.piece.plate) {
            row[2] = num(r.piece.length, CUT_TABLE_DECIMALS);
            row[3] = angle(r.piece.angles[0]) + "; " + angle(r.piece.angles[1]);
        }
        if (r.massOne) row[5] = num(*r.massOne, CUT_TABLE_MASS_DECIMALS);
        if (r.massAll) row[6] = num(*r.massAll, CUT_TABLE_MASS_DECIMALS);
        out.push_back(std::move(row));
    }
    return out;
}

std::vector<std::vector<std::string>> weldTableTextsImpl(const doc::Document* d, const doc::Element& drawing, const doc::SheetTable& t,
                                                         const ModelProvider* models, bool* missing) {
    const bool gost = drawingKind(drawing) == DrawingKind::Gost;
    std::vector<std::vector<std::string>> out;
    out.push_back(gost ? std::vector<std::string>{"№", "Шов", "Обозначение", "Длина, мм", "Масса, кг"}
                       : std::vector<std::string>{"No.", "Weld", "Designation", "Length, mm", "Mass, kg"});
    if (!d || !models) return out;
    const int ai = d->elementIndex(t.weldList());
    if (ai < 0 || !d->elements()[size_t(ai)].isAssembly()) {
        if (missing) *missing = true;
        return out;
    }
    auto st = models->model("", t.weldList());
    if (!st || !*st) return out;
    const auto rows = weldListRows(*d, "", t.weldList(), *models);
    double length = 0, mass = 0;
    bool known = true;
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        out.push_back({std::to_string(i + 1), r.name, r.label, pmi::formatNumber(r.length, WELD_TABLE_DECIMALS),
                       r.mass ? pmi::formatNumber(*r.mass, WELD_TABLE_MASS_DECIMALS) : std::string()});
        length += r.length;
        if (r.mass) mass += *r.mass;
        else known = false;
    }
    out.push_back({"", gost ? "Итого" : "Total", "", pmi::formatNumber(length, WELD_TABLE_DECIMALS),
                   known && !rows.empty() ? pmi::formatNumber(mass, WELD_TABLE_MASS_DECIMALS) : std::string()});
    return out;
}

doc::SheetTable filledCutTable(const doc::SheetTable& t, const std::vector<std::vector<std::string>>& texts, size_t leftColumn = 1) {
    doc::SheetTable out = t;
    const double head = t.rows().empty() ? SHEET_TABLE_DEFAULT_ROW_MM : t.rows()[0];
    const double row = t.rows().size() > 1 ? t.rows()[1] : head;
    out.rows().assign(1, head);
    out.rows().insert(out.rows().end(), texts.size() - 1, row);
    out.cells().clear();
    const int nc = int(out.columns().size());
    for (size_t r = 0; r < texts.size(); ++r)
        for (size_t c = 0; c < texts[r].size(); ++c)
            if (int(c) < nc && !texts[r][c].empty())
                out.cells().push_back({int(r), int(c), 1, 1, texts[r][c], {}, c == leftColumn && r > 0 ? std::string() : std::string("center")});
    return out;
}

void appendHoleLabels(const doc::SheetTable& t, const HoleTableData& h, SheetGraphics& out) {
    const ViewPlacement* vp = findPlacement(out, t.holes());
    if (!vp) return;
    const std::string role = "table:" + t.id() + ":hole";
    for (const auto& r : h.rows) {
        const double off = vp->scale * r.diameter / 2 * std::sqrt(0.5) + HOLE_LABEL_GAP_MM;
        out.primitives.push_back(makeText(vp->toSheet(r.at) + Point2(off, off), r.label, t.height(), "left bottom", role));
    }
}

void appendTablesImpl(const doc::Document* d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider* models, SheetGraphics& out) {
    const SheetField field = sheetField(drawing, sheet, 0);
    const bool sized = out.width > 0 && out.height > 0;
    std::optional<std::map<std::string, std::string>> fields;
    bool fieldsDone = false;
    std::optional<CalendarDate> date;
    for (const auto& stored : sheet.tables()) {
        doc::SheetTable built;
        if (!stored.holes().empty()) {
            const HoleTableData h = models ? holeTableData(sheet, stored, *models, &out) : HoleTableData{};
            if (h.originLost) out.warnings.push_back({stored.id(), Error("DRAWING_HOLE_TABLE_ORIGIN").with("id", stored.id())});
            appendHoleLabels(stored, h, out);
            built = filledCutTable(stored, holeTableTexts(drawing, h), size_t(-1));
        } else if (!stored.bends().empty()) {
            const TableBends b = tableBends(sheet, stored, models);
            if (b.notFlat) out.warnings.push_back({stored.id(), Error("DRAWING_BEND_TABLE_NOT_FLAT").with("id", stored.id())});
            appendBendMarks(sheet, stored, b, drawing, out);
            built = filledBendTable(drawing, stored, b);
        } else if (!stored.weldList().empty()) {
            bool missing = false;
            built = filledCutTable(stored, weldTableTextsImpl(d, drawing, stored, models, &missing), 2);
            if (missing) out.warnings.push_back({stored.id(), Error("DRAWING_WELD_TABLE_ASSEMBLY").with("id", stored.id())});
        } else if (!stored.cutList().empty()) {
            bool missing = false;
            built = filledCutTable(stored, cutTableTextsImpl(d, drawing, stored, models, &missing));
            if (missing) out.warnings.push_back({stored.id(), Error("DRAWING_CUT_TABLE_ASSEMBLY").with("id", stored.id())});
        }
        const doc::SheetTable& t = stored.computed() ? built : stored;
        const SheetTableGrid g = sheetTableGrid(sheet, t);
        if (g.xs.size() < 2 || g.ys.size() < 2) continue;
        const std::string role = "table:" + t.id();
        const int nr = int(t.rows().size()), nc = int(t.columns().size());
        auto line = [&](Point2 a, Point2 b, bool thick) {
            Primitive p;
            p.kind = PrimitiveKind::Line;
            p.points = {a, b};
            p.weight = thick ? Weight::Thick : Weight::Thin;
            p.role = role;
            out.primitives.push_back(std::move(p));
        };
        const double x0 = g.xs.front(), x1 = g.xs.back(), y0 = g.ys.front(), y1 = g.ys.back();
        const bool border = !t.thinBorder(), grid = t.mainGrid();
        line({x0, y0}, {x1, y0}, border);
        line({x1, y0}, {x1, y1}, border);
        line({x1, y1}, {x0, y1}, border);
        line({x0, y1}, {x0, y0}, border);
        const auto areas = sheetTableAreas(t);
        std::vector<int> area(size_t(nr * nc), -1);
        for (size_t i = 0; i < areas.size(); ++i)
            for (int r = areas[i].row; r < areas[i].row + areas[i].rowSpan; ++r)
                for (int k = areas[i].col; k < areas[i].col + areas[i].colSpan; ++k) area[size_t(r * nc + k)] = int(i);
        for (int k = 1; k < nc; ++k)
            for (int r = 0; r < nr;) {
                if (area[size_t(r * nc + k - 1)] == area[size_t(r * nc + k)]) {
                    ++r;
                    continue;
                }
                int e = r;
                while (e < nr && area[size_t(e * nc + k - 1)] != area[size_t(e * nc + k)]) ++e;
                line({g.xs[size_t(k)], g.ys[size_t(r)]}, {g.xs[size_t(k)], g.ys[size_t(e)]}, grid);
                r = e;
            }
        for (int r = 1; r < nr; ++r)
            for (int k = 0; k < nc;) {
                if (area[size_t((r - 1) * nc + k)] == area[size_t(r * nc + k)]) {
                    ++k;
                    continue;
                }
                int e = k;
                while (e < nc && area[size_t((r - 1) * nc + e)] != area[size_t(r * nc + e)]) ++e;
                line({g.xs[size_t(k)], g.ys[size_t(r)]}, {g.xs[size_t(e)], g.ys[size_t(r)]}, grid);
                k = e;
            }
        const double h = t.height(), s = SHEET_TEXT_LINE_STEP * h;
        for (const auto& c : t.cells()) {
            if (c.text.empty()) continue;
            CellText shown{c.text, c.styles};
            if (!stored.computed() && c.text.find('{') != std::string::npos) {
                if (!fieldsDone && d && models) fields = titleBlockValues(*d, drawing, sheet, *models);
                fieldsDone = true;
                if (!date) date = today();
                shown = expandCellTemplates(c.text, c.styles, fields ? &*fields : nullptr, *date);
                if (shown.text.empty()) continue;
            }
            const double left = g.xs[size_t(c.col)], right = g.xs[size_t(std::min(nc, c.col + std::max(1, c.colSpan)))];
            const double top = g.ys[size_t(c.row)], bottom = g.ys[size_t(std::min(nr, c.row + std::max(1, c.rowSpan)))];
            doc::SheetText st;
            st.text() = shown.text;
            st.styles() = shown.styles;
            st.height() = h;
            st.font() = t.font();
            st.boxWidth() = std::max(right - left - 2 * TABLE_CELL_PAD_MM, h);
            const auto lines = sheetTextLayoutLines(st);
            const std::string font = sheetTextFont(st);
            const double n = double(lines.size()), H = top - bottom;
            for (size_t i = 0; i < lines.size(); ++i) {
                Primitive p;
                p.kind = PrimitiveKind::Text;
                double x = left + TABLE_CELL_PAD_MM;
                if (c.align == "center" || c.align == "right")
                    if (const auto w = textWidth(lines[i].text, h, font, lines[i].styles))
                        x += std::max(0.0, st.boxWidth() - *w) * (c.align == "center" ? 0.5 : 1.0);
                p.position = Point2(x, top - (H - n * s) / 2 - double(i) * s - (s + h) / 2);
                p.height = h;
                p.text = lines[i].text;
                p.styles = lines[i].styles;
                p.font = font;
                p.align = "left bottom";
                p.role = role;
                out.primitives.push_back(std::move(p));
            }
        }
        const Rect2& f = field.frame;
        constexpr double eps = 1e-6;
        if (sized && (x0 < f.min.x() - eps || x1 > f.max.x() + eps || y1 < f.min.y() - eps || y0 > f.max.y() + eps))
            out.warnings.push_back({t.id(), Error("DRAWING_TABLE_OUTSIDE").with("id", t.id())});
    }
}

}

void appendTables(const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models, SheetGraphics& out, const doc::Document* d) {
    appendTablesImpl(d, drawing, sheet, &models, out);
}

void appendTables(const doc::Element& drawing, const doc::Sheet& sheet, SheetGraphics& out) { appendTablesImpl(nullptr, drawing, sheet, nullptr, out); }

doc::SheetTable builtTable(const doc::Element& drawing, const doc::Sheet& sheet, const doc::SheetTable& t, const ModelProvider& models,
                           const doc::Document* d) {
    if (!t.holes().empty()) return filledCutTable(t, holeTableTexts(drawing, holeTableData(sheet, t, models)), size_t(-1));
    if (!t.weldList().empty()) return filledCutTable(t, weldTableTextsImpl(d, drawing, t, &models, nullptr), 2);
    if (!t.cutList().empty()) return filledCutTable(t, cutTableTextsImpl(d, drawing, t, &models, nullptr));
    if (t.bends().empty()) return t;
    return filledBendTable(drawing, t, tableBends(sheet, t, &models));
}

std::vector<std::vector<std::string>> contract::cutTableTexts(const doc::Document& d, const doc::Element& drawing, const doc::SheetTable& t,
                                                    const ModelProvider& models) {
    return cutTableTextsImpl(&d, drawing, t, &models, nullptr);
}

std::vector<WeldListRow> weldListRows(const doc::Document& d, const std::string& file, const std::string& element, const ModelProvider& models) {
    std::vector<WeldListRow> out;
    const doc::Document* md = file.empty() ? &d : models.linkedDocument(file);
    auto bodies = models.modelBodies(file, element);
    if (!md || !bodies) return out;
    const auto hosts = models.modelWeldHosts(file, element);
    for (const auto& w : models.modelWelds(file, element)) {
        if (!w.filler || w.body >= bodies->size()) continue;
        WeldListRow r{w.name, w.label, w.length, std::nullopt};
        const std::string host = w.body < hosts.size() ? hosts[w.body] : std::string();
        if (host.size() > 1 && host[0] == '#')
            if (const int hi = md->elementIndex(host.substr(1)); hi >= 0) {
                const auto& he = md->elements()[size_t(hi)];
                if (he.material() && he.material()->contains("density") && (*he.material())["density"].is_number())
                    r.mass = (*he.material())["density"].get<double>() * kernel::mass(models.kernel()).volume((*bodies)[w.body].shape) * 1e-9;
            }
        out.push_back(std::move(r));
    }
    return out;
}

std::optional<std::string> weldMassNote(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models) {
    if (!drawing.weldMassInNotes() || drawingKind(drawing) != DrawingKind::Gost) return std::nullopt;
    if (drawing.sheets().empty() || drawing.sheets().front().id() != sheet.id()) return std::nullopt;
    const DrawingModelRef mr = drawingModelRef(drawing);
    if (mr.element.empty()) return std::nullopt;
    const doc::Document* md = mr.file.empty() ? &d : models.linkedDocument(mr.file);
    if (!md) return std::nullopt;
    const int mi = md->elementIndex(mr.element);
    if (mi < 0 || !md->elements()[size_t(mi)].isAssembly()) return std::nullopt;
    const auto rows = weldListRows(d, mr.file, mr.element, models);
    if (rows.empty()) return std::nullopt;
    double kg = 0;
    for (const auto& r : rows) {
        if (!r.mass) return std::nullopt;
        kg += *r.mass;
    }
    const std::string m = formatMass(kg);
    if (m.empty()) return std::nullopt;
    return "Масса наплавленного металла " + m + " кг.";
}

std::string contract::csvText(const std::vector<std::vector<std::string>>& rows) {
    std::string out;
    for (const auto& r : rows) {
        for (size_t c = 0; c < r.size(); ++c) {
            if (c) out += ',';
            const std::string& v = r[c];
            if (v.find_first_of(",\"\r\n") == std::string::npos) {
                out += v;
                continue;
            }
            out += '"';
            for (char ch : v) out += ch == '"' ? std::string("\"\"") : std::string(1, ch);
            out += '"';
        }
        out += "\r\n";
    }
    return out;
}

}
