// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/sheet_parts.h"
#include "drawing_annotate/specification.h"
#include "drawing_cut/frame_cut_list.h"
#include "drawing_annotate/parts_list_std.h"
#include "drawing_annotate/sheet_room.h"
#include "drawing_views/standard.h"
#include "drawing_annotate/designation.h"
#include "drawing_views/primitive_builders.h"

#include "drawing_annotate/dimensions.h"
#include "drawing_views/render.h"
#include "drawing_annotate/sheet_marks.h"
#include "drawing_annotate/title_block.h"
#include "drawing_annotate/view_pmi.h"
#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "regen/names.h"
#include "regen/assembly_model.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "doc/model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <map>
#include <optional>

namespace construe::drawing {

namespace {

constexpr double PARTS_LIST_RIGHT_MARGIN_MM = 5;
constexpr int BALLOON_TARGET_GRID = 9;
constexpr double BALLOON_TARGET_CLEAR_MM = 1.5;
constexpr double BALLOON_SECTION_CHORD_MM = 0.01;
constexpr double BALLOON_RAY_FAR_MM = 1e5;
constexpr double PART_PICK_EPS_MM = 1e-4;
constexpr int PART_PICK_STEPS = 400;

const doc::Element* assemblyOfThisDocument(const doc::Document& d, const std::string& element) {
    const int ei = d.elementIndex(element);
    if (ei < 0 || !d.elements()[size_t(ei)].isAssembly()) return nullptr;
    return &d.elements()[size_t(ei)];
}

const doc::Element* viewAssembly(const doc::Document& d, const doc::DrawingView& base, const ModelProvider& models) {
    const doc::Element* el = viewModelElement(d, base, &models);
    return el && el->isAssembly() ? el : nullptr;
}

Primitive line(const Point2& a, const Point2& b, const std::string& role) { return makeLine(a, b, LineType::Solid, Weight::Thin, role); }

int faceBody(const regen::PartState& s, const std::string& name) {
    const auto rr = naming::resolve(name, naming::EntityKind::Face, s.names);
    if (naming::refFate(rr, true) != naming::RefFate::Resolved) return -1;
    return s.names.faces.at(size_t(rr.entities.front().index)).body;
}

class PartImage {
public:
    PartImage(const ModelProvider& models, const regen::PartState& s, const ViewTriad& t, std::vector<std::pair<Point2, double>> circles)
        : models_(models), s_(s), t_(t), circles_(std::move(circles)) {}
    bool hits(int b, const Point2& q) const {
        if (b < 0 || size_t(b) >= s_.bodies.size()) return false;
        for (const auto& [c, r] : circles_)
            if ((q - c).norm() > r + DETAIL_CIRCLE_EPS_MM) return false;
        if (t_.cutOrigin && t_.sectionOnly) return insideLoops(sectionOf(b), q);
        const Point3 P = q.x() * t_.r + q.y() * t_.u + BALLOON_RAY_FAR_MM * t_.n;
        const double tMin = t_.cutOrigin ? BALLOON_RAY_FAR_MM - t_.cutOrigin->dot(t_.n) : 0.0;
        return kernel::geometry(models_.kernel()).rayHitsShape(s_.bodies[size_t(b)].shape, P, -t_.n, tMin);
    }

    int visibleBody(const Point2& q) const {
        std::vector<int> hit;
        for (int b = 0; b < int(s_.bodies.size()); ++b)
            if (hits(b, q)) hit.push_back(b);
        if (hit.empty()) return -1;
        if (t_.cutOrigin) {
            for (int b : hit)
                if (insideLoops(sectionOf(b), q)) return b;
            if (t_.sectionOnly) return -1;
        }
        int best = -1;
        double bestDepth = 0;
        for (int b : hit)
            if (const auto dep = depth(b, q); dep && (best < 0 || *dep < bestDepth)) best = b, bestDepth = *dep;
        return best;
    }

private:
    std::optional<double> depth(int b, const Point2& q) const {
        const double tMin = t_.cutOrigin ? BALLOON_RAY_FAR_MM - t_.cutOrigin->dot(t_.n) : 0.0;
        const Point3 P = q.x() * t_.r + q.y() * t_.u + (BALLOON_RAY_FAR_MM - tMin) * t_.n;
        const auto& m = kernel::measure(models_.kernel());
        double t = 0;
        for (int i = 0; i < PART_PICK_STEPS; ++i) {
            const double dist = m.distanceToShape(s_.bodies[size_t(b)].shape, P - t * t_.n);
            if (!std::isfinite(dist)) return std::nullopt;
            if (dist <= PART_PICK_EPS_MM) return t;
            t += dist;
        }
        return std::nullopt;
    }
    const std::vector<std::vector<Point2>>& sectionOf(int b) const {
        auto it = loops_.find(b);
        if (it != loops_.end()) return it->second;
        std::vector<std::vector<Point2>> out;
        const std::vector<kernel::PlacedShape> one{kernel::PlacedShape{s_.bodies[size_t(b)].shape, {}}};
        if (auto sc = models_.sectionCut(one, kernel::ViewDirection{t_.n, t_.u}, *t_.cutOrigin, kernel::HlrParams(BALLOON_SECTION_CHORD_MM)); sc && *sc)
            for (const auto& reg : (*sc)->regions)
                for (const auto& l : reg.loops) out.push_back(l);
        return loops_.emplace(b, std::move(out)).first->second;
    }
    static bool insideLoops(const std::vector<std::vector<Point2>>& loops, const Point2& q) {
        bool in = false;
        for (const auto& l : loops)
            for (size_t i = 0, j = l.size() - 1; i < l.size(); j = i++)
                if ((l[i].y() > q.y()) != (l[j].y() > q.y()) &&
                    q.x() < (l[j].x() - l[i].x()) * (q.y() - l[i].y()) / (l[j].y() - l[i].y()) + l[i].x())
                    in = !in;
        return in;
    }
    const ModelProvider& models_;
    const regen::PartState& s_;
    ViewTriad t_;
    std::vector<std::pair<Point2, double>> circles_;
    mutable std::map<int, std::vector<std::vector<Point2>>> loops_;
};

double distToLines(const std::vector<ViewEntity>& es, const Point2& p) {
    double best = 1e300;
    for (const auto& e : es) {
        switch (e.kind) {
            case ViewEntity::Kind::Line: best = std::min(best, geom2::distToSegment(p, e.a, e.b)); break;
            case ViewEntity::Kind::Circle:
            case ViewEntity::Kind::Arc: best = std::min(best, std::abs((p - e.center).norm() - e.radius)); break;
            case ViewEntity::Kind::Curve:
                for (const auto& pl : e.polylines)
                    for (size_t i = 0; i + 1 < pl.size(); ++i) best = std::min(best, geom2::distToSegment(p, pl[i], pl[i + 1]));
                break;
            case ViewEntity::Kind::Point: break;
        }
    }
    return best;
}

std::optional<Point2> defaultBalloonTarget(const PartImage& img, const regen::PartState& s, int body, const ViewPlacement& pl,
                                           const std::vector<ViewEntity>& es) {
    if (body < 0) return std::nullopt;
    std::map<int, std::array<double, 4>> boxes;
    std::map<std::string, int> bodyOf;
    for (const auto& e : es) {
        if (e.face.empty() || e.kind == ViewEntity::Kind::Point || e.ref == "axis" || e.ref == "center") continue;
        auto it = bodyOf.find(e.face);
        if (it == bodyOf.end()) it = bodyOf.emplace(e.face, faceBody(s, e.face)).first;
        if (it->second < 0) continue;
        auto [bx, fresh] = boxes.try_emplace(it->second, std::array<double, 4>{1e300, -1e300, 1e300, -1e300});
        auto& b = bx->second;
        auto add = [&](const Point2& q) { b = {std::min(b[0], q.x()), std::max(b[1], q.x()), std::min(b[2], q.y()), std::max(b[3], q.y())}; };
        if (e.kind == ViewEntity::Kind::Line) add(e.a), add(e.b);
        else if (e.kind == ViewEntity::Kind::Circle || e.kind == ViewEntity::Kind::Arc)
            add(e.center - Point2(e.radius, e.radius)), add(e.center + Point2(e.radius, e.radius));
        else
            for (const auto& p : e.polylines)
                for (const auto& q : p) add(q);
    }
    const auto own = boxes.find(body);
    if (own == boxes.end() || pl.scale <= 0) return std::nullopt;
    const auto& b = own->second;
    const Point2 c((b[0] + b[1]) / 2, (b[2] + b[3]) / 2);
    std::vector<Point2> cand;
    for (int i = 0; i < BALLOON_TARGET_GRID; ++i)
        for (int j = 0; j < BALLOON_TARGET_GRID; ++j)
            cand.push_back(Point2(b[0] + (b[1] - b[0]) * (i + 0.5) / BALLOON_TARGET_GRID, b[2] + (b[3] - b[2]) * (j + 0.5) / BALLOON_TARGET_GRID));
    cand.push_back(c);
    std::sort(cand.begin(), cand.end(), [&](const Point2& x, const Point2& y) { return (x - c).squaredNorm() < (y - c).squaredNorm(); });
    const double clear = std::min(BALLOON_TARGET_CLEAR_MM, 0.25 * std::min(b[1] - b[0], b[3] - b[2]));
    std::optional<Point2> onPart, uncovered;
    for (const auto& p : cand) {
        const Point2 q = pl.toView(p);
        if (!img.hits(body, q)) continue;
        if (!onPart) onPart = p;
        bool covered = false;
        for (const auto& [ob, obx] : boxes)
            if (ob != body && p.x() >= obx[0] && p.x() <= obx[1] && p.y() >= obx[2] && p.y() <= obx[3] && img.hits(ob, q)) {
                covered = true;
                break;
            }
        if (covered) continue;
        if (!uncovered) uncovered = p;
        if (distToLines(es, p) >= clear) return p;
    }
    return uncovered ? uncovered : onPart;
}

}

bool contract::balloonTargetOnPart(const doc::Document& d, const doc::Sheet& sheet, const doc::SheetMark& m, const Point2& target,
                         const ModelProvider& models) {
    const auto t = viewTriad(sheet, m.view);
    if (!t || !viewAssembly(d, *t->base, models)) return false;
    auto st = viewModelState(sheet, m.view, models);
    if (!st || !*st) return false;
    const int body = faceBody(**st, m.source);
    return body >= 0 && PartImage(models, **st, *t, detailCircles(sheet, m.view, &models)).visibleBody(target) == body;
}

namespace {

std::string instanceOfFace(const naming::NameTable& t, int fi) {
    for (const auto& [path, sub] : t.subs)
        if (sub.table && fi >= sub.face0 && fi < sub.face0 + int(sub.table->faces.size())) {
            const std::string inner = instanceOfFace(*sub.table, fi - sub.face0);
            return inner.empty() ? path : path + "/" + inner;
        }
    return {};
}

}

std::optional<PartAt> contract::partAtPoint(const doc::Sheet& sheet, const std::string& view, const Point2& q,
                                  const ModelProvider& models) {
    const auto t = viewTriad(sheet, view);
    if (!t) return std::nullopt;
    auto st = viewModelState(sheet, view, models);
    if (!st || !*st) return std::nullopt;
    const regen::PartState& s = **st;
    const int b = PartImage(models, s, *t, detailCircles(sheet, view, &models)).visibleBody(q);
    if (b < 0) return std::nullopt;
    for (size_t fi = 0; fi < s.names.faces.size(); ++fi)
        if (s.names.faces[fi].body == b && !s.names.faces[fi].full.empty())
            return PartAt{s.names.faces[fi].full, instanceOfFace(s.names, int(fi))};
    return std::nullopt;
}

SpecContent assemblySpecContent(const doc::Document& d0, const std::string& assembly, const ModelProvider& models, const std::string& file) {
    const doc::Document* D = file.empty() ? &d0 : models.linkedDocument(file);
    if (!D) return {};
    const doc::Document& d = *D;
    const doc::Element* spec = nullptr;
    for (const auto& el : d.elements())
        if (el.isSpecification() && el.specAssembly() == assembly) {
            spec = &el;
            break;
        }
    doc::Element plain;
    plain.kind() = "specification";
    plain.specAssembly() = assembly;
    regen::StatePtr st;
    if (auto r = models.model(file, assembly); r && *r) st = *r;
    const LinkedDocs linked = [&models](const std::string& file) { return models.linkedDocument(file); };
    const CutList frames = assemblyCutList(d, assembly, st.get(), models.kernel());
    const SpecVolumes volumes = instanceVolumes(models.kernel(), st);
    const SpecVolumes thicknesses = instanceSheetThickness(st);
    SpecDrawingFiles drawings;
    const bool sameFolder = file.find('/') == std::string::npos && file.find('\\') == std::string::npos;
    if (file.empty() || sameFolder) {
        drawings.self = file.empty() ? models.selfFileName() : file;
        for (auto& f : models.folderDocuments())
            if (f.first != drawings.self) drawings.files.push_back(f);
        if (!file.empty() && !models.selfFileName().empty()) drawings.files.emplace_back(models.selfFileName(), &d0);
        std::sort(drawings.files.begin(), drawings.files.end(), [](const auto& a, const auto& b) { return naturalLess(a.first, b.first); });
    }
    return specificationContentWithDrives(d, spec ? *spec : plain, linked, st ? &st->connections : nullptr, &frames, &volumes,
                                drawings.self.empty() ? nullptr : &drawings, &thicknesses, st ? &st->drives : nullptr);
}

std::optional<size_t> balloonItem(const doc::Element& assembly, const SpecContent& c, const std::string& face) {
    std::string top = regen::topInstanceOf(face);
    for (const auto& p : assembly.patterns())
        if (p.id() == top) top = p.source();
    for (size_t i = 0; i < c.items.size(); ++i)
        for (const auto& x : c.items[i].instances)
            if (x == top || (x.find('/') != std::string::npos && face.rfind(x + "/", 0) == 0)) return i;
    return std::nullopt;
}

const doc::Element* contract::zoneDrawing(const doc::Document& d, const doc::Element& spec) {
    for (const auto& D : d.elements())
        if (D.isDrawing() && drawingModelId(D) == spec.specAssembly()) return D.zones() ? &D : nullptr;
    return nullptr;
}

std::vector<const doc::Sheet*> contract::zoneSheetsNeeded(const doc::Element& drawing) {
    std::vector<const doc::Sheet*> out;
    for (const auto& sh : drawing.sheets()) {
        if (sh.format() == "A4" && drawingKind(drawing) != DrawingKind::Iso) continue;
        if (std::any_of(sh.marks().begin(), sh.marks().end(), [](const doc::SheetMark& m) { return m.kind == "balloon"; })) out.push_back(&sh);
    }
    return out;
}

void contract::fillDrawingZones(SpecContent& c, const doc::Document& d, const doc::Element& spec, const ComposeSheet& compose) {
    const doc::Element* D = zoneDrawing(d, spec);
    const int ai = d.elementIndex(spec.specAssembly());
    if (!D || ai < 0) return;
    const doc::Element& A = d.elements()[size_t(ai)];
    std::vector<bool> fixed(c.items.size(), false);
    for (size_t i = 0; i < c.items.size(); ++i) {
        const auto& it = c.items[i];
        fixed[i] = it.extra >= 0 || std::any_of(spec.specRows().begin(), spec.specRows().end(), [&](const Json& j) {
                       return j.value("key", std::string()) == it.key && j.contains("zone");
                   });
    }
    for (const doc::Sheet* sh : zoneSheetsNeeded(*D)) {
        const auto g = compose(*sh);
        if (!g) continue;
        for (const auto& mp : g->marks) {
            const auto m = std::find_if(sh->marks().begin(), sh->marks().end(), [&](const doc::SheetMark& x) { return x.id == mp.mark; });
            if (m == sh->marks().end() || m->kind != "balloon") continue;
            const auto item = balloonItem(A, c, m->source);
            if (!item || fixed[*item]) continue;
            if (const auto z = sheetZoneAt(*D, *sh, mp.anchor)) {
                c.items[*item].zone = *z;
                fixed[*item] = true;
            }
        }
    }
}

std::optional<std::string> partItemNumber(const doc::Document& d, const doc::Sheet& sheet, const std::string& element,
                                          const ModelProvider& models) {
    for (const auto& v : sheet.views()) {
        if (v.kind() != "base" || !v.refFile().empty()) continue;
        const doc::Element* A = assemblyOfThisDocument(d, v.refElement());
        if (!A) continue;
        const SpecContent c = assemblySpecContent(d, A->id(), models);
        for (const auto& item : c.items) {
            if (item.position.empty()) continue;
            for (const auto& x : item.instances)
                for (const auto& in : A->instances())
                    if (in.id() == x && in.refFile().empty() && in.refElement() == element) return item.position;
        }
        return std::nullopt;
    }
    return std::nullopt;
}

std::string balloonText(const std::string& number, int count) { return count > 0 ? number + " (" + std::to_string(count) + ")" : number; }

std::optional<std::string> contract::balloonNumber(const doc::Element& assembly, const SpecContent& c, const std::string& face) {
    const auto i = balloonItem(assembly, c, face);
    if (!i || c.items[*i].position.empty()) return std::nullopt;
    return c.items[*i].position;
}

std::optional<TakenBalloon> contract::balloonOfRow(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                         const std::string& view, const std::string& source, const ModelProvider& models) {
    const auto t = viewTriad(sheet, view);
    if (!t || !t->base->refFile().empty()) return std::nullopt;
    const doc::Element* A = assemblyOfThisDocument(d, t->base->refElement());
    if (!A) return std::nullopt;
    const SpecContent c = assemblySpecContent(d, A->id(), models);
    const auto row = balloonItem(*A, c, source);
    if (!row) return std::nullopt;
    auto find = [&](const doc::Sheet& s) -> std::optional<TakenBalloon> {
        for (const auto& m : s.marks()) {
            if (m.kind != "balloon") continue;
            const auto mt = viewTriad(s, m.view);
            if (!mt || !mt->base->refFile().empty() || mt->base->refElement() != A->id()) continue;
            bool same = balloonItem(*A, c, m.source) == row;
            for (const auto& g : m.group) same = same || balloonItem(*A, c, g) == row;
            if (same) return TakenBalloon{s.id(), m.id, c.items[*row].position};
        }
        return std::nullopt;
    };
    if (auto r = find(sheet)) return r;
    for (const auto& sh : drawing.sheets())
        if (sh.id() != sheet.id())
            if (auto r = find(sh)) return r;
    return std::nullopt;
}

namespace {

AllBalloons unplacedBalloons(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                             const std::vector<std::string>& views, bool all, bool groupFasteners = false) {
    AllBalloons res;
    std::vector<doc::SheetMark>& out = res.marks;
    std::vector<std::pair<const doc::Element*, std::vector<const doc::DrawingView*>>> asms;
    std::map<const doc::Element*, std::string> fileOf;
    for (const auto& v : sheet.views()) {
        const auto t = viewTriad(sheet, v.id());
        if (!t) continue;
        const doc::Element* A = viewAssembly(d, *t->base, models);
        if (!A) continue;
        auto it = std::find_if(asms.begin(), asms.end(), [&](const auto& a) { return a.first == A; });
        if (it == asms.end()) {
            asms.emplace_back(A, std::vector<const doc::DrawingView*>{});
            fileOf[A] = t->base->refFile();
            it = std::prev(asms.end());
        }
        it->second.push_back(&v);
    }
    for (const auto& entry : asms) {
        const doc::Element* A = entry.first;
        const auto& avs = entry.second;
        const std::string& file = fileOf[A];
        auto st = models.model(file, A->id());
        if (!st || !*st) continue;
        const SpecContent c = assemblySpecContent(d, A->id(), models, file);
        std::vector<bool> taken(c.items.size(), false);
        auto mark = [&](const doc::Sheet& s) {
            for (const auto& m : s.marks()) {
                if (m.kind != "balloon") continue;
                const auto t = viewTriad(s, m.view);
                if (!t || t->base->refElement() != A->id() || viewAssembly(d, *t->base, models) != A) continue;
                if (const auto i = balloonItem(*A, c, m.source)) taken[*i] = true;
                for (const auto& g : m.group)
                    if (const auto i = balloonItem(*A, c, g)) taken[*i] = true;
            }
        };
        bool sheetSeen = false;
        for (const auto& sh : drawing.sheets()) {
            sheetSeen = sheetSeen || sh.id() == sheet.id();
            mark(sh.id() == sheet.id() ? sheet : sh);
        }
        if (!sheetSeen) mark(sheet);
        std::vector<const doc::DrawingView*> order;
        auto push = [&](const doc::DrawingView* v) {
            if (std::find(order.begin(), order.end(), v) == order.end()) order.push_back(v);
        };
        for (const auto* v : avs)
            if (std::find(views.begin(), views.end(), v->id()) != views.end()) push(v);
        for (const auto* v : avs)
            if (v->kind() == "base") push(v);
        for (const auto* v : avs) push(v);
        std::map<std::string, std::map<size_t, std::pair<double, std::string>>> faces;
        std::map<std::string, std::map<size_t, int>> counts;
        for (const auto* v : order) {
            auto& f = faces[v->id()];
            const auto es = viewEntities(d, drawing, sheet, v->id(), models);
            if (!es) continue;
            for (const auto& e : *es) {
                if (e.kind == ViewEntity::Kind::Point || e.face.empty() || e.ref == "axis" || e.ref == "center") continue;
                const auto i = balloonItem(*A, c, e.face);
                if (!i || taken[*i] || c.items[*i].position.empty()) continue;
                ++counts[v->id()][*i];
                const auto it = f.find(*i);
                if (it == f.end() || e.depth > it->second.first) f[*i] = {e.depth, e.face};
            }
        }
        const size_t first = out.size();
        for (size_t i = 0; i < c.items.size(); ++i) {
            if (taken[i]) continue;
            const doc::DrawingView* best = nullptr;
            int most = 0;
            for (const auto* v : order) {
                const auto it = faces[v->id()].find(i);
                if (it == faces[v->id()].end()) continue;
                if (!all) {
                    best = v;
                    break;
                }
                const bool selected = std::find(views.begin(), views.end(), v->id()) != views.end();
                if (selected) {
                    best = v;
                    break;
                }
                if (counts[v->id()][i] > most) most = counts[v->id()][i], best = v;
            }
            if (!best) {
                if (all && !c.items[i].position.empty()) res.missing.push_back(c.items[i].position);
                continue;
            }
            doc::SheetMark m;
            m.kind = "balloon";
            m.view = best->id();
            m.source = faces[best->id()][i].second;
            out.push_back(std::move(m));
        }
        if (!all || !groupFasteners) continue;
        auto jointOf = [&](const doc::SheetMark& m) -> std::string {
            const auto i = balloonItem(*A, c, m.source);
            if (!i || c.items[*i].key.rfind("frame:", 0) == 0) return {};
            for (const auto& x : c.items[*i].instances)
                if (const auto slash = x.find('/'); slash != std::string::npos && m.source.rfind(x + "/", 0) == 0) return x.substr(0, slash);
            return {};
        };
        std::vector<doc::SheetMark> grouped;
        std::vector<std::pair<std::string, size_t>> joints;
        for (size_t k = first; k < out.size(); ++k) {
            const std::string j = jointOf(out[k]);
            if (!j.empty()) {
                const std::string key = out[k].view + "\n" + j;
                const auto it = std::find_if(joints.begin(), joints.end(), [&](const auto& p) { return p.first == key; });
                if (it != joints.end()) {
                    grouped[it->second].group.push_back(out[k].source);
                    continue;
                }
                joints.emplace_back(key, grouped.size());
            }
            grouped.push_back(std::move(out[k]));
        }
        out.resize(first);
        for (auto& m : grouped) out.push_back(std::move(m));
    }
    return res;
}

struct BalloonRows {
    std::optional<double> up, down;
};
Point2 balloonEnd(const SheetRoom& room, const std::string& view, const Point2& S, double L,
                  const std::function<SheetBox(const Point2&)>& boxOf, const std::vector<SheetBox>& extra, BalloonRows& rows,
                  const std::vector<LeaderSegment>& leaders) {
    SheetBox own;
    for (const auto& t : room.taken)
        if (t.owner == SheetRoom::Owner::View && t.view == view) addTo(own, t.box);
    auto free = [&](const Point2& E) {
        if (roomInterference(room, boxOf(E), std::string(), true, extra) != 0) return false;
        for (const auto& l : leaders)
            if (segmentsCross(S, E, l.first, l.second)) return false;
        return true;
    };
    auto remember = [&](const Point2& E) {
        if (E.y() > S.y() && !rows.up) rows.up = E.y();
        if (E.y() < S.y() && !rows.down) rows.down = E.y();
        return E;
    };
    const double degs[4] = {45, 135, 315, 225};
    for (double a : degs) {
        const Point2 o(std::cos(a * PI / 180), std::sin(a * PI / 180));
        const auto& row = o.y() > 0 ? rows.up : rows.down;
        if (!row) continue;
        const double len = (*row - S.y()) / o.y();
        if (len >= MARK_MIN_LEADER_MM && free(S + len * o)) return S + len * o;
    }
    auto exitLen = [&](const Point2& o) {
        if (own.empty() || S.x() < own.x0 || S.x() > own.x1 || S.y() < own.y0 || S.y() > own.y1) return 0.0;
        const double tx = o.x() > 0 ? (own.x1 - S.x()) / o.x() : (own.x0 - S.x()) / o.x();
        const double ty = o.y() > 0 ? (own.y1 - S.y()) / o.y() : (own.y0 - S.y()) / o.y();
        return std::min(tx, ty);
    };
    for (int step = 0; step < 5; ++step)
        for (double a : degs) {
            const Point2 o(std::cos(a * PI / 180), std::sin(a * PI / 180));
            const double ex = exitLen(o);
            const double len = step == 0 ? L : step == 1 ? 2 * L : ex + (step == 2 ? BALLOON_TEXT_H : step == 3 ? L : 2 * L);
            if (step >= 2 && ex <= 0) continue;
            if (free(S + len * o)) return remember(S + len * o);
        }
    return remember(freeLeaderEnd(room, view, S, L, boxOf, extra, leaders));
}

}

std::vector<doc::SheetMark> contract::balloonMarks(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                         const ModelProvider& models, const std::vector<std::string>& views) {
    return unplacedBalloons(d, drawing, sheet, models, views, false).marks;
}

AllBalloons contract::allBalloons(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                        const std::vector<std::string>& views, bool grouped) {
    return unplacedBalloons(d, drawing, sheet, models, views, true, grouped);
}

void appendBalloons(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                    SheetGraphics& out) {
    std::map<std::string, SpecContent> specs;
    std::map<std::string, std::vector<ViewEntity>> entities;
    std::optional<SheetRoom> room;
    std::vector<SheetBox> placedShelves;
    std::vector<LeaderSegment> placedLeaders;
    std::map<std::string, BalloonRows> rows;
    forEachViewMark(sheet, "balloon", out, [&](const doc::SheetMark& m, const ViewTriad& tr, const ViewPlacement* pl) {
        const ViewTriad* t = &tr;
        const doc::Element* A = viewAssembly(d, *t->base, models);
        if (!A) return markLost(out, m, m.source);
        if (!pl) return;
        if (!viewShows(*t->base, ViewObject::Balloon)) return;
        if (instanceSuppressed(*A, m.source)) return;
        auto st = viewModelState(sheet, m.view, models);
        if (!st || !*st) return;
        struct LeaderEnd {
            bool face = false;
            Point2 view{0, 0};
        };
        auto leaderEnd = [&]() -> LeaderEnd {
            const auto af = detail::resolveAnnotationFace(models.kernel(), **st, m.source);
            if (!af) return {};
            Point2 S = pl->toSheet(Point2(af->anchor.dot(t->r), af->anchor.dot(t->u)));
            const int body = faceBody(**st, m.source);
            const PartImage img(models, **st, *t, detailCircles(sheet, m.view, &models));
            if (m.target && img.hits(body, Point2((*m.target)[0], (*m.target)[1]))) {
                S = pl->toSheet(Point2((*m.target)[0], (*m.target)[1]));
            } else {
                auto es = entities.find(m.view);
                if (es == entities.end()) {
                    auto r = viewEntities(d, drawing, sheet, m.view, models);
                    es = entities.emplace(m.view, r ? *r : std::vector<ViewEntity>{}).first;
                }
                if (const auto p = defaultBalloonTarget(img, **st, body, *pl, es->second)) S = *p;
            }
            return {true, pl->toView(S)};
        };
        LeaderEnd le;
        if (ComposeMemoStore* memo = memoStore(models.memo())) {
            std::string key = "balloon\x1F" + memoAddress(st->get()) + '\x1F' + m.source + '\x1F';
            if (m.target) key += memoNumbers({(*m.target)[0], (*m.target)[1]});
            key += '\x1F' + memoNumbers({t->n.x(), t->n.y(), t->n.z(), t->u.x(), t->u.y(), t->u.z(), t->r.x(), t->r.y(), t->r.z(),
                                        t->sectionOnly ? 1.0 : 0.0, pl->scale});
            if (t->cutOrigin) key += memoNumbers({t->cutOrigin->x(), t->cutOrigin->y(), t->cutOrigin->z()});
            for (const auto& b : pl->breaks) key += memoNumbers({double(b.axis), b.from - pl->offset[b.axis], b.to - pl->offset[b.axis], b.shift});
            key += '\x1F' + memoViewChain(sheet, m.view);
            le = *memo->getOrMake<LeaderEnd>(key, {*st}, leaderEnd);
        } else {
            le = leaderEnd();
        }
        if (!le.face) return markLost(out, m, m.source);
        const std::string specKey = t->base->refFile() + "#" + A->id();
        auto it = specs.find(specKey);
        if (it == specs.end()) it = specs.emplace(specKey, assemblySpecContent(d, A->id(), models, t->base->refFile())).first;
        const auto number = balloonNumber(*A, it->second, m.source);
        if (!number) return markLost(out, m, m.source);
        auto countOf = [&m](size_t i) { return i < m.counts.size() ? m.counts[i] : 0; };
        std::vector<std::string> numbers{balloonText(*number, countOf(0))};
        for (size_t gi = 0; gi < m.group.size(); ++gi) {
            const auto& g = m.group[gi];
            if (const auto n = balloonNumber(*A, it->second, g); n && detail::resolveAnnotationFace(models.kernel(), **st, g))
                numbers.push_back(balloonText(*n, countOf(gi + 1)));
        }
        const Point2 S = pl->toSheet(le.view);
        const Point2 diag(std::cos(PI / 4), std::sin(PI / 4));
        double wMax = 0;
        for (const auto& n : numbers) wMax = std::max(wMax, textWidthOrEstimate(n, BALLOON_TEXT_H));
        const double L = wMax + 2 * BALLOON_SHELF_GAP_MM;
        const double stack = double(numbers.size() - 1) * BALLOON_GROUP_STEP_MM;
        auto shelfBox = [&](const Point2& e) {
            const double sg = e.x() >= S.x() ? 1.0 : -1.0;
            SheetBox b;
            addTo(b, e);
            addTo(b, Point2(e + Point2(sg * L, stack + BALLOON_TEXT_GAP_MM + BALLOON_TEXT_H)));
            return b;
        };
        Point2 E;
        if (m.position) {
            E = Point2((*m.position)[0], (*m.position)[1]);
        } else {
            if (!room) room = sheetRoomDuringBuild(drawing, sheet, out, &models, &d);
            E = balloonEnd(*room, m.view, S, BALLOON_LEADER_MM, shelfBox, placedShelves, rows[m.view], placedLeaders);
        }
        if ((E - S).norm() < MARK_MIN_LEADER_MM) {
            const Point2 o = (E - S).norm() > 1e-9 ? Point2((E - S).normalized()) : diag;
            E = S + MARK_MIN_LEADER_MM * o;
        }
        placedShelves.push_back(shelfBox(E));
        placedLeaders.push_back({S, E});
        const double sigma = E.x() >= S.x() ? 1.0 : -1.0;
        const std::string role = "view:" + m.view + ":balloon:" + m.id;
        Primitive dot;
        dot.kind = PrimitiveKind::Polyline;
        dot.closed = true;
        dot.filled = true;
        dot.weight = Weight::Thin;
        dot.role = role;
        for (int i = 0; i < 16; ++i) {
            const double a = 2 * PI * i / 16;
            dot.points.push_back(S + BALLOON_DOT_R_MM * Point2(std::cos(a), std::sin(a)));
        }
        out.primitives.push_back(std::move(dot));
        out.primitives.push_back(line(S, E, role));
        for (size_t i = 0; i < numbers.size(); ++i) {
            const Point2 Ei = E + Point2(0, double(i) * BALLOON_GROUP_STEP_MM);
            out.primitives.push_back(line(Ei, Ei + Point2(sigma * L, 0), role));
            Primitive txt;
            txt.kind = PrimitiveKind::Text;
            txt.position = Ei + Point2(sigma * L / 2, BALLOON_TEXT_GAP_MM);
            txt.text = numbers[i];
            txt.height = BALLOON_TEXT_H;
            txt.align = "center bottom";
            txt.role = role;
            out.primitives.push_back(std::move(txt));
        }
        out.marks.push_back({m.id, E, {role}, S});
    });
}

namespace {

thread_local bool g_zonesOfPartsList = false;

void fillPartsListZones(SpecContent& c, const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                        const std::string& assembly, const ModelProvider& models, const SheetGraphics& out) {
    if (g_zonesOfPartsList) return;
    doc::Element plain;
    plain.kind() = "specification";
    plain.specAssembly() = assembly;
    const doc::Element* spec = &plain;
    for (const auto& el : d.elements())
        if (el.isSpecification() && el.specAssembly() == assembly) {
            spec = &el;
            break;
        }
    const doc::Element* D = zoneDrawing(d, *spec);
    if (!D) return;
    fillDrawingZones(c, d, *spec, [&](const doc::Sheet& sh) -> std::optional<SheetGraphics> {
        if (D->id() == drawing.id() && sh.id() == sheet.id()) return out;
        g_zonesOfPartsList = true;
        struct Reset {
            ~Reset() { g_zonesOfPartsList = false; }
        } reset;
        return composeSheet(d, *D, sh, models);
    });
}

}

std::optional<PartsListAssembly> contract::partsListAssembly(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                            const std::function<const doc::Document*(const std::string& file)>& linked) {
    for (const auto& v : sheet.views()) {
        const doc::DrawingView* b = doc::chainBaseView(sheet, v.id());
        if (!b) continue;
        const doc::Document* D = b->refFile().empty() ? &d : (linked ? linked(b->refFile()) : nullptr);
        if (D && assemblyOfThisDocument(*D, b->refElement())) return PartsListAssembly{b->refFile(), b->refElement()};
    }
    const std::string model = drawingModelId(drawing);
    if (assemblyOfThisDocument(d, model)) return PartsListAssembly{"", model};
    return std::nullopt;
}

void appendPartsLists(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                      SheetGraphics& out) {
    std::optional<SpecContent> content;
    const auto pa = partsListAssembly(d, drawing, sheet, [&](const std::string& f) { return models.linkedDocument(f); });
    const std::string A = pa ? pa->element : drawingModelId(drawing), file = pa ? pa->file : std::string();
    for (const auto& m : sheet.marks()) {
        if (m.kind != "partsList") continue;
        if (!pa) {
            markLost(out, m, A);
            continue;
        }
        const PartsListStyle style = partsListStyle(drawing);
        if (!content) {
            content = assemblySpecContent(d, A, models, file);
            if (style == PartsListStyle::Gost && file.empty()) fillPartsListZones(*content, d, drawing, sheet, A, models, out);
        }
        const SheetSize sz = style == PartsListStyle::Gost ? partsListSize(*content) : stdPartsListSize(*content, style);
        Point2 P(out.width - PARTS_LIST_RIGHT_MARGIN_MM - sz.width, PARTS_LIST_BOTTOM_MM + sz.height);
        if (const SheetField f = sheetField(drawing, sheet, 0.0); f.frame.max.x() > f.frame.min.x() && !f.blocked.empty())
            P = Point2(f.frame.max.x() - sz.width, f.blocked.front().max.y() + sz.height);
        if (m.position) P = Point2((*m.position)[0], (*m.position)[1]);
        const std::string role = "partsList:" + m.id;
        if (style == PartsListStyle::Gost) appendPartsListTable(*content, P, role, out);
        else appendStdPartsListTable(*content, style, P, role, out);
        out.marks.push_back({m.id, P, {role}});
    }
}

}
