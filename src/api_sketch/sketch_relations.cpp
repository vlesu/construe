// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sketch/sketch_relations.h"

#include "api_sketch/host.h"
#include "api_sketch/sketch_commands.h"
#include "api_sketch/sketch_feature.h"
#include "expr/expression.h"
#include "regen/part_queries.h"
#include "doc/model.h"

#include <cmath>
#include <functional>
#include <optional>
#include <map>
#include <numeric>
#include <set>

namespace construe::api::sketchops {

namespace {

std::map<std::string, std::string> clusters(const sketch::SketchData& d) {
    std::vector<std::string> pts;
    std::map<std::string, size_t> index;
    for (const auto& e : d.entities)
        if (e.type == sketch::EntityType::Point) index[e.id] = pts.size(), pts.push_back(e.id);
    std::vector<size_t> parent(pts.size());
    std::iota(parent.begin(), parent.end(), size_t(0));
    std::function<size_t(size_t)> root = [&](size_t i) { return parent[i] == i ? i : parent[i] = root(parent[i]); };
    for (const auto& c : d.constraints) {
        if (c.type != "coincident" || c.refs.size() != 2) continue;
        const auto a = index.find(c.refs[0]), b = index.find(c.refs[1]);
        if (a == index.end() || b == index.end()) continue;
        const size_t ra = root(a->second), rb = root(b->second);
        if (ra != rb) parent[std::max(ra, rb)] = std::min(ra, rb);
    }
    std::map<std::string, std::string> out;
    for (size_t i = 0; i < pts.size(); ++i) out[pts[i]] = pts[root(i)];
    return out;
}

}

std::vector<Json> designRelations(const sketch::SketchData& d, const sketch::SolvedState& st, double tol) {
    std::vector<Json> out;
    const auto rep = clusters(d);
    auto pos = [&](const std::string& id) -> std::optional<Point2> {
        const auto it = st.points.find(id);
        if (it == st.points.end()) return std::nullopt;
        return it->second;
    };
    std::vector<std::string> main;
    std::set<std::string> seen;
    auto addMain = [&](const std::string& id) {
        if (id.empty() || !rep.count(id) || !pos(id)) return;
        if (seen.insert(rep.at(id)).second) main.push_back(rep.at(id));
    };
    for (const auto& e : d.entities) {
        if (e.construction) continue;
        if (e.type == sketch::EntityType::Line) addMain(e.p1), addMain(e.p2);
        else if (e.type == sketch::EntityType::Arc) addMain(e.center), addMain(e.start), addMain(e.end);
        else if (e.type == sketch::EntityType::Circle) addMain(e.center);
        else if (e.type != sketch::EntityType::Point) return {};
    }
    if (main.empty()) return out;
    for (const bool vertical : {true, false}) {
        std::vector<std::pair<std::string, std::string>> pairs;
        bool symmetric = true;
        std::set<std::string> used;
        for (const auto& p : main) {
            const Point2 a = *pos(p);
            const Point2 m = vertical ? Point2(-a.x(), a.y()) : Point2(a.x(), -a.y());
            if ((m - a).norm() <= tol) continue;
            if (used.count(p)) continue;
            std::string q;
            for (const auto& o : main)
                if (o != p && !used.count(o) && (*pos(o) - m).norm() <= tol) {
                    q = o;
                    break;
                }
            if (q.empty()) {
                symmetric = false;
                break;
            }
            used.insert(p), used.insert(q);
            pairs.push_back({p, q});
        }
        if (!symmetric || pairs.empty()) continue;
        for (const auto& [p, q] : pairs)
            out.push_back({{"type", "symmetric"}, {"refs", {p, q, vertical ? "@sketch:y" : "@sketch:x"}}});
    }
    struct Seg {
        std::string id, a, b;
        Point2 p, q;
    };
    std::vector<Seg> lines;
    for (const auto& e : d.entities)
        if (e.type == sketch::EntityType::Line && !e.construction && rep.count(e.p1) && rep.count(e.p2) && pos(e.p1) && pos(e.p2))
            lines.push_back({e.id, rep.at(e.p1), rep.at(e.p2), *pos(e.p1), *pos(e.p2)});
    auto joined = [&](const std::string& u, const std::string& v) {
        for (const auto& l : lines)
            if ((l.a == u && l.b == v) || (l.a == v && l.b == u)) return true;
        return false;
    };
    std::vector<bool> grouped(lines.size(), false);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (grouped[i]) continue;
        const Point2 di = lines[i].q - lines[i].p;
        const double li = di.norm();
        if (li <= tol) continue;
        for (size_t j = i + 1; j < lines.size(); ++j) {
            if (grouped[j]) continue;
            const Point2 dj = lines[j].q - lines[j].p;
            const double lj = dj.norm();
            if (std::abs(li - lj) > tol || std::abs(di.x() * dj.y() - di.y() * dj.x()) > tol * std::max(li, lj)) continue;
            const auto& A = lines[i];
            const auto& B = lines[j];
            if (A.a == B.a || A.a == B.b || A.b == B.a || A.b == B.b) continue;
            if ((joined(A.a, B.a) && joined(A.b, B.b)) || (joined(A.a, B.b) && joined(A.b, B.a))) continue;
            grouped[j] = true;
            out.push_back({{"type", "equal"}, {"refs", {A.id, B.id}}});
        }
    }
    struct Curve {
        std::string id;
        double r;
    };
    std::vector<Curve> curves;
    for (const auto& e : d.entities) {
        if (e.construction) continue;
        if (e.type == sketch::EntityType::Circle) {
            if (const auto it = st.radii.find(e.id); it != st.radii.end()) curves.push_back({e.id, it->second});
        } else if (e.type == sketch::EntityType::Arc && pos(e.center) && pos(e.start)) {
            curves.push_back({e.id, (*pos(e.start) - *pos(e.center)).norm()});
        }
    }
    std::vector<bool> cgrouped(curves.size(), false);
    for (size_t i = 0; i < curves.size(); ++i) {
        if (cgrouped[i]) continue;
        for (size_t j = i + 1; j < curves.size(); ++j)
            if (!cgrouped[j] && std::abs(curves[i].r - curves[j].r) <= tol) {
                cgrouped[j] = true;
                out.push_back({{"type", "equal"}, {"refs", {curves[i].id, curves[j].id}}});
            }
    }
    struct End {
        std::string curve;
        bool arc;
        Point2 dir;
        double r;
    };
    std::map<std::string, std::vector<End>> ends;
    for (const auto& e : d.entities) {
        if (e.construction) continue;
        if (e.type == sketch::EntityType::Line) {
            const auto a = pos(e.p1), b = pos(e.p2);
            if (!a || !b || (*b - *a).norm() <= tol || !rep.count(e.p1) || !rep.count(e.p2)) continue;
            const Point2 u = (*b - *a).normalized();
            ends[rep.at(e.p1)].push_back({e.id, false, u, 0});
            ends[rep.at(e.p2)].push_back({e.id, false, u, 0});
        } else if (e.type == sketch::EntityType::Arc) {
            const auto c = pos(e.center);
            if (!c) continue;
            for (const auto& p : {e.start, e.end}) {
                const auto q = pos(p);
                if (!q || !rep.count(p)) continue;
                const double r = (*q - *c).norm();
                if (r <= tol) continue;
                ends[rep.at(p)].push_back({e.id, true, (*q - *c) / r, r});
            }
        }
    }
    std::set<std::pair<std::string, std::string>> tangent;
    for (const auto& [cluster, list] : ends)
        for (size_t i = 0; i < list.size(); ++i)
            for (size_t j = i + 1; j < list.size(); ++j) {
                const End& A = list[i].arc ? list[i] : list[j];
                const End& B = list[i].arc ? list[j] : list[i];
                if (!A.arc || A.curve == B.curve) continue;
                const bool touch = B.arc ? std::abs(A.dir.x() * B.dir.y() - A.dir.y() * B.dir.x()) <= tol / std::min(A.r, B.r)
                                         : std::abs(A.dir.dot(B.dir)) <= tol / A.r;
                if (!touch || !tangent.insert(std::minmax(A.curve, B.curve)).second) continue;
                out.push_back({{"type", "tangent"}, {"refs", {A.curve, B.curve}}});
            }
    return out;
}

namespace {

std::optional<sketch::SketchResult> plainResult(api_sketch::SketchHost& s, const doc::Document& d, const std::string& sid) {
    const int idx = d.active().indexOf(sid);
    if (idx < 0 || !d.active().features()[size_t(idx)]->sketchData()) return std::nullopt;
    const doc::Feature& f = *d.active().features()[size_t(idx)];
    const sketch::SketchData sd = s.withProjections(d, f).value_or(*f.sketchData());
    const auto values = regen::dimensionValues(sd, s.sketchVariables(d, sid), regen::documentUnits(d),
                                               "/elements/" + std::to_string(d.activeIndex()) + "/features/" + std::to_string(idx));
    return sketch::solve(sd, values);
}

bool clean(const sketch::SketchResult& r) {
    return (r.status == sketch::SketchStatus::UnderConstrained || r.status == sketch::SketchStatus::FullyConstrained) &&
           r.errors.empty() && r.redundant.empty() && r.unsatisfied.empty();
}

bool solvesCleanly(api_sketch::SketchHost& s, const std::string& sid) {
    const auto r = plainResult(s, s.doc(), sid);
    return r && clean(*r);
}

struct Trial {
    doc::Document doc;
    bool clean = false;
    std::optional<size_t> named;
};

std::optional<Trial> trialAdd(api_sketch::SketchHost& s, const doc::Document& base, const std::string& sid, const Json& batch) {
    doc::Document nd = base;
    auto added = sketchAddItems(nd, sid, batch, [&s](const doc::Document& d, const doc::Feature& f, sketch::SketchData sd) {
        return s.withProjections(d, f, std::move(sd));
    });
    if (!added) return std::nullopt;
    for (const auto& c : added->data.constraints)
        if (c.name && expr::isReservedName(*c.name)) return std::nullopt;
    const int idx = nd.active().indexOf(sid);
    if (idx < 0) return std::nullopt;
    doc::Feature nf = *nd.active().features()[size_t(idx)];
    sketch::SketchData data = added->data;
    data.projections.clear();
    nf.data() = std::move(data);
    Trial t{api_sketch::replaceFeature(std::move(nd), nf), false, std::nullopt};
    const auto res = plainResult(s, t.doc, sid);
    t.clean = res && clean(*res);
    if (res && !t.clean) {
        std::set<std::string> named(res->redundant.begin(), res->redundant.end());
        named.insert(res->unsatisfied.begin(), res->unsatisfied.end());
        for (const auto* groups : {&res->conflicts, &res->redundantGroups})
            for (const auto& g : *groups) named.insert(g.ids.begin(), g.ids.end());
        for (size_t k = 0; k < batch.size(); ++k) {
            const auto it = added->response.find(batch[k].value("id", std::string()));
            if (it != added->response.end() && named.count(it->second)) {
                t.named = k;
                break;
            }
        }
    }
    return t;
}

void keepParts(api_sketch::SketchHost& s, const std::string& sid, const std::vector<Json>& items, size_t lo, size_t hi,
               doc::Document& cur, std::vector<size_t>& kept) {
    if (lo >= hi) return;
    Json batch = Json::array();
    for (size_t i = lo; i < hi; ++i) {
        Json one = items[i];
        one["id"] = "t" + std::to_string(i - lo + 1);
        batch.push_back(std::move(one));
    }
    auto t = trialAdd(s, cur, sid, batch);
    if (t && t->clean) {
        cur = std::move(t->doc);
        for (size_t i = lo; i < hi; ++i) kept.push_back(i);
        return;
    }
    if (hi - lo == 1) return;
    if (t && t->named) {
        const size_t g = lo + *t->named;
        keepParts(s, sid, items, lo, g, cur, kept);
        keepParts(s, sid, items, g, g + 1, cur, kept);
        keepParts(s, sid, items, g + 1, hi, cur, kept);
        return;
    }
    const size_t mid = lo + (hi - lo) / 2;
    keepParts(s, sid, items, lo, mid, cur, kept);
    keepParts(s, sid, items, mid, hi, cur, kept);
}

std::vector<size_t> addKept(api_sketch::SketchHost& s, const std::string& sid, const std::vector<Json>& items) {
    std::vector<size_t> kept;
    doc::Document cur = s.doc();
    keepParts(s, sid, items, 0, items.size(), cur, kept);
    if (kept.empty()) return kept;
    Json batch = Json::array();
    for (size_t k = 0; k < kept.size(); ++k) {
        Json one = items[kept[k]];
        one["id"] = "t" + std::to_string(k + 1);
        batch.push_back(std::move(one));
    }
    auto r = s.sketchAdd(batch);
    if (!r) return {};
    if (solvesCleanly(s, sid)) return kept;
    std::vector<std::string> ids;
    for (const auto& [tmp, id] : *r) ids.push_back(id);
    (void)s.sketchDelete(ids);
    return {};
}

}

int addKeepingSolvable(api_sketch::SketchHost& s, const std::vector<Json>& items) {
    const auto sid = s.ctx_;
    if (!sid || !solvesCleanly(s, *sid)) return 0;
    return int(addKept(s, *sid, items).size());
}

int addDesignRelations(api_sketch::SketchHost& s, double tol) {
    const auto sid = s.ctx_;
    if (!sid) return 0;
    const doc::Document& held = s.doc();
    const auto f = held.active().find(*sid);
    const auto* data = f ? f->sketchData() : nullptr;
    const auto st0 = plainResult(s, held, *sid);
    if (!data || !st0) return 0;
    auto cands = designRelations(*data, st0->state, tol);
    if (cands.empty()) return 0;
    if (!solvesCleanly(s, *sid)) return 0;
    std::map<std::string, std::string> axis;
    std::vector<Json> items;
    std::vector<size_t> source;
    for (size_t i = 0; i < cands.size(); ++i) {
        Json item = cands[i];
        bool ok = true;
        for (auto& r : item["refs"]) {
            const std::string ref = r.get<std::string>();
            if (ref.rfind("@sketch:", 0) != 0) continue;
            const std::string src = ref.substr(1);
            if (!axis.count(src)) {
                auto a = s.sketchAdd(Json::array({{{"id", "t1"}, {"type", "projected"}, {"source", src}, {"construction", true}}}));
                if (!a || !a->count("t1")) {
                    ok = false;
                    break;
                }
                axis[src] = a->at("t1");
            }
            r = axis.at(src);
        }
        if (ok) items.push_back(std::move(item)), source.push_back(i);
    }
    const std::vector<size_t> kept = addKept(s, *sid, items);
    std::set<std::string> usedAxes;
    for (size_t k : kept)
        for (const auto& r : cands[source[k]]["refs"])
            if (r.get<std::string>().rfind("@sketch:", 0) == 0) usedAxes.insert(r.get<std::string>().substr(1));
    std::vector<std::string> unused;
    for (const auto& [src, id] : axis)
        if (!usedAxes.count(src)) unused.push_back(id);
    if (!unused.empty()) (void)s.sketchDelete(unused);
    return int(kept.size());
}

int addDesignRelations(Session& s, double tol) {
    api_sketch::SketchHost h(s);
    return addDesignRelations(h, tol);
}

int addKeepingSolvable(Session& s, const std::vector<Json>& items) {
    api_sketch::SketchHost h(s);
    return addKeepingSolvable(h, items);
}

}
