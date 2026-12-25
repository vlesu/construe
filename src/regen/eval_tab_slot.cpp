// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "regen/sheet_blank.h"
#include "regen/refs.h"

#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "sheet/sheet_fwd.h"
#include "regen/regen.h"

#include <algorithm>
#include <cmath>

namespace construe::regen {

using namespace detail;

namespace {

Transform3 toTransform(const Motion3& m) {
    Transform3 t = Transform3::Identity();
    t.linear() = m.R;
    t.translation() = m.t;
    return t;
}

bool intactSheet(const PartState& s) {
    if (!s.sheet || !s.sheet->model || s.sheet->body.empty()) return false;
    for (const auto& b : s.bodies)
        if (b.id == s.sheet->body && b.shape == s.sheet->folded) return true;
    return false;
}

int wallPiece(const sheet::Model& m, const std::string& faceA) {
    for (size_t i = 0; i < m.pieces.size(); ++i)
        if (m.pieces[i].kind == sheet::Piece::Kind::Wall && m.pieces[i].faceA == faceA) return int(i);
    return -1;
}

void relabelOps(std::vector<sheet::PieceOp>& ops, const std::string& F) {
    auto loop = [&](sheet::Loop& l) {
        for (auto& s : l) s.label = F + ".sheet(" + s.label + ")";
    };
    for (auto& op : ops) {
        loop(op.region.outer);
        for (auto& h : op.region.holes) loop(h);
        for (auto& r : op.minus) {
            loop(r.outer);
            for (auto& h : r.holes) loop(h);
        }
    }
}

std::vector<sheet::PieceOp> withoutPrefix(std::vector<sheet::PieceOp> ops, const std::string& F) {
    auto strip = [&](sheet::Loop& l) {
        for (auto& s : l)
            if (s.label.rfind(F, 0) == 0) s.label = s.label.substr(F.size());
    };
    for (auto& op : ops) {
        strip(op.region.outer);
        for (auto& h : op.region.holes) strip(h);
    }
    return ops;
}

Json v3(const Vec3& v) { return Json::array({v.x(), v.y(), v.z()}); }

sheet::Model withoutTabSlotOps(const sheet::Model& m, const std::vector<std::string>& prefixes) {
    sheet::Model out = m;
    auto ofFeature = [&](const sheet::PieceOp& op) {
        for (const auto& s : op.region.outer)
            for (const auto& p : prefixes)
                if (s.label.rfind(p, 0) == 0) return true;
        return false;
    };
    for (auto& pc : out.pieces) pc.ops.erase(std::remove_if(pc.ops.begin(), pc.ops.end(), ofFeature), pc.ops.end());
    return out;
}

bool solidPartWalls(Ctx& c, const PartState& st, std::vector<sheet::TabSlotWall>& out) {
    out.clear();
    for (size_t b = 0; b < st.bodies.size(); ++b) {
        auto w = sheet::solidWalls(c.k, st.bodies[b].shape);
        if (!w) {
            c.kernelError(w.error());
            return false;
        }
        for (auto& x : *w) {
            x.body = int(b);
            x.index = int(out.size());
            out.push_back(std::move(x));
        }
    }
    return true;
}

std::string faceName(const PartState& st, int body, int face) {
    for (const auto& fe : st.names.faces)
        if (fe.body == body && fe.face == face) return fe.full;
    return {};
}

bool applyWallOps(Ctx& c, PartState& st, const std::string& piece, const std::vector<sheet::PieceOp>& ops, const char* path) {
    const auto r = resolveRef(c.k, st, piece, naming::EntityKind::Face, SplitPolicy::None);
    const sheet::TabSlotWall* wall = nullptr;
    std::vector<sheet::TabSlotWall> walls;
    if (r.fate == naming::RefFate::Resolved) {
        const auto& fe = st.names.faces.at(r.entities.front().index);
        auto w = sheet::solidWalls(c.k, st.bodies.at(size_t(fe.body)).shape);
        if (!w) {
            c.kernelError(w.error());
            return false;
        }
        walls = std::move(*w);
        for (const auto& x : walls)
            if (x.face == fe.face) {
                wall = &x;
                break;
            }
    }
    if (!wall) {
        c.error(Error("SHEET_TABSLOT_INVALID").with("detail", std::string("piece")), path);
        return false;
    }
    const doc::Feature& f = c.f;
    std::vector<Error> nw;
    const sheet::BooleanBases boolBases = [&](const kernel::OpResult& res, const std::vector<std::vector<std::string>>& in) {
        std::vector<naming::InputNames> names;
        for (const auto& b : in) names.push_back(inputOf(b));
        return naming::assignBases(naming::OpKind::Boolean, f.id(), res, names, &nw);
    };
    for (size_t i = 0; i < ops.size(); ++i) {
        const std::string side = f.id() + ".sheet(w" + std::to_string(i + 1);
        auto prism = sheet::regionPrism(c.k, ops[i].region, wall->fold, wall->thickness, side + "a)", side + "b)", boolBases, c.cancel);
        if (!prism) {
            c.kernelError(prism.error());
            return false;
        }
        ToolBuild tb;
        tb.shape = prism->shape;
        tb.bases = prism->bases;
        tb.ok = true;
        if (!applyOperation(c, st, ops[i].kind == sheet::PieceOp::Kind::Add ? "add" : "cut", tb)) return false;
    }
    for (auto& w : nw) c.warning(w);
    return true;
}

bool tabSlotSpecOf(Ctx& c, const Json& d, sheet::TabSlotSpec& spec) {
    spec = {};
    const Json t = d.contains("tab") ? d["tab"] : Json::object();
    auto num = [&](const Json& o, const char* k, double& v) {
        if (o.contains(k)) v = o[k].get<double>();
    };
    num(t, "length", spec.tab.length);
    if (t.contains("count")) spec.tab.count = t["count"].get<int>();
    num(t, "pitch", spec.tab.pitch);
    num(t, "offset", spec.tab.offset);
    num(t, "height", spec.tab.height);
    num(t, "clearance", spec.tab.clearance);
    num(t, "reliefDiameter", spec.tab.reliefDiameter);
    if (t.contains("relief")) spec.tab.relief = t["relief"] == "dogbone" ? sheet::SlotRelief::Dogbone : sheet::SlotRelief::None;
    num(d, "gap", spec.gap);
    num(d, "thicknessClearance", spec.thicknessClearance);
    struct Check {
        const char* name;
        const char* path;
        bool present;
        double v;
        bool positive;
    };
    const Check checks[] = {
        {"tab.length", "/tab/length", t.contains("length"), spec.tab.length, true},
        {"tab.pitch", "/tab/pitch", t.contains("pitch"), spec.tab.pitch, true},
        {"tab.offset", "/tab/offset", t.contains("offset"), spec.tab.offset, false},
        {"tab.height", "/tab/height", t.contains("height"), spec.tab.height, false},
        {"tab.clearance", "/tab/clearance", t.contains("clearance"), spec.tab.clearance, false},
        {"tab.reliefDiameter", "/tab/reliefDiameter", t.contains("reliefDiameter"), spec.tab.reliefDiameter, true},
        {"gap", "/gap", d.contains("gap"), spec.gap, false},
        {"thicknessClearance", "/thicknessClearance", d.contains("thicknessClearance"), spec.thicknessClearance, false},
    };
    for (const auto& ch : checks) {
        if (!ch.present) continue;
        if (!std::isfinite(ch.v) || (ch.positive ? ch.v <= 0 : ch.v < 0)) {
            c.badValue(ch.name, ch.v, ch.path);
            return false;
        }
    }
    return true;
}

}

bool RegenEngine::rebuildSheetLocal(Ctx& c, std::shared_ptr<const PartState>& local, int piece, const std::vector<sheet::PieceOp>& ops) {
    sheet::Model model = *local->sheet->model;
    auto& pc = model.pieces[size_t(piece)];
    pc.ops.insert(pc.ops.end(), ops.begin(), ops.end());
    std::vector<Error> nw;
    const doc::Feature& f = c.f;
    const sheet::BooleanBases boolBases = [&](const kernel::OpResult& r, const std::vector<std::vector<std::string>>& in) {
        std::vector<naming::InputNames> names;
        for (const auto& b : in) names.push_back(inputOf(b));
        return naming::assignBases(naming::OpKind::Boolean, f.id(), r, names, &nw);
    };
    auto pieces = sheet::buildPieces(k_, model, false, boolBases, c.cancel, nullptr);
    if (!pieces) {
        c.kernelError(pieces.error());
        return false;
    }
    std::vector<kernel::Shape> shapes;
    std::vector<std::vector<std::string>> bases;
    for (auto& p : *pieces) shapes.push_back(p.shape), bases.push_back(p.bases);
    ToolBuild tb;
    if (shapes.empty() || !uniteTool(c, shapes, bases, tb) || tb.shape.null()) return false;
    auto out = std::make_shared<PartState>(*local);
    for (auto& b : out->bodies)
        if (b.id == out->sheet->body) b.shape = tb.shape, b.bases = tb.bases;
    SheetEntry e = *out->sheet;
    e.model = std::make_shared<const sheet::Model>(std::move(model));
    e.folded = tb.shape;
    out->sheet = std::move(e);
    rename(k_, *out);
    nameTableMessages(c, *local, *out);
    local = out;
    return true;
}

EvalPtr RegenEngine::evalTabSlot(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const std::string F = c.f.id();
    const AssemblyPart* part[2] = {nullptr, nullptr};
    for (int i = 0; i < 2; ++i) {
        const std::string path = d["parts"][size_t(i)].get<std::string>();
        for (const auto& p : st->assemblyParts)
            if (p.path == path) part[i] = &p;
        const std::string sub = "/parts/" + std::to_string(i);
        if (!part[i]) {
            c.error(Error("SHEET_TABSLOT_PART").with("name", path), sub);
            return finish(c, input);
        }
        if (!part[i]->local || doc::isLibraryRef(part[i]->file)) {
            c.error(Error("SHEET_TABSLOT_NOT_SHEET").with("name", path), sub);
            return finish(c, input);
        }
    }
    if (part[0]->element == part[1]->element && part[0]->file == part[1]->file) {
        c.error(Error("SHEET_TABSLOT_SAME_PART"), "/parts");
        return finish(c, input);
    }
    sheet::TabSlotSpec spec;
    if (!tabSlotSpecOf(c, d, spec)) return finish(c, input);
    std::vector<std::string> prefixes;
    for (const auto& g : c.d.active().features())
        if (g->type() == doc::FeatureType::TabSlot && g->id() != F) prefixes.push_back(g->id() + ".sheet(");
    std::vector<sheet::TabSlotWall> walls[2];
    bool isSheet[2] = {false, false};
    for (int i = 0; i < 2; ++i) {
        isSheet[i] = intactSheet(*part[i]->local);
        if (isSheet[i]) walls[i] = sheet::modelWalls(withoutTabSlotOps(*part[i]->local->sheet->model, prefixes));
        else if (!solidPartWalls(c, *part[i]->local, walls[i])) return fail(c, input, cancelledOut);
    }
    const auto zones = sheet::tabSlotJointsOf(walls[0], toTransform(part[0]->world), walls[1], toTransform(part[1]->world), spec, F);
    const int zone = d.contains("zone") ? d["zone"].get<int>() : 1;
    if (zone < 1 || size_t(zone) > zones.size()) {
        c.error(Error("SHEET_TABSLOT_NO_ZONE").with("actual", double(zones.size())), d.contains("zone") ? "/zone" : "");
        return finish(c, input);
    }
    const sheet::TabSlotZone& z = zones[size_t(zone - 1)];
    for (const auto& w : z.warnings) c.warning(w);
    const AssemblyPart* tabP = part[z.tabPart];
    const AssemblyPart* slotP = part[1 - z.tabPart];
    const std::string tabPath = tabP->path, slotPath = slotP->path;
    const std::string tabEl = tabP->element, tabFile = tabP->file, slotEl = slotP->element, slotFile = slotP->file;
    const int ti = z.tabPart, si = 1 - z.tabPart;
    auto wallOf = [&](int i, int index) -> const sheet::TabSlotWall& {
        for (const auto& w : walls[i])
            if (w.index == index) return w;
        return walls[i].front();
    };
    const sheet::TabSlotWall& tabWall = wallOf(ti, z.tabPiece);
    const sheet::TabSlotWall& slotWall = wallOf(si, z.slotPiece);
    const std::string tabFace = isSheet[ti] ? tabP->local->sheet->model->pieces[size_t(z.tabPiece)].faceA
                                            : faceName(*tabP->local, tabWall.body, tabWall.face);
    const std::string slotFace = isSheet[si] ? slotP->local->sheet->model->pieces[size_t(z.slotPiece)].faceA
                                             : faceName(*slotP->local, slotWall.body, slotWall.face);
    const Transform3 tabFold = tabWall.fold;
    const Transform3 slotFold = slotWall.fold;
    const bool sideSheet[2] = {isSheet[ti], isSheet[si]};
    Json cuts = Json::array();
    if (z.tabs > 0) {
        struct Side {
            std::string output, title, path, element, file, face;
            int piece;
            const std::vector<sheet::PieceOp>* ops;
            Transform3 fold;
        };
        const Side sides[2] = {{"tab", "Шипы", tabPath, tabEl, tabFile, tabFace, z.tabPiece, &z.tabOps, tabFold},
                               {"slot", "Пазы", slotPath, slotEl, slotFile, slotFace, z.slotPiece, &z.slotOps, slotFold}};
        for (int si2 = 0; si2 < 2; ++si2) {
            const Side& s = sides[si2];
            std::vector<sheet::PieceOp> ops = withoutPrefix(*s.ops, F);
            std::vector<sheet::PieceOp> prefixed = ops;
            relabelOps(prefixed, F);
            Json changed = Json::array();
            for (auto& q : st->assemblyParts) {
                if (q.element != s.element || q.file != s.file || !q.local) continue;
                if (sideSheet[si2]) {
                    if (!intactSheet(*q.local)) continue;
                    const int pi = wallPiece(*q.local->sheet->model, s.face);
                    if (pi < 0) continue;
                    if (!rebuildSheetLocal(c, q.local, pi, prefixed)) return fail(c, input, cancelledOut);
                } else {
                    auto out = std::make_shared<PartState>(*q.local);
                    if (!applyWallOps(c, *out, s.face, prefixed, "")) return fail(c, input, cancelledOut);
                    rename(k_, *out);
                    nameTableMessages(c, *q.local, *out);
                    q.local = out;
                }
                changed.push_back(q.path);
            }
            const Json frame = {{"origin", v3(s.fold.translation())}, {"x", v3(s.fold.linear().col(0))}, {"y", v3(s.fold.linear().col(1))},
                                     {"z", v3(s.fold.linear().col(2))}};
            Json cut = {{"output", s.output}, {"title", s.title}, {"parts", Json::array({s.path})}, {"changed", changed}};
            cut["tool"] = {{"sheetOps", {{"piece", s.face}, {"ops", opsToJson(ops)}}}};
            cut["owned"] = Json::array({{{"source", s.path}, {"element", s.element}, {"file", s.file}, {"frame", frame}}});
            cuts.push_back(cut);
        }
    }
    Json report = {{"cuts", cuts}, {"parts", Json::array()}, {"cut", "parts"}};
    report["tabSlot"] = {{"zones", int(zones.size())}, {"tabs", z.tabs},    {"tabPart", tabPath}, {"slotPart", slotPath},
                         {"origin", v3(z.origin)},     {"dir", v3(z.dir)}, {"u0", z.u0},         {"u1", z.u1}};
    st->connections[F] = report;
    return finish(c, st);
}

EvalPtr RegenEngine::evalSheetOps(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& so = c.f.pattern()->def()["sheetOps"];
    if (!input->sheet || !input->sheet->model || input->sheet->body.empty()) {
        auto ops = opsFromJson(so["ops"]);
        if (!ops || ops->empty()) {
            c.error(Error("SHEET_TABSLOT_INVALID").with("detail", std::string("ops")), "/sheetOps/ops");
            return finish(c, input);
        }
        relabelOps(*ops, c.f.id());
        if (!applyWallOps(c, *st, so["piece"].get<std::string>(), *ops, "/sheetOps/piece")) return fail(c, input, cancelledOut);
        rename(k_, *st);
        nameTableMessages(c, *input, *st);
        return finish(c, st);
    }
    if (!sheetIntact(*input)) {
        c.error(Error("SHEET_BODY_MODIFIED"));
        return finish(c, input);
    }
    sheet::Model m = *input->sheet->model;
    const int pi = wallPiece(m, so["piece"].get<std::string>());
    if (pi < 0) {
        c.error(Error("SHEET_TABSLOT_INVALID").with("detail", std::string("piece")), "/sheetOps/piece");
        return finish(c, input);
    }
    auto ops = opsFromJson(so["ops"]);
    if (!ops || ops->empty()) {
        c.error(Error("SHEET_TABSLOT_INVALID").with("detail", std::string("ops")), "/sheetOps/ops");
        return finish(c, input);
    }
    relabelOps(*ops, c.f.id());
    auto& pc = m.pieces[size_t(pi)];
    pc.ops.insert(pc.ops.end(), ops->begin(), ops->end());
    return sheetRebuild(c, input, st, cancelledOut, std::move(m));
}

}
