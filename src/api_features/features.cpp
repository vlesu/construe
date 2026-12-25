// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_features/features.h"
#include "mold/mold.h"
#include "base_geom/constants.h"

#include "api/deletion_dependents.h"
#include "api/errors.h"
#include "api/theme_host.h"
#include "base_util/strings.h"
#include "doc/document.h"
#include "doc/naming.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_geometry.h"
#include "regen/part_queries.h"
#include "regen/names.h"
#include "regen/public_constants.h"
#include "regen/refs.h"
#include "regen/tables.h"
#include "sketch/hole_points.h"
#include "sketch/loop_polyline.h"
#include "sketch/sketch.h"
#include "expr/quantity.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::api_features {

namespace {

struct Host {
    explicit Host(Session& s) : h(s), d(h.document()), k(h.kernel()) {}
    ThemeHost h;
    std::shared_ptr<const doc::Document> d;
    const kernel::Kernel& k;
};

std::string definitionOperation(const Json& definition) { return doc::definitionNameOperation(definition); }

bool angularToleranceParam(const std::string& type, const std::string& path) {
    static const std::map<std::string, std::set<std::string>> paths = {
        {"extrude", {"draft.angle", "draft2.angle"}},
        {"revolve", {"angle.value", "angle.value2"}},
        {"chamfer", {"angle"}},
        {"draft", {"angle"}},
        {"pattern", {"angle"}},
        {"plane", {"angle"}},
        {"rib", {"draft"}},
        {"gear", {"phase", "sector.start", "sector.angle"}},
        {"sprocket", {"phase", "sector.start", "sector.angle"}},
        {"pulleyGroove", {"profile.angle"}},
        {"sweep", {"twist.angle", "startAngle"}},
        {"csys", {"rx", "ry", "rz"}},
    };
    const auto it = paths.find(type);
    return it != paths.end() && it->second.count(path) > 0;
}

Status checkAngleClassTolerances(const Json& definition) {
    if (!definition.is_object() || !definition.contains("tolerances") || !definition["tolerances"].is_object()) return okStatus();
    const std::string type = definition.value("type", std::string());
    for (auto it = definition["tolerances"].begin(); it != definition["tolerances"].end(); ++it)
        if (it.value().is_object() && it.value().contains("angleClass") && !angularToleranceParam(type, it.key()))
            return invalidDefinition("a degree of accuracy of an angle only at an angular parameter", "/tolerances/" + it.key() + "/angleClass");
    return okStatus();
}

Status requireFeatureHost(const doc::Document& d) {
    const doc::Element& a = d.active();
    if (a.isBody() || a.isDrawing() || a.isSpecification()) return notPart(a.id());
    return okStatus();
}

CommitOptions options(const std::string& subject, std::vector<std::string> touched) {
    CommitOptions o;
    o.subject = subject;
    o.touchedSketches = std::move(touched);
    return o;
}

bool substituteAux(Json& j, const std::vector<std::string>& ids) {
    if (j.is_object()) {
        if (j.size() == 1 && j.contains("aux")) {
            if (!j["aux"].is_number_integer() || j["aux"].get<long long>() < 0 || j["aux"].get<size_t>() >= ids.size()) return false;
            j = Json{{"feature", ids[j["aux"].get<size_t>()]}};
            return true;
        }
        for (auto it = j.begin(); it != j.end(); ++it)
            if (!substituteAux(it.value(), ids)) return false;
    } else if (j.is_array()) {
        for (auto& x : j)
            if (!substituteAux(x, ids)) return false;
    }
    return true;
}

Status updateFeatureIn(Session* s_, const std::string& id, const Json& definitionIn, const std::vector<Json>& aux, std::map<std::string, std::string>* ids) {
    Host c(*s_);
    if (auto s = c.h.checkNoDrag(); !s) return s;
    if (auto s = requireFeatureHost(*c.d); !s) return s;
    doc::Document d = (*c.d);
    int pos = d.active().indexOf(id);
    if (pos < 0) return notFound(id);
    std::vector<std::string> auxIds;
    for (size_t i = 0; i < aux.size(); ++i) auxIds.push_back(doc::allocate(d, doc::IdKind::Feature));
    Json definition = definitionIn;
    if (!substituteAux(definition, auxIds)) return invalidDefinition("aux index", "/aux");
    if (auto s = checkAngleClassTolerances(definition); !s) return s;
    if (auto s = c.h.insertOwnedFeaturesAt(d, aux, auxIds, id, pos); !s) return s;
    pos += int(aux.size());
    if (auto s = c.h.checkOwnedFeature(id, false); !s) return s;
    const doc::Feature& old = *d.active().features()[pos];
    if (old.type() == doc::FeatureType::Sketch3d && definition.is_object() && definition.value("type", std::string()) == "sketch3d")
        if (auto s = assignSketch3dIds(d, definition, &old.pattern()->def(), ids); !s) return s;
    std::string name = old.name();
    auto fj = featureJsonFromDefinition(definition, id, name, old.suppressed());
    if (!fj) return fj.error();
    if (old.suppressed() && !old.suppressedBy().empty()) (*fj)["suppressedBy"] = old.suppressedBy();
    {
        const std::string oldKey = doc::defaultFeatureBaseKey(old.type(), definitionOperation(doc::featureToJsonValue(old)));
        const std::string newOp = definitionOperation(*fj);
        const std::string newKey = doc::defaultFeatureBaseKey(old.type(), newOp);
        if (newKey != oldKey) {
            const std::string base = doc::nameBase(oldKey);
            const bool isDefault = !base.empty() && name.size() > base.size() && name.compare(0, base.size(), base) == 0 &&
                                   std::all_of(name.begin() + long(base.size()), name.end(), [](char ch) { return ch >= '0' && ch <= '9'; }) &&
                                   name[base.size()] != '0';
            if (isDefault) (*fj)["name"] = name = doc::defaultFeatureName(d.active(), old.type(), newOp, id);
        }
    }
    if ((*fj)["type"] != doc::featureTypeName(old.type())) return invalidDefinition("type cannot change", "/type");
    if (auto s = c.h.checkAssemblyFeature(definition); !s) return s;
    if (old.type() == doc::FeatureType::Sketch) {
        const Json oldJ = doc::featureToJsonValue(old);
        if (!fj->contains("entities") || !fj->contains("constraints") || (*fj)["entities"] != oldJ["entities"] ||
            (*fj)["constraints"] != oldJ["constraints"])
            return invalidDefinition("sketch content must not change", "/entities");
    }
    if (auto s = checkDefinitionRefs(d, definition, id, pos); !s) return s;
    auto r = applyFeatureJson(d, id, *fj, pos, true);
    if (!r) return r.error();
    dropUnusedOwned(*r, id);
    std::vector<std::string> touched;
    if (old.type() == doc::FeatureType::Sketch) touched.push_back(id);
    return c.h.commit(std::move(*r), "undo.updateFeature", options(id, touched));
}

std::string ownerOf(const doc::Feature& f) {
    const auto* g = f.refGeom();
    return g && g->def().contains("owner") && g->def()["owner"].is_string() ? g->def()["owner"].get<std::string>() : std::string();
}

std::vector<std::string> ownedFollowers(const doc::Document& nd, const std::string& owner) {
    const auto& feats = nd.active().features();
    std::set<std::string> follow;
    for (const auto& f : feats)
        if (ownerOf(*f) == owner) follow.insert(f->id());
    for (bool changed = true; changed;) {
        changed = false;
        for (auto it = follow.begin(); it != follow.end();) {
            bool used = false;
            for (const auto& f : feats)
                if (f->id() != owner && !follow.count(f->id()) && doc::featureDependencies(*f).count(*it)) used = true;
            for (const auto& s : nd.active().sections())
                if (s.plane && s.plane->is_object() && s.plane->contains("feature") && (*s.plane)["feature"] == *it) used = true;
            if (used) {
                it = follow.erase(it);
                changed = true;
            } else {
                ++it;
            }
        }
    }
    std::vector<std::string> out;
    for (const auto& f : feats)
        if (follow.count(f->id())) out.push_back(f->id());
    return out;
}

Status checkOwnedNotDeleting(const doc::Document& d, const std::string& id) {
    const doc::FeaturePtr f = d.active().find(id);
    if (!f || f->type() != doc::FeatureType::ConnectionCut || !f->pattern()) return okStatus();
    const Json& o = f->pattern()->def()["owner"];
    if (o.contains("detached")) return okStatus();
    if (o.contains("library")) return Error("API_OWNED_LIBRARY_CUT").with("id", id).with("name", o["name"].get<std::string>());
    return Error("API_OWNED_FEATURE").with("id", id).with("name", o["name"].get<std::string>());
}

Result<doc::Document> editable(ThemeHost& h) {
    if (auto s = h.checkNoDrag(); !s) return s.error();
    doc::Document d = *h.document();
    if (auto s = requireFeatureHost(d); !s) return s.error();
    return d;
}

doc::Document replaceFeature(doc::Document d, const doc::Feature& f) {
    for (auto& x : d.active().features())
        if (x->id() == f.id()) x = std::make_shared<doc::Feature>(f);
    return d;
}

CommitOptions subject(const std::string& id) {
    CommitOptions o;
    o.subject = id;
    return o;
}

}

Features::Features(Session& s) : s_(&s) {}

Features of(Session& s) { return Features(s); }

const Features of(const Session& s) { return Features(const_cast<Session&>(s)); }

Result<std::string> Features::addFeature(const Json& definition, const std::vector<Json>& aux) {
    if (auto s = checkAngleClassTolerances(definition); !s) return s.error();
    return ThemeHost(*s_).addFeature(definition, aux, nullptr);
}

Status Features::updateFeature(const std::string& id, const Json& definition, const std::vector<Json>& aux) {
    return updateFeatureIn(s_, id, definition, aux, nullptr);
}

Result<AddedFeature> Features::addFeatureIds(const Json& definition, const std::vector<Json>& aux) {
    if (auto s = checkAngleClassTolerances(definition); !s) return s.error();
    AddedFeature out;
    auto id = ThemeHost(*s_).addFeature(definition, aux, &out.ids);
    if (!id) return id.error();
    out.id = *id;
    return out;
}

Result<std::map<std::string, std::string>> Features::updateFeatureIds(const std::string& id, const Json& definition,
                                                                       const std::vector<Json>& aux) {
    std::map<std::string, std::string> ids;
    if (auto s = updateFeatureIn(s_, id, definition, aux, &ids); !s) return s.error();
    return ids;
}

Status Features::deleteFeature(const std::string& id) { return ThemeHost(*s_).deleteFeature(id); }

Status Features::rebindReferences(const std::string& id, const std::vector<Rebind>& replacements) {
    return ThemeHost(*s_).rebindReferences(id, replacements);
}

Result<int> Features::updateReferences(const std::vector<std::string>& ids) { return ThemeHost(*s_).updateReferences(ids); }

Result<PreviewId> Features::previewFeature(const Json& definition, const std::optional<std::string>& editing,
                                           const std::vector<Json>& aux) {
    return ThemeHost(*s_).previewFeature(definition, editing, aux);
}

void Features::cancelPreview() { ThemeHost(*s_).cancelPreview(); }

Result<Sketch3dPreview> Features::sketch3dPreview(const PreviewId& id) const { return ThemeHost(*s_).sketch3dPreview(id); }

Result<FeatureStatusInfo> Features::featureStatus(const std::string& id) const { return ThemeHost(*s_).featureStatus(id); }

std::vector<std::vector<Point3>> Features::errorPlace(const Error& e, const ErrorPlace& place) const {
    return ThemeHost(*s_).errorPlace(e, place);
}

ErrorPlace Features::errorPlaceOf(const std::string& featureId) const { return ThemeHost(*s_).errorPlaceOf(featureId); }

Result<std::vector<LostReference>> Features::lostReferences(const kernel::TessParams& params) const {
    return ThemeHost(*s_).lostReferences(params);
}

std::vector<RemappedReference> Features::remappedReferences(const std::string& id) const {
    return ThemeHost(*s_).remappedReferences(id);
}

Result<ThreadFit> Features::threadFit(const std::string& face, const StateRef& ref, const std::string& system) const {
    const Host c(*s_);
    auto st = c.h.state(ref);
    if (!st) return st.error();
    const regen::PartState* sp = st->get();
    if (naming::hasPath(face) && sp->context) sp = sp->context.get();
    const auto one = regen::resolveOneEntity(c.k, *sp, face);
    if (!one) return one.error();
    auto notCylinder = [&] { return badArg("face").with("actual", face); };
    if (one->kind != naming::EntityKind::Face) return notCylinder();
    const auto& fe = sp->names.faces.at(size_t(one->index));
    const kernel::Shape& sh = sp->bodies.at(size_t(fe.body)).shape;
    const auto si = kernel::geometry(c.k).faceSurface(sh, fe.face);
    const auto& rows = regen::threadTables()["threads"];
    if (si.kind == kernel::SurfaceInfo::Kind::Cone) {
        const double tanA = std::tan(si.halfAngle);
        const auto range = kernel::axialRange(c.k, sh, fe.face, si.point, si.dir.normalized());
        if (!range || !(range->first > 0)) return notCylinder();
        ThreadFit out;
        out.taper = true;
        out.internal = !si.convex;
        out.diameterMin = 2 * range->first * tanA;
        out.diameter = 2 * range->second * tanA;
        const double mid = (out.diameterMin + out.diameter) / 2;
        int bestRank = 1 << 30;
        double best = 1e300;
        std::vector<std::pair<double, int>> dev;
        for (size_t ri = 0; ri < rows.size(); ++ri) {
            const auto& row = rows[ri];
            const std::string rowSystem = regen::threadRowSystem(row);
            if (!system.empty() && rowSystem != system) continue;
            if (!regen::threadRowTaper(row) || std::abs(regen::threadRowTaperValue(row) - 2 * tanA) > regen::THREAD_TAPER_TOL) continue;
            if (!regen::threadRowFitsSide(row, out.internal)) continue;
            const double d = row["d"], P = row["pitch"];
            const auto D1 = regen::threadRowD1(row);
            const auto fit = regen::threadTaperFit(d, P, out.diameterMin, out.diameter, out.internal, D1);
            if (fit != regen::ThreadDiameterFit::None) {
                const std::string des = row["designation"].get<std::string>();
                const int rank = regen::threadRowRank(row);
                const double target = out.internal && fit == regen::ThreadDiameterFit::TapDrill && D1 ? *D1 : d;
                const auto l2 = regen::threadRowGaugeLength(row);
                const double at = !l2 ? mid : out.internal ? out.diameter : out.diameterMin + 2 * tanA * *l2;
                const double e = std::abs(target - at);
                if (rank < bestRank || (rank == bestRank && e < best - 1e-12)) bestRank = rank, best = e, out.suggested = int(out.options.size());
                out.options.push_back({des, rowSystem, out.internal && fit == regen::ThreadDiameterFit::Nominal, regen::threadTapDrillOf(des, d, P)});
            }
            const auto r = regen::threadDiameterRanges(d, P, D1, true);
            auto dist = [&](double lo, double hi) { return out.diameter < lo ? lo - out.diameter : out.diameterMin > hi ? out.diameterMin - hi : 0.0; };
            double e = dist(r.nomMin, r.nomMax);
            if (out.internal) e = std::min(e, dist(r.tapMin, r.tapMax));
            dev.push_back({e, int(ri)});
        }
        std::stable_sort(dev.begin(), dev.end(), [](const auto& a, const auto& b) { return a.first < b.first - 1e-12; });
        for (size_t i = 0; i < dev.size() && out.nearest.size() < THREAD_NEAREST; ++i) {
            const auto& row = rows[size_t(dev[i].second)];
            const double d = row["d"], P = row["pitch"];
            const auto r = regen::threadDiameterRanges(d, P, regen::threadRowD1(row), true);
            out.nearest.push_back({row["designation"].get<std::string>(), d, P, r.tapMin, r.tapMax, r.nomMin, r.nomMax});
        }
        return out;
    }
    if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) return notCylinder();
    const Vec3 u = si.dir.normalized().unitOrthogonal();
    ThreadFit out;
    out.diameter = 2 * si.radius;
    out.internal = kernel::geometry(c.k).faceNormalAt(sh, fe.face, si.point + si.radius * u).dot(u) < 0;
    out.diameterMin = out.diameter;
    const double D = out.diameter;
    const auto lu = regen::documentUnits(*c.d).length;
    const bool inchDocument = lu == expr::LengthUnit::in || lu == expr::LengthUnit::ft;
    int bestRank = 1 << 30;
    double bestTap = 1e300, bestNom = 1e300;
    int tapIdx = -1, nomIdx = -1;
    std::vector<std::pair<double, double>> groups;
    std::vector<int> groupRow;
    for (const auto& row : rows) {
        const std::string rowSystem = regen::threadRowSystem(row);
        if (!system.empty() && rowSystem != system) continue;
        if (!regen::threadRowFitsSide(row, out.internal)) continue;
        const double d = row["d"], P = row["pitch"];
        const auto D1 = regen::threadRowD1(row);
        const bool taper = regen::threadRowTaper(row);
        const auto fit = regen::threadDiameterFit(d, P, D, out.internal, D1, taper);
        if (fit != regen::ThreadDiameterFit::None) {
            const std::string des = row["designation"].get<std::string>();
            ThreadFitOption o{des, rowSystem, out.internal && fit == regen::ThreadDiameterFit::Nominal, regen::threadTapDrillOf(des, d, P)};
            const int idx = int(out.options.size());
            const int rank = inchDocument && rowSystem == "unified" ? 0 : regen::threadRowRank(row);
            if (rank < bestRank) bestRank = rank, bestTap = bestNom = 1e300, tapIdx = nomIdx = -1;
            if (rank == bestRank) {
                if (fit == regen::ThreadDiameterFit::TapDrill && std::abs(D - o.tapDrill) < bestTap - 1e-12) bestTap = std::abs(D - o.tapDrill), tapIdx = idx;
                if (fit == regen::ThreadDiameterFit::Nominal && std::abs(D - d) < bestNom - 1e-12) bestNom = std::abs(D - d), nomIdx = idx;
            }
            out.options.push_back(o);
            if (!out.internal)
                if (const auto unr = regen::threadUnrDesignation(des)) {
                    o.designation = *unr;
                    out.options.push_back(std::move(o));
                }
        }
        const auto r = regen::threadDiameterRanges(d, P, D1, taper);
        auto dist = [&](double lo, double hi) { return D < lo ? lo - D : D > hi ? D - hi : 0.0; };
        double dev = dist(r.nomMin, r.nomMax);
        if (out.internal) dev = std::min(dev, dist(r.tapMin, r.tapMax));
        size_t g = 0;
        while (g < groups.size() && std::abs(groups[g].first - d) > 1e-9) ++g;
        if (g == groups.size()) {
            groups.push_back({d, dev});
            groupRow.push_back(int(&row - &rows[0]));
        } else {
            groups[g].second = std::min(groups[g].second, dev);
        }
    }
    out.suggested = tapIdx >= 0 ? tapIdx : nomIdx;
    std::vector<size_t> order(groups.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return groups[a].second < groups[b].second - 1e-12; });
    for (size_t i = 0; i < order.size() && i < THREAD_NEAREST; ++i) {
        const auto& row = rows[size_t(groupRow[order[i]])];
        const double d = row["d"], P = row["pitch"];
        const auto r = regen::threadDiameterRanges(d, P, regen::threadRowD1(row), regen::threadRowTaper(row));
        out.nearest.push_back({row["designation"].get<std::string>(), d, P, r.tapMin, r.tapMax, r.nomMin, r.nomMax});
    }
    return out;
}

Result<DraftReport> Features::draftAnalysis(const Vec3& direction, double minAngle, const StateRef& ref) const {
    const Host c(*s_);
    if (c.h.document()->active().kind() != "part") return notPart(c.h.document()->active().id());
    if (!std::isfinite(direction.norm()) || direction.norm() < 1e-12) return badArg("direction");
    if (!std::isfinite(minAngle) || minAngle < 0 || minAngle >= 90) return badArg("minAngle");
    auto st = c.h.state(ref);
    if (!st) return st.error();
    const naming::NameTable& names = (*st)->names;
    mold::DraftOptions o;
    o.dir = direction.normalized();
    o.minAngle = minAngle * PI / 180;
    static const char* const CLASSES[] = {"positive", "negative", "needsDraft", "vertical", "crossing"};
    DraftReport out;
    for (const char* k : CLASSES) out.counts[k] = 0;
    std::map<std::pair<int, int>, const mold::FaceDraft*> byFace;
    std::vector<mold::DraftAnalysis> per((*st)->bodies.size());
    for (size_t b = 0; b < (*st)->bodies.size(); ++b) {
        auto a = mold::analyzeDraft(c.k, (*st)->bodies[b].shape, o);
        if (!a) return a.error();
        per[b] = std::move(*a);
        for (const auto& f : per[b].faces) byFace[{int(b), f.face}] = &f;
    }
    for (const auto& fe : names.faces) {
        auto it = byFace.find({fe.body, fe.face});
        if (it == byFace.end()) continue;
        const mold::FaceDraft& f = *it->second;
        DraftFace d;
        d.name = fe.full;
        d.cls = CLASSES[int(f.cls)];
        d.minAngle = f.minAngle * 180 / PI, d.maxAngle = f.maxAngle * 180 / PI;
        d.undercut = f.undercut;
        ++out.counts[d.cls];
        if (d.undercut) out.undercuts.push_back(d.name);
        out.faces.push_back(std::move(d));
    }
    return out;
}

Result<std::vector<std::string>> Features::draftAdjacentFaces(const Json& neutral, const std::vector<std::string>& faces,
                                                             const StateRef& ref) const {
    const Host c(*s_);
    auto st = c.h.state(ref);
    if (!st) return st.error();
    const naming::NameTable& names = (*st)->names;
    doc::Section sec;
    sec.plane = neutral;
    sec.offset = "0";
    auto pl = c.h.sectionPlane(**st, sec);
    if (!pl) return pl.error();
    const Vec3 n = pl->normal.normalized();
    std::set<int> seeds;
    auto seedByName = [&](const std::string& name) {
        const auto rr = naming::resolve(name, naming::EntityKind::Face, names);
        if (!rr.error)
            for (const auto& e : rr.entities) seeds.insert(e.index);
    };
    if (neutral.contains("face") && neutral["face"].is_string()) seedByName(neutral["face"].get<std::string>());
    for (const auto& f : faces) seedByName(f);
    std::vector<std::optional<kernel::SurfaceInfo>> surf(names.faces.size());
    auto surface = [&](int i) -> const kernel::SurfaceInfo& {
        if (!surf[size_t(i)]) {
            const auto& fe = names.faces[size_t(i)];
            surf[size_t(i)] = kernel::geometry(c.k).faceSurface((*st)->bodies.at(size_t(fe.body)).shape, fe.face);
        }
        return *surf[size_t(i)];
    };
    const double tol = 1e-6;
    for (size_t i = 0; i < names.faces.size(); ++i) {
        const auto& si = surface(int(i));
        if (si.kind == kernel::SurfaceInfo::Kind::Plane && std::abs(std::abs(si.dir.normalized().dot(n)) - 1) <= tol &&
            std::abs((si.point - pl->origin).dot(n)) <= tol)
            seeds.insert(int(i));
    }
    std::set<int> out;
    for (const auto& e : names.edges) {
        for (const auto& [a, b] : {std::pair{e.f1, e.f2}, std::pair{e.f2, e.f1}})
            if (seeds.count(a) && !seeds.count(b)) {
                const auto& si = surface(b);
                if (si.kind == kernel::SurfaceInfo::Kind::Plane && std::abs(std::abs(si.dir.normalized().dot(n)) - 1) <= tol) continue;
                out.insert(b);
            }
    }
    std::vector<std::string> res;
    for (int i : out) res.push_back(names.faces[size_t(i)].full);
    return res;
}

Result<std::vector<std::string>> Features::holePoints(const std::string& sketchFeatureId) const {
    const Host c(*s_);
    auto st = c.h.sketchState(sketchFeatureId);
    if (!st) return st.error();
    const auto f = (*c.d).active().find(sketchFeatureId);
    if (!f || !f->sketchData()) return Error("API_NOT_SKETCH").with("id", sketchFeatureId);
    std::vector<std::string> out;
    std::vector<Point2> taken;
    for (const auto& [id, at] : sketch::holePointPositions(*f->sketchData(), st->result.state.points, &st->projections)) {
        bool dup = false;
        for (const auto& q : taken) dup = dup || (q - at).norm() < regen::HOLE_POINT_MERGE_TOL;
        if (dup) continue;
        taken.push_back(at);
        out.push_back(id);
    }
    return out;
}

Result<SideMaterial> Features::extrudeSideMaterial(const std::string& sketchFeatureId, const Json& profiles, bool reverse,
                                                           const StateRef& ref) const {
    const Host c(*s_);
    auto sk = c.h.sketchState(sketchFeatureId);
    if (!sk) return sk.error();
    auto st = c.h.state(ref);
    if (!st) return st.error();
    const auto& bodies = (*st)->bodies;
    if (bodies.empty()) return SideMaterial::None;
    std::vector<const sketch::Region*> regions;
    if (profiles.is_string() && profiles.get<std::string>() == "all") {
        for (const auto& r : sk->result.profiles.regions)
            if (r.depth % 2 == 0) regions.push_back(&r);
    } else if (profiles.is_array()) {
        for (const auto& id : profiles)
            if (id.is_string())
                if (const sketch::Region* r = sk->result.profiles.find(id.get<std::string>())) regions.push_back(r);
    }
    std::sort(regions.begin(), regions.end(), [](const sketch::Region* a, const sketch::Region* b) { return a->regionId < b->regionId; });
    std::vector<Point2> probes;
    for (const sketch::Region* r : regions) {
        const sketch::RegionTriangles t = sketch::triangulateRegion(*r, SIDE_PROBE_CHORD);
        for (const auto& tri : t.triangles) {
            std::vector<std::array<Point2, 3>> level{{t.vertices[size_t(tri[0])], t.vertices[size_t(tri[1])], t.vertices[size_t(tri[2])]}};
            for (int step = 0; step < 2; ++step) {
                std::vector<std::array<Point2, 3>> next;
                for (const auto& [a, b, c] : level) {
                    const Point2 ab = (a + b) / 2, bc = (b + c) / 2, ca = (c + a) / 2;
                    next.push_back({a, ab, ca});
                    next.push_back({ab, b, bc});
                    next.push_back({ca, bc, c});
                    next.push_back({ab, bc, ca});
                }
                level = std::move(next);
            }
            for (const auto& [a, b, c] : level) probes.push_back((a + b + c) / 3);
        }
    }
    if (probes.empty()) return SideMaterial::None;
    const size_t k = (probes.size() + SIDE_PROBE_MAX - 1) / SIDE_PROBE_MAX;
    const Vec3 d = sk->frame.normal.normalized() * (reverse ? -1.0 : 1.0);
    int hits = 0, total = 0;
    for (size_t i = 0; i < probes.size(); i += k) {
        const Point3 p = sk->frame.toWorld(probes[i]);
        bool hit = false;
        for (const auto& b : bodies) hit = hit || kernel::geometry(c.k).rayHitsShape(b.shape, p, d, SIDE_PROBE_EPS);
        hits += hit ? 1 : 0;
        ++total;
    }
    return hits == 0 ? SideMaterial::None : hits == total ? SideMaterial::Full : SideMaterial::Partial;
}

Status Features::setSuppressed(const std::string& id, bool value) {
    Host c(*s_);
    if (auto s = c.h.checkNoDrag(); !s) return s;
    if (auto s = requireFeatureHost(*c.d); !s) return s;
    doc::FeaturePtr f = (*c.d).active().find(id);
    if (!f) return notFound(id);
    if (auto s = c.h.checkOwnedFeature(id, false); !s) return s;
    doc::Feature nf = *f;
    nf.suppressed() = value;
    nf.suppressedBy().clear();
    doc::Document nd = replaceFeature((*c.d), nf);
    for (const auto& oid : ownedFollowers((*c.d), id))
        if (const auto of = (*c.d).active().find(oid); of && of->suppressed() != value) {
            doc::Feature on = *of;
            on.suppressed() = value;
            nd = replaceFeature(std::move(nd), on);
        }
    if ((*c.d).active().isAssembly() &&
        (f->type() == doc::FeatureType::Connection || f->type() == doc::FeatureType::Hole || f->type() == doc::FeatureType::TabSlot))
        c.h.materializeConnections(nd, {id});
    return c.h.commit(std::move(nd), "undo.setSuppressed", options(id, {}));
}

Status Features::renameFeature(const std::string& id, const std::string& name) {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    const doc::FeaturePtr f = d->active().find(id);
    if (!f) return notFound(id);
    if (auto s = checkOwnedNotDeleting(*d, id); !s) return s;
    const std::string n = trim(name);
    if (n.empty()) return Error("API_INVALID_NAME").with("name", name);
    doc::Feature nf = *f;
    nf.name() = n;
    return h.commit(replaceFeature(std::move(*d), nf), "undo.renameFeature", subject(id));
}

Status Features::detachOwnedFeature(const std::string& id) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    doc::Document nd = *h.document();
    const doc::FeaturePtr f = nd.active().find(id);
    if (!f) return notFound(id);
    if (f->type() != doc::FeatureType::ConnectionCut || !f->pattern() || f->pattern()->def()["owner"].contains("detached"))
        return badArg("id");
    doc::Feature nf = *f;
    doc::PatternData p = *f->pattern();
    p.def()["owner"]["detached"] = true;
    nf.data() = std::move(p);
    return h.commit(replaceFeature(std::move(nd), nf), "undo.detachOwnedFeature", subject(id));
}

Status Features::moveFeature(const std::string& id, int newIndex) { return moveFeatures({id}, newIndex); }

Status Features::moveFeatures(const std::vector<std::string>& ids, int newIndex) {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    doc::Document& nd = *d;
    auto& feats = nd.active().features();
    std::set<std::string> block;
    for (const auto& id : ids) {
        if (nd.active().indexOf(id) < 0) return notFound(id);
        if (!block.insert(id).second) return badArg("ids");
        if (auto s = checkOwnedNotDeleting(nd, id); !s) return s;
    }
    if (ids.empty()) return badArg("ids");
    {
        const std::set<std::string> original = block;
        for (bool grown = true; grown;) {
            grown = false;
            for (const auto& f : feats) {
                if (!block.count(f->id()) && block.count(ownerOf(*f))) grown = block.insert(f->id()).second || grown;
                const std::string o = ownerOf(*f);
                if (block.count(f->id()) && !o.empty() && nd.active().indexOf(o) >= 0) grown = block.insert(o).second || grown;
            }
        }
        int k = 0, shift = 0;
        for (const auto& f : feats) {
            if (original.count(f->id())) continue;
            if (k++ >= newIndex) break;
            if (block.count(f->id())) ++shift;
        }
        newIndex -= shift;
    }
    std::vector<doc::FeaturePtr> moved, rest;
    for (const auto& f : feats) (block.count(f->id()) ? moved : rest).push_back(f);
    if (newIndex < 0 || newIndex > static_cast<int>(rest.size()))
        return badArg("newIndex").with("actual", double(newIndex)).with("max", double(rest.size()));
    doc::Rollback rollback = nd.active().rollback();
    if (rollback.kind == doc::Rollback::Kind::After) {
        const int marker = nd.active().indexOf(rollback.feature);
        int last = -1;
        for (size_t i = 0; i < rest.size(); ++i)
            if (nd.active().indexOf(rest[i]->id()) <= marker) last = int(i);
        if (newIndex <= last) rollback = {doc::Rollback::Kind::After, rest[size_t(last)]->id()};
        else if (newIndex == last + 1) rollback = {doc::Rollback::Kind::After, moved.back()->id()};
        else if (last >= 0) rollback = {doc::Rollback::Kind::After, rest[size_t(last)]->id()};
        else rollback = {doc::Rollback::Kind::Start, {}};
    }
    rest.insert(rest.begin() + newIndex, moved.begin(), moved.end());
    if (rest == feats) return okStatus();
    std::set<std::pair<std::string, std::string>> before;
    for (size_t i = 0; i < feats.size(); ++i)
        for (const auto& dep : doc::featureDependencies(*feats[i]))
            if (nd.active().indexOf(dep) > static_cast<int>(i)) before.insert({feats[i]->id(), dep});
    feats = std::move(rest);
    nd.active().rollback() = rollback;
    for (size_t i = 0; i < feats.size(); ++i) {
        std::vector<std::string> below;
        for (const auto& dep : doc::featureDependencies(*feats[i])) {
            const int di = nd.active().indexOf(dep);
            if (di > static_cast<int>(i) && !before.count({feats[i]->id(), dep})) below.push_back(dep);
        }
        if (!below.empty()) return Error("API_ORDER_VIOLATION").with("id", feats[i]->id()).with("ids", below);
    }
    if (!nd.active().isAssembly())
        for (auto& fo : nd.active().folders())
            if (!doc::featuresConsecutive(nd.active(), fo.members))
                std::erase_if(fo.members, [&](const std::string& m) { return block.count(m) > 0; });
    const std::string first = moved.front()->id();
    return h.commit(std::move(nd), "undo.moveFeature", subject(first));
}

Status Features::setRollback(const doc::Rollback& r) {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    if (r.kind == doc::Rollback::Kind::After && d->active().indexOf(r.feature) < 0) return notFound(r.feature);
    d->active().rollback() = r;
    return h.commit(std::move(*d), "undo.setRollback");
}

namespace {

bool visibilityObject(const doc::Element& e, const std::string& id) {
    if (const auto f = e.find(id)) {
        using T = doc::FeatureType;
        return f->type() == T::Sketch || f->type() == T::Sketch3d || f->type() == T::Plane || f->type() == T::Axis || f->type() == T::Point;
    }
    const int ai = e.annotationIndex(id);
    return ai >= 0 && e.annotations()[size_t(ai)].value("type", std::string()) != "fit";
}

bool objectExists(const doc::Element& e, const std::string& id) {
    return e.find(id) != nullptr || e.annotationIndex(id) >= 0;
}

doc::TreeFolder* folderById(doc::Element& e, const std::string& id) {
    for (auto& fo : e.folders())
        if (fo.id == id) return &fo;
    return nullptr;
}

Result<std::vector<std::string>> folderMembers(doc::Element& e, const std::vector<std::string>& ids, const std::string& self) {
    if (ids.empty()) return badArg("ids");
    std::set<std::string> seen;
    for (const auto& id : ids) {
        if (!seen.insert(id).second) return badArg("ids");
        if (!doc::isFolderObject(e, id)) return notFound(id);
    }
    std::vector<std::string> members = ids;
    if (!e.isAssembly()) {
        if (!doc::featuresConsecutive(e, ids)) return Error("API_FOLDER_ORDER").with("ids", ids);
        std::sort(members.begin(), members.end(), [&](const std::string& a, const std::string& b) { return e.indexOf(a) < e.indexOf(b); });
    }
    for (auto& fo : e.folders())
        if (fo.id != self) std::erase_if(fo.members, [&](const std::string& m) { return seen.count(m) > 0; });
    std::erase_if(e.folders(), [&](const doc::TreeFolder& fo) { return fo.id != self && fo.members.empty(); });
    return members;
}

}

Status Features::setVisible(const std::vector<std::string>& ids, bool shown) {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    doc::Element& e = d->active();
    if (ids.empty()) return badArg("ids");
    for (const auto& id : ids) {
        if (!objectExists(e, id)) return notFound(id);
        if (!visibilityObject(e, id)) return badArg("ids").with("id", id);
    }
    const auto before = e.visibility();
    for (const auto& id : ids) e.visibility()[id] = shown;
    if (e.visibility() != before) h.writeVisible(std::move(*d));
    return okStatus();
}

Status Features::hideReferenceGeometry() {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    doc::Element& e = d->active();
    const auto before = e.visibility();
    for (const auto& f : e.features())
        if (visibilityObject(e, f->id())) e.visibility()[f->id()] = false;
    for (const auto& a : e.annotations())
        if (const std::string id = a.value("id", std::string()); visibilityObject(e, id)) e.visibility()[id] = false;
    if (e.visibility() != before) h.writeVisible(std::move(*d));
    return okStatus();
}

Result<std::string> Features::createFolder(const std::vector<std::string>& ids, const std::string& name) {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    doc::Element& e = d->active();
    const std::string n = trim(name);
    auto members = folderMembers(e, ids, {});
    if (!members) return members.error();
    if (n.empty()) return Error("API_INVALID_NAME").with("name", name);
    doc::TreeFolder fo;
    fo.id = doc::newFolderId(e);
    fo.name = n;
    fo.members = std::move(*members);
    e.folders().push_back(fo);
    if (auto s = h.commit(std::move(*d), "undo.createFolder"); !s) return s.error();
    return fo.id;
}

Status Features::renameFolder(const std::string& id, const std::string& name) {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    doc::TreeFolder* fo = folderById(d->active(), id);
    if (!fo) return notFound(id);
    const std::string n = trim(name);
    if (n.empty()) return Error("API_INVALID_NAME").with("name", name);
    fo->name = n;
    return h.commit(std::move(*d), "undo.renameFolder");
}

Status Features::setFolderMembers(const std::string& id, const std::vector<std::string>& ids) {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    doc::Element& e = d->active();
    if (!folderById(e, id)) return notFound(id);
    auto members = folderMembers(e, ids, id);
    if (!members) return members.error();
    folderById(e, id)->members = std::move(*members);
    return h.commit(std::move(*d), "undo.setFolderMembers");
}

Status Features::setFolderCollapsed(const std::string& id, bool collapsed) {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    doc::TreeFolder* fo = folderById(d->active(), id);
    if (!fo) return notFound(id);
    if (fo->collapsed == collapsed) return okStatus();
    fo->collapsed = collapsed;
    h.writeVisible(std::move(*d));
    return okStatus();
}

Status Features::setFolderSuppressed(const std::string& id, bool value) {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    const doc::TreeFolder* fo = folderById(d->active(), id);
    if (!fo) return notFound(id);
    for (const auto& m : fo->members)
        if (const auto f = d->active().find(m); f && f->suppressed() != value && h.checkOwnedFeature(m, false)) {
            doc::Feature nf = *f;
            nf.suppressed() = value;
            nf.suppressedBy().clear();
            *d = replaceFeature(std::move(*d), nf);
        }
    return h.commit(std::move(*d), "undo.setSuppressed", subject(id));
}

namespace {

std::vector<std::string> featureDependents(const doc::Element& e, const std::vector<std::string>& ids) {
    std::vector<ElementObject> removed;
    for (const auto& id : ids) removed.push_back({"feature", id, {}});
    std::vector<std::string> out;
    for (const auto& o : deletionDependents(e, removed))
        if (o.kind == "feature") out.push_back(o.id);
    return out;
}

std::vector<std::string> cascadeTargets(const doc::Element& e, const std::vector<std::string>& ids, bool value) {
    std::vector<std::string> out;
    for (const auto& id : featureDependents(e, ids))
        if (const auto f = e.find(id))
            if (value ? !f->suppressed()
                      : f->suppressed() && std::find(ids.begin(), ids.end(), f->suppressedBy()) != ids.end())
                out.push_back(id);
    return out;
}

}

std::vector<std::string> Features::suppressionDependents(const std::vector<std::string>& ids, bool value) const {
    const auto d = ThemeHost(*s_).document();
    return d ? cascadeTargets(d->active(), ids, value) : std::vector<std::string>{};
}

Result<std::vector<std::string>> Features::setSuppressedWithDependents(const std::vector<std::string>& ids, bool value) {
    Host c(*s_);
    if (auto s = c.h.checkNoDrag(); !s) return s.error();
    if (auto s = requireFeatureHost(*c.d); !s) return s.error();
    if (ids.empty()) return Error("API_INVALID_ARGUMENT").with("name", "ids");
    for (size_t i = 0; i < ids.size(); ++i) {
        if (std::find(ids.begin(), ids.begin() + long(i), ids[i]) != ids.begin() + long(i))
            return Error("API_INVALID_ARGUMENT").with("name", "ids");
        if (!c.d->active().find(ids[i])) return notFound(ids[i]);
        if (auto s = c.h.checkOwnedFeature(ids[i], false); !s) return s.error();
    }
    const std::vector<std::string> deps = cascadeTargets(c.d->active(), ids, value);
    std::vector<std::string> all = ids;
    all.insert(all.end(), deps.begin(), deps.end());
    std::map<std::string, std::string> starter;
    if (value)
        for (const auto& id : ids)
            for (const auto& dep : featureDependents(c.d->active(), {id})) starter.emplace(dep, id);
    doc::Document nd = *c.d;
    std::vector<std::string> connections;
    for (size_t i = 0; i < all.size(); ++i) {
        const std::string& id = all[i];
        const doc::FeaturePtr f = c.d->active().find(id);
        const std::string by = value && i >= ids.size() ? starter[id] : std::string();
        if (f->suppressed() != value || f->suppressedBy() != by) {
            doc::Feature nf = *f;
            nf.suppressed() = value;
            nf.suppressedBy() = by;
            nd = replaceFeature(std::move(nd), nf);
        }
        for (const auto& oid : ownedFollowers(*c.d, id))
            if (const auto of = nd.active().find(oid); of && of->suppressed() != value) {
                doc::Feature on = *of;
                on.suppressed() = value;
                nd = replaceFeature(std::move(nd), on);
            }
        if (f->type() == doc::FeatureType::Connection || f->type() == doc::FeatureType::Hole || f->type() == doc::FeatureType::TabSlot)
            connections.push_back(id);
    }
    if (c.d->active().isAssembly() && !connections.empty()) c.h.materializeConnections(nd, connections);
    if (auto s = c.h.commit(std::move(nd), "undo.setSuppressedWithDependents", subject(ids.front())); !s) return s.error();
    return deps;
}

Status Features::dissolveFolder(const std::string& id) {
    ThemeHost h(*s_);
    auto d = editable(h);
    if (!d) return d.error();
    auto& folders = d->active().folders();
    const auto n = std::erase_if(folders, [&](const doc::TreeFolder& fo) { return fo.id == id; });
    if (n == 0) return notFound(id);
    return h.commit(std::move(*d), "undo.dissolveFolder");
}

bool Features::featureReferenced(const std::string& featureId) const {
    const auto d = ThemeHost(*s_).document();
    if (!d->active().find(featureId)) return false;
    for (const auto& f : d->active().features())
        if (f->id() != featureId && doc::featureDependencies(*f).count(featureId)) return true;
    return false;
}

Result<Json> Features::featureDefinition(const std::string& featureId) const {
    const auto d = ThemeHost(*s_).document();
    const auto f = d->active().find(featureId);
    if (!f) return notFound(featureId);
    Json def = doc::featureToJsonValue(*f);
    for (const char* k : {"id", "name", "suppressed", "suppressedBy"}) def.erase(k);
    return def;
}

std::vector<std::string> Features::visibleSketches() const {
    return regen::visibleSketchIds(ThemeHost(*s_).document()->active());
}

bool Features::isToolFeature(doc::FeatureType t) { return doc::isToolFeature(t); }

bool Features::isPatternSource(doc::FeatureType t) { return doc::isPatternSource(t); }

}
