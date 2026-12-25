// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/regen.h"
#include "regen/looks.h"
#include "regen/sketch_free_curve.h"
#include "regen/section_cut.h"
#include "regen/eval_common.h"
#include "regen/resolve_axis.h"
#include "regen/flat_pattern.h"
#include "kernel/surface_axis.h"
#include "regen/hole_tables.h"

#include "base_geom/tolerance.h"

#include "base_util/files.h"
#include "base_ids/hash.h"
#include "base_ids/ids.h"
#include "base_util/number_format.h"
#include "base_geom/spline.h"
#include "base_geom/geom2.h"
#include "base_util/thread.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_measure.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <atomic>
#include <exception>
#include <cstdint>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <thread>

namespace construe::regen {

namespace {
std::string partColor(const doc::Element& el) {
    if (el.color()) return *el.color();
    if (el.material() && el.material()->contains("color") && (*el.material())["color"].is_string()) return (*el.material())["color"].get<std::string>();
    return {};
}
std::string partHatch(const doc::Element& el) {
    if (el.material() && el.material()->contains("hatch") && (*el.material())["hatch"].is_string()) return (*el.material())["hatch"].get<std::string>();
    return {};
}
}

namespace {
DrawingModelExtras& modelExtras() {
    static DrawingModelExtras f;
    return f;
}
}

void setDrawingModelExtras(DrawingModelExtras f) { modelExtras() = std::move(f); }

namespace {

bool rivetEntry(const doc::Document& d, const InstanceEntry& e) {
    if (!doc::isLibraryRef(e.file)) return false;
    const doc::LibraryPart* lp = d.libraryPart(doc::libraryRefId(e.file));
    return lp && (lp->kind == "rivet" || lp->kind == "countersunkRivet");
}

std::set<std::string> omittedRivets(const doc::Document& d, const AssemblyState& as) {
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> rows;
    for (const auto& e : as.instances) {
        if (!e.state || e.suppressed || e.hidden || e.error || !rivetEntry(d, e)) continue;
        const size_t slash = e.path.rfind('/');
        rows[{slash == std::string::npos ? std::string() : e.path.substr(0, slash), e.file}].push_back(e.path);
    }
    std::set<std::string> out;
    for (const auto& [key, paths] : rows)
        for (size_t i = 1; i + 1 < paths.size(); ++i) out.insert(paths[i]);
    return out;
}

OmittedAxis rivetAxis(const kernel::Kernel& k, const InstanceEntry& e) {
    BBox3 box;
    for (const auto& b : e.state->bodies) box.extend(kernel::measure(k).bbox(b.shape));
    OmittedAxis a;
    a.origin = e.world.apply(Point3::Zero());
    a.dir = e.world.applyDir(Vec3::UnitZ()).normalized();
    if (!box.isEmpty()) {
        a.t0 = box.min().z(), a.t1 = box.max().z();
        a.radius = std::max({std::abs(box.min().x()), std::abs(box.max().x()), std::abs(box.min().y()), std::abs(box.max().y())});
    }
    return a;
}

bool sameLooks(const std::shared_ptr<const appearance::Looks>& a, const std::shared_ptr<const appearance::Looks>& b) {
    if (a == b) return true;
    if (!a || !b) return false;
    return looksKey(*a) == looksKey(*b);
}
}

bool sameDrawingModels(const std::map<std::string, DrawingModel>& a, const std::map<std::string, DrawingModel>& b) {
    if (a.size() != b.size()) return false;
    const auto sameMotion = [](const kernel::Motion& x, const kernel::Motion& y) { return x.r == y.r && x.t == y.t; };
    const auto sameCut = [](const DrawingCutFace& x, const DrawingCutFace& y) { return x.body == y.body && x.normal == y.normal && x.loops == y.loops; };
    for (auto ia = a.begin(), ib = b.begin(); ia != a.end(); ++ia, ++ib) {
        const DrawingModel &x = ia->second, &y = ib->second;
        if (ia->first != ib->first || x.error || y.error || x.state != y.state || x.assembly != y.assembly || x.modelDoc != y.modelDoc ||
            x.modelResult != y.modelResult || x.colors != y.colors || !sameLooks(x.looks, y.looks) || x.hatches != y.hatches || x.bodyInstances != y.bodyInstances ||
            x.partKeys != y.partKeys || x.welds != y.welds || x.bodies.size() != y.bodies.size() || x.cutFaces.size() != y.cutFaces.size())
            return false;
        for (size_t i = 0; i < x.bodies.size(); ++i)
            if (!(x.bodies[i].shape == y.bodies[i].shape) || !sameMotion(x.bodies[i].motion, y.bodies[i].motion)) return false;
        for (size_t i = 0; i < x.cutFaces.size(); ++i)
            if (!sameCut(x.cutFaces[i], y.cutFaces[i])) return false;
    }
    return true;
}

std::string drawingModelKey(const std::string& absFile, const std::string& element) { return absFile + "#" + element; }

std::string drawingModelElement(const std::string& element, bool exploded) { return exploded ? element + "#exploded" : element; }

namespace {
std::string viewBaseElement(const doc::DrawingView& v) {
    const std::string e = drawingModelElement(v.refElement(), v.exploded());
    return (v.exploded() && !v.explodedView().empty() ? e + ":" + v.explodedView() : e) + (v.fullImage() ? "#full" : "");
}
}

std::string viewModelKeyElement(const doc::DrawingView& v) { return drawingVariantElement(viewBaseElement(v), drawingViewVariants(v).main); }

std::string drawingModelElement(const doc::DrawingView& base) { return viewModelKeyElement(base); }

std::string drawingVariantElement(const std::string& modelElement, const DrawingVariant& v) {
    if (v.empty()) return modelElement;
    std::string out = modelElement + "#v:";
    if (v.simplified) out += "s";
    if (!v.hide.empty()) {
        std::vector<std::string> ids = v.hide;
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        out += ";h=";
        for (size_t i = 0; i < ids.size(); ++i) out += (i ? "," : "") + ids[i];
    }
    if (!v.mate.empty()) out += ";m=" + v.mate + "=" + v.value;
    return out;
}

DrawingViewVariants drawingViewVariants(const doc::DrawingView& base) {
    DrawingViewVariants out;
    out.main.simplified = base.simplified();
    out.main.hide = base.omit();
    out.main.hide.insert(out.main.hide.end(), base.environment().begin(), base.environment().end());
    if (!base.environment().empty()) {
        DrawingVariant e = out.main;
        e.hide = base.omit();
        out.environment = e;
    }
    if (base.extreme()) {
        DrawingVariant x = out.main;
        x.mate = base.extreme()->mate, x.value = base.extreme()->value;
        out.extreme = x;
    }
    return out;
}

std::string drawingViewElement(const doc::DrawingView& base) { return viewModelKeyElement(base); }

std::string drawingSectionsElement(const std::string& modelElement, const std::optional<std::vector<std::string>>& sections) {
    std::string out = modelElement + "#sections";
    if (!sections) return out;
    std::vector<std::string> ids = *sections;
    std::sort(ids.begin(), ids.end());
    out += ':';
    for (size_t i = 0; i < ids.size(); ++i) out += (i ? "," : "") + ids[i];
    return out;
}

std::string drawingInstancesElement(const std::string& modelElement, int shown) {
    return modelElement + "#instances:" + std::to_string(shown);
}

namespace {
int viewPatternShow(const doc::Sheet& sh, const std::string& viewId) {
    const doc::DrawingView* v = nullptr;
    std::string id = viewId;
    for (size_t guard = 0; guard <= sh.views().size(); ++guard) {
        const int i = sh.viewIndex(id);
        if (i < 0) return 1;
        v = &sh.views()[size_t(i)];
        if (v->kind() != "detail") break;
        id = v->parent();
    }
    if (!v || v->patternShow() == "all") return 0;
    return v->patternShow() == "two" ? 2 : 1;
}

bool instancesDocument(const doc::Document& modelDoc, const PartResult& r, int shown, doc::Document& out) {
    if (!r.final) return false;
    out = modelDoc;
    bool any = false;
    for (auto& fp : out.active().features()) {
        if (!fp) continue;
        const doc::Feature& f = *fp;
        if (f.type() != doc::FeatureType::Pattern || f.suppressed()) continue;
        const doc::PatternData* pd = f.pattern();
        if (!pd || pd->def().value("body", false)) continue;
        if (!pd->def().contains("features") || !pd->def()["features"].is_array() || pd->def()["features"].size() != 1) continue;
        if (auto st = r.featureStatus.find(f.id()); st != r.featureStatus.end() && st->second.status == FeatureStatus::Error) continue;
        const auto it = r.final->patterns.find(f.id());
        if (it == r.final->patterns.end() || it->second.size() < 2) continue;
        auto copy = std::make_shared<doc::Feature>(f);
        Json& def = std::get<doc::PatternData>(copy->data()).def();
        Json skip = def.contains("skip") && def["skip"].is_array() ? def["skip"] : Json::array();
        for (size_t i = size_t(shown - 1); i < it->second.size(); ++i) skip.push_back(it->second[i].first);
        def["skip"] = skip;
        fp = copy;
        any = true;
    }
    return any;
}

std::vector<size_t> skippedPatternBodies(const doc::Element& assembly, const DrawingModel& m, int shown) {
    std::set<std::string> ids;
    for (const auto& p : assembly.patterns()) ids.insert(p.id());
    std::map<std::string, std::vector<std::string>> children;
    std::vector<std::string> childOf(m.bodies.size());
    for (size_t i = 0; i < m.bodies.size() && i < m.bodyInstances.size(); ++i) {
        const std::string& path = m.bodyInstances[i];
        const size_t a = path.find('/');
        if (a == std::string::npos || !ids.count(path.substr(0, a))) continue;
        const size_t b = path.find('/', a + 1);
        const std::string child = path.substr(0, b);
        auto& list = children[path.substr(0, a)];
        if (std::find(list.begin(), list.end(), child) == list.end()) list.push_back(child);
        childOf[i] = child;
    }
    std::set<std::string> skipped;
    for (const auto& [p, list] : children)
        if (list.size() >= 2)
            for (size_t k = size_t(shown - 1); k < list.size(); ++k) skipped.insert(list[k]);
    std::vector<size_t> out;
    for (size_t i = 0; i < childOf.size(); ++i)
        if (!childOf[i].empty() && skipped.count(childOf[i])) out.push_back(i);
    return out;
}

DrawingModel withoutBodies(const DrawingModel& m, const std::vector<size_t>& drop) {
    DrawingModel out = m;
    auto erase = [&](auto& v) {
        for (size_t k = drop.size(); k-- > 0;)
            if (drop[k] < v.size()) v.erase(v.begin() + std::ptrdiff_t(drop[k]));
    };
    erase(out.bodies), erase(out.colors), erase(out.hatches), erase(out.bodyInstances), erase(out.partKeys), erase(out.weldHosts);
    if (m.looks) {
        auto looks = std::make_shared<appearance::Looks>(*m.looks);
        erase(looks->bodies);
        out.looks = looks;
    }
    out.welds.clear();
    for (const auto& w : m.welds) {
        if (std::binary_search(drop.begin(), drop.end(), w.body)) continue;
        DrawingWeld x = w;
        x.body -= size_t(std::lower_bound(drop.begin(), drop.end(), w.body) - drop.begin());
        out.welds.push_back(x);
    }
    return out;
}

std::pair<uint64_t, size_t> drawingModelFingerprint(const doc::Document& pd, const std::string& file, const LinkMap* links,
                                                    std::vector<std::shared_ptr<const void>>& keep) {
    Json j = doc::documentToJsonValue(pd);
    j.erase("counters");
    if (auto it = j.find("elements"); it != j.end() && it->is_array()) {
        Json kept = Json::array();
        for (auto& e : *it)
            if (!(e.is_object() && e.contains("kind") && (e["kind"] == "drawing" || e["kind"] == "specification"))) kept.push_back(std::move(e));
        *it = std::move(kept);
    }
    std::string text = j.dump();
    text += '\x1F' + pd.activeElement() + '\x1F' + file;
    if (links)
        for (const auto& [key, ld] : *links) {
            text += '\x1F' + key + '\x1E' + std::to_string(reinterpret_cast<std::uintptr_t>(ld.doc));
            if (ld.error) text += '\x1E' + ld.error->code;
            if (ld.keep) keep.push_back(ld.keep);
        }
    return {hash64(text), text.size()};
}
}

namespace {
bool groovePackage(const std::string& package) {
    static const char* const LIST[] = {"thread-undercut", "grinding-groove", "shaper-groove", "grinding-groove-gb", "lube-groove-gb"};
    return std::any_of(std::begin(LIST), std::end(LIST), [&](const char* p) { return package == p; });
}
bool grooveKind(const std::string& kind) { return kind == "retainingRingShaft" || kind == "retainingRingBore"; }

void suppress(doc::FeaturePtr& f) {
    auto c = std::make_shared<doc::Feature>(*f);
    c->suppressed() = true;
    f = c;
}

void suppressSmallElements(doc::Document& d) {
    std::set<std::pair<std::string, std::string>> grooves;
    for (auto& el : d.elements())
        for (auto& f : el.features()) {
            if (!f || f->suppressed()) continue;
            if (f->type() == doc::FeatureType::Chamfer || f->type() == doc::FeatureType::Fillet) {
                suppress(f);
                continue;
            }
            if (f->type() != doc::FeatureType::Connection || !f->pattern()) continue;
            const std::string sol = f->pattern()->def().value("solution", std::string());
            for (const auto& sc : d.solutions())
                if (sc.id == sol && groovePackage(sc.package)) {
                    grooves.insert({el.id(), f->id()});
                    suppress(f);
                    break;
                }
        }
    auto libraryKind = [&](const std::string& assembly, const std::string& instance) -> std::string {
        const int ai = d.elementIndex(assembly);
        if (ai < 0) return {};
        for (const auto& in : d.elements()[size_t(ai)].instances())
            if (in.id() == instance && doc::isLibraryRef(in.refFile()))
                if (const doc::LibraryPart* lp = d.libraryPart(doc::libraryRefId(in.refFile()))) return lp->kind;
        return {};
    };
    for (auto& el : d.elements())
        for (auto& f : el.features()) {
            if (!f || f->suppressed() || f->type() != doc::FeatureType::ConnectionCut || !f->pattern()) continue;
            const Json owner = f->pattern()->def().value("owner", Json::object());
            if (!owner.is_object() || !owner.value("file", std::string()).empty()) continue;
            const std::string assembly = owner.value("assembly", std::string()), connection = owner.value("connection", std::string());
            const bool library = owner.value("library", false);
            if (library ? grooveKind(libraryKind(assembly, connection)) : grooves.count({assembly, connection}) > 0) suppress(f);
        }
    for (auto& lp : d.libraryParts())
        if (lp.document) {
            auto c = std::make_shared<doc::Document>(*lp.document);
            suppressSmallElements(*c);
            lp.document = c;
        }
}
}

namespace {
struct CylFace {
    int face = -1;
    Point3 a = Point3::Zero();
    Vec3 d = Vec3::UnitZ();
    double r = 0, t0 = 0, t1 = 0;
    bool convex = true;
};
std::vector<CylFace> cylinderFaces(const kernel::Kernel& k, const kernel::Shape& s) {
    std::vector<CylFace> out;
    const int n = kernel::topology(k).counts(s).faces;
    for (int f = 0; f < n; ++f) {
        const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(s, f);
        if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
        CylFace c{f, si.point, si.dir.normalized(), si.radius, 1e300, -1e300, si.convex};
        for (int e : kernel::topology(k).faceEdges(s, f)) {
            const double t = (kernel::measure(k).edgeMidpoint(s, e) - c.a).dot(c.d);
            c.t0 = std::min(c.t0, t), c.t1 = std::max(c.t1, t);
        }
        if (c.t1 > c.t0) out.push_back(c);
    }
    return out;
}

std::vector<int> grooveFaces(const kernel::Kernel& k, const kernel::Shape& s) {
    std::vector<int> out;
    const kernel::CanonicalTopology topo = kernel::canonicalTopology(k, s);
    auto circlesOf = [&](int face) {
        std::vector<std::pair<kernel::CurveInfo, int>> res;
        for (size_t li = 0; li < topo.logicalEdges.size(); ++li) {
            const auto [f1, f2] = topo.logicalEdges[li].faces;
            if (f1 != face && f2 != face) continue;
            const kernel::CurveInfo ci = kernel::geometry(k).edgeCurve(s, int(li));
            if (ci.kind == kernel::CurveInfo::Kind::Circle) res.push_back({ci, f1 == face ? f2 : f1});
        }
        return res;
    };
    for (const CylFace& c : cylinderFaces(k, s)) {
        if (c.t1 - c.t0 > DRAWING_GROOVE_MAX_WIDTH + 1e-9) continue;
        std::vector<int> rings;
        double depth = 1e300;
        for (const auto& [ci, p] : circlesOf(c.face)) {
            if (p < 0 || 1 - std::abs(ci.axis.normalized().dot(c.d)) > 1e-6) continue;
            const kernel::SurfaceInfo ps = kernel::geometry(k).faceSurface(s, p);
            if (ps.kind != kernel::SurfaceInfo::Kind::Plane || 1 - std::abs(ps.dir.normalized().dot(c.d)) > 1e-6) continue;
            double R = c.r;
            for (const auto& [pc, q] : circlesOf(p))
                if (std::abs(pc.radius - c.r) > 1e-9) R = pc.radius;
            const double dr = c.convex ? R - c.r : c.r - R;
            if (dr <= 1e-9) continue;
            depth = std::min(depth, dr);
            if (std::find(rings.begin(), rings.end(), p) == rings.end()) rings.push_back(p);
        }
        if (rings.size() != 2 || depth > DRAWING_GROOVE_MAX_DEPTH + 1e-9) continue;
        out.push_back(c.face);
        out.insert(out.end(), rings.begin(), rings.end());
    }
    return out;
}

kernel::Motion inverseOf(const kernel::Motion& m) {
    const Eigen::Matrix3d R = rotationOf(m);
    kernel::Motion out;
    const Eigen::Matrix3d Rt = R.transpose();
    for (int i = 0; i < 9; ++i) out.r[size_t(i)] = Rt(i / 3, i % 3);
    out.t = -(Rt * m.t);
    return out;
}

void simplifyDrawnBodies(const kernel::Kernel& k, std::vector<kernel::PlacedShape>& bodies) {
    for (auto& b : bodies) {
        const std::vector<int> faces = grooveFaces(k, b.shape);
        if (faces.empty()) continue;
        if (auto r = kernel::booleans(k).removeFaces(b.shape, faces)) b.shape = r->shape;
    }
    struct World {
        size_t body;
        CylFace c;
    };
    std::vector<World> all;
    for (size_t i = 0; i < bodies.size(); ++i) {
        const Eigen::Matrix3d R = rotationOf(bodies[i].motion);
        for (CylFace c : cylinderFaces(k, bodies[i].shape)) {
            c.a = R * c.a + bodies[i].motion.t;
            c.d = R * c.d;
            all.push_back({i, c});
        }
    }
    for (const World& rod : all) {
        if (!rod.c.convex) continue;
        for (const World& hole : all) {
            if (hole.c.convex || hole.body == rod.body) continue;
            const double gap = hole.c.r - rod.c.r;
            if (gap <= 1e-9 || gap > DRAWING_GAP_MAX + 1e-9) continue;
            if (1 - std::abs(rod.c.d.dot(hole.c.d)) > 1e-9 || (hole.c.a - rod.c.a).cross(rod.c.d).norm() > 1e-6) continue;
            const double s = rod.c.d.dot(hole.c.d) > 0 ? 1.0 : -1.0, off = (hole.c.a - rod.c.a).dot(rod.c.d);
            const double h0 = off + s * hole.c.t0, h1 = off + s * hole.c.t1;
            const double t0 = std::max(rod.c.t0, std::min(h0, h1)), t1 = std::min(rod.c.t1, std::max(h0, h1));
            if (t1 - t0 <= 1e-6) continue;
            Vec3 u = rod.c.d.unitOrthogonal();
            kernel::Profile prof;
            prof.plane.origin = rod.c.a;
            prof.plane.x = u;
            prof.plane.y = rod.c.d;
            prof.plane.normal = u.cross(rod.c.d);
            const Point3 q[4] = {rod.c.a + rod.c.r * u + t0 * rod.c.d, rod.c.a + hole.c.r * u + t0 * rod.c.d, rod.c.a + hole.c.r * u + t1 * rod.c.d,
                                 rod.c.a + rod.c.r * u + t1 * rod.c.d};
            for (int i = 0; i < 4; ++i) {
                kernel::Segment3 seg;
                seg.id = "g" + std::to_string(i);
                seg.p1 = q[i], seg.p2 = q[(i + 1) % 4];
                prof.outer.segments.push_back(seg);
            }
            auto tube = kernel::build(k).revolve(prof, kernel::Axis{rod.c.a, rod.c.d}, kernel::RevolveExtent{});
            if (!tube) continue;
            auto local = kernel::build(k).transform(tube->shape, inverseOf(bodies[rod.body].motion));
            if (!local) continue;
            if (auto u2 = kernel::booleans(k).boolean(kernel::BoolKind::Union, bodies[rod.body].shape, local->shape)) bodies[rod.body].shape = u2->shape;
        }
    }
}
}

bool RegenEngine::drawingModels(const doc::Document& d, PartResult& res, uint64_t revision, const Cancel* cancel, const LinkMap* links,
                                const std::string& selfPath) {
    std::map<std::string, CachedDrawingModel> nextCache;
    for (const auto& sh : d.active().sheets())
        for (const auto& v : sh.views()) {
            if (v.kind() != "base") continue;
            const DrawingViewVariants vv = drawingViewVariants(v);
            std::vector<DrawingVariant> variants{vv.main};
            if (vv.environment) variants.push_back(*vv.environment);
            if (vv.extreme) variants.push_back(*vv.extreme);
            for (const DrawingVariant& var : variants) {
            const std::string abs = v.refFile().empty() ? std::string() : linkPath(parentDir(selfPath), v.refFile());
            const std::string key = drawingModelKey(abs, drawingVariantElement(viewBaseElement(v), var));
            if (res.models.count(key)) continue;
            DrawingModel& m = res.models[key];
            const doc::Document* D = &d;
            std::string file = selfPath;
            if (!v.refFile().empty()) {
                const LinkedDoc* ld = nullptr;
                if (links)
                    if (auto it = links->find(abs); it != links->end()) ld = &it->second;
                if (!ld || (!ld->doc && !ld->error)) {
                    m.error = Error("ASM_FILE_NOT_FOUND").with("path", v.refFile());
                    continue;
                }
                if (ld->error) {
                    Error er = *ld->error;
                    er.with("path", v.refFile());
                    m.error = er;
                    continue;
                }
                D = static_cast<const doc::Document*>(ld->doc);
                file = abs;
            }
            const int ei = D->elementIndex(v.refElement());
            if (ei < 0) {
                Error er("DRAWING_VIEW_MODEL_NOT_FOUND");
                er.with("element", v.refElement());
                if (!v.refFile().empty()) er.with("file", v.refFile());
                m.error = er;
                continue;
            }
            const doc::Element& ref = D->elements()[size_t(ei)];
            if (ref.isDrawing() || ref.isSpecification()) {
                m.error = Error("DRAWING_VIEW_MODEL_INVALID").with("element", v.refElement());
                continue;
            }
            doc::Document pd = *D;
            pd.activeElement() = ref.id();
            if (ref.isAssembly()) {
                auto& views = pd.active().explodedViews();
                if (v.exploded() && views.empty()) views.emplace_back();
                const int chosen = v.explodedView().empty() ? 0 : std::max(0, pd.active().explodedViewIndex(v.explodedView()));
                for (size_t i = 0; i < views.size(); ++i) views[i].active() = v.exploded() && int(i) == chosen;
            }
            const LinkMap* vlinks = links;
            LinkMap simplifiedLinks;
            if (ref.isAssembly()) {
                for (auto& in : pd.active().instances())
                    if (std::find(var.hide.begin(), var.hide.end(), in.id()) != var.hide.end()) in.hidden() = true;
                if (!var.mate.empty())
                    for (auto& mt : pd.active().mates())
                        if (mt.id() == var.mate) mt.value() = var.value;
                if (var.simplified) {
                    suppressSmallElements(pd);
                    if (links) {
                        simplifiedLinks = *links;
                        for (auto& [path, ld] : simplifiedLinks)
                            if (ld.doc) {
                                auto c = std::make_shared<doc::Document>(*static_cast<const doc::Document*>(ld.doc));
                                suppressSmallElements(*c);
                                ld.doc = c.get();
                                ld.keep = c;
                            }
                        vlinks = &simplifiedLinks;
                    }
                }
            }
            CachedDrawingModel entry;
            if (recording_ && !capture_) {
                std::tie(entry.fingerprint, entry.fingerprintSize) = drawingModelFingerprint(pd, file, vlinks, entry.keep);
                if (auto c = drawingModelCache_.find(key); c != drawingModelCache_.end() && c->second.fingerprint == entry.fingerprint &&
                                                           c->second.fingerprintSize == entry.fingerprintSize) {
                    for (const auto& [k, r] : c->second.entries) record(k, r);
                    m = c->second.model;
                    nextCache[key] = c->second;
                    continue;
                }
            }
            ++drawingModelBuilds_;
            std::optional<PartResult> pr;
            {
                const bool capturing = recording_ && !capture_;
                if (capturing) capture_ = &entry.entries;
                pr = regenerate(pd, revision, cancel, false, vlinks, file);
                if (capturing) capture_ = nullptr;
            }
            if (!pr) return false;
            m.state = pr->final;
            if (pr->assembly && pr->final) {
                std::shared_ptr<PartState> st;
                for (const auto& e : pr->assembly->instances) {
                    if ((e.connection.empty() && e.frame.empty()) || !e.state || e.suppressed || e.hidden || e.error) continue;
                    if (!st) st = std::make_shared<PartState>(*pr->final);
                    appendInstanceState(k_, *st, e.path, *e.state, e.world);
                }
                if (st) m.state = st;
            }
            if (v.exploded() && pr->assembly && pr->final) {
                auto st = std::make_shared<PartState>(*pr->final);
                st->bodies.clear();
                st->names = decltype(st->names){};
                for (const auto& e : pr->assembly->instances) {
                    if (!e.state || e.suppressed || e.hidden || e.error) continue;
                    appendInstanceState(k_, *st, e.path, *e.state, e.world);
                }
                m.state = st;
            }
            auto looks = std::make_shared<appearance::Looks>();
            if (pr->assembly) {
                const std::set<std::string> omitted = v.fullImage() ? std::set<std::string>() : omittedRivets(pd, *pr->assembly);
                for (const auto& e : pr->assembly->instances) {
                    if (!e.state || e.suppressed || e.hidden || e.error) continue;
                    if (omitted.count(e.path)) {
                        m.omittedAxes.push_back(rivetAxis(k_, e));
                        continue;
                    }
                    appendEntryLooks(*looks, pd, *pr->assembly, links, e, e.world);
                    const kernel::Motion mo = toKernel(e.world);
                    const doc::Document* ed = &pd;
                    if (!e.file.empty()) {
                        ed = nullptr;
                        if (links)
                            if (auto it = links->find(e.file); it != links->end() && it->second.doc) ed = static_cast<const doc::Document*>(it->second.doc);
                        if (!ed && doc::isLibraryRef(e.file))
                            if (const doc::LibraryPart* lp = pd.libraryPart(doc::libraryRefId(e.file)))
                                ed = lp->document.get();
                    }
                    const int pi = ed ? ed->elementIndex(e.element) : -1;
                    std::string color = pi >= 0 ? partColor(ed->elements()[size_t(pi)]) : std::string();
                    const std::string hatch = pi >= 0 ? partHatch(ed->elements()[size_t(pi)]) : std::string();
                    const std::string top = topInstanceOf(e.path);
                    for (const auto& in : pd.active().instances())
                        if (in.id() == top && in.color()) color = *in.color();
                    for (const auto& b : e.state->bodies) {
                        m.bodies.push_back({b.shape, mo});
                        m.colors.push_back(color);
                        m.hatches.push_back(hatch);
                        m.bodyInstances.resize(m.bodies.size() - 1);
                        m.bodyInstances.push_back(e.path);
                        m.partKeys.resize(m.bodies.size() - 1);
                        m.partKeys.push_back(e.file + "#" + e.element);
                    }
                }
                if (!v.exploded() && modelExtras()) modelExtras()(k_, pd, *pr, links, m);
                if (var.simplified) simplifyDrawnBodies(k_, m.bodies);
            } else {
                if (auto pl = partLooks(pd, ref, *pr->final)) *looks = *pl;
                for (const auto& b : pr->final->bodies) {
                    m.bodies.push_back({b.shape, {}});
                    m.colors.push_back(partColor(ref));
                    m.hatches.push_back(partHatch(ref));
                    m.partKeys.push_back("body:" + b.id);
                }
            }
            m.looks = looks;
            m.assembly = pr->assembly;
            m.modelResult = std::make_shared<const PartResult>(std::move(*pr));
            m.modelDoc = std::make_shared<const doc::Document>(std::move(pd));
            if (entry.fingerprintSize > 0) {
                entry.model = m;
                nextCache[key] = std::move(entry);
            }
            }
        }
    for (const auto& sh : d.active().sheets())
        for (const auto& view : sh.views()) {
            const doc::DrawingView* bv = doc::chainBaseView(sh, view.id());
            if (!bv || bv->flat()) continue;
            const int shown = viewPatternShow(sh, view.id());
            if (shown == 0) continue;
            const std::string abs = bv->refFile().empty() ? std::string() : linkPath(parentDir(selfPath), bv->refFile());
            const std::string element = viewModelKeyElement(*bv);
            const std::string baseKey = drawingModelKey(abs, element);
            const std::string ikey = drawingModelKey(abs, drawingInstancesElement(element, shown));
            if (res.models.count(ikey)) continue;
            const auto it = res.models.find(baseKey);
            if (it == res.models.end() || it->second.error || !it->second.modelDoc || !it->second.modelResult) continue;
            const auto cached = nextCache.find(baseKey);
            if (cached != nextCache.end())
                if (const auto vit = cached->second.variants.find(ikey); vit != cached->second.variants.end()) {
                    res.models[ikey] = vit->second;
                    continue;
                }
            const DrawingModel& base = it->second;
            std::optional<DrawingModel> variant;
            if (base.assembly) {
                const auto drop = skippedPatternBodies(base.modelDoc->active(), base, shown);
                if (!drop.empty()) variant = withoutBodies(base, drop);
            } else {
                doc::Document vd;
                if (instancesDocument(*base.modelDoc, *base.modelResult, shown, vd)) {
                    std::optional<PartResult> pr;
                    {
                        const bool capturing = recording_ && !capture_ && cached != nextCache.end();
                        if (capturing) capture_ = &cached->second.entries;
                        pr = regenerate(vd, revision, cancel, false, links, bv->refFile().empty() ? selfPath : abs);
                        if (capturing) capture_ = nullptr;
                    }
                    if (!pr) return false;
                    DrawingModel m = base;
                    m.state = pr->final;
                    m.bodies.clear(), m.colors.clear(), m.hatches.clear(), m.partKeys.clear();
                    const doc::Element& ref = vd.active();
                    if (pr->final)
                        for (const auto& b : pr->final->bodies) {
                            m.bodies.push_back({b.shape, {}});
                            m.colors.push_back(partColor(ref));
                            m.hatches.push_back(partHatch(ref));
                            m.partKeys.push_back("body:" + b.id);
                        }
                    auto looks = std::make_shared<appearance::Looks>();
                    if (pr->final)
                        if (auto pl = partLooks(vd, ref, *pr->final)) *looks = *pl;
                    m.looks = looks;
                    m.modelResult = std::make_shared<const PartResult>(std::move(*pr));
                    m.modelDoc = std::make_shared<const doc::Document>(std::move(vd));
                    variant = std::move(m);
                }
            }
            if (!variant) continue;
            if (cached != nextCache.end()) {
                DrawingModel kept = *variant;
                kept.modelDoc.reset(), kept.modelResult.reset();
                cached->second.variants[ikey] = kept;
            }
            res.models[ikey] = std::move(*variant);
        }
    for (const auto& sh : d.active().sheets())
        for (const auto& view : sh.views()) {
            const doc::DrawingView* bv = doc::chainBaseView(sh, view.id());
            if (!bv) continue;
            const doc::DrawingView& v = *bv;
            const auto list = doc::viewSectionsList(sh, view.id());
            const std::string abs = v.refFile().empty() ? std::string() : linkPath(parentDir(selfPath), v.refFile());
            std::string element = viewModelKeyElement(v);
            if (const int shown = viewPatternShow(sh, view.id()); shown > 0 && !v.flat())
                if (res.models.count(drawingModelKey(abs, drawingInstancesElement(element, shown))))
                    element = drawingInstancesElement(element, shown);
            const std::string vkey = drawingModelKey(abs, drawingSectionsElement(element, list));
            if (res.models.count(vkey)) continue;
            const std::string baseKey = drawingModelKey(abs, element);
            const auto it = res.models.find(baseKey);
            if (it == res.models.end()) continue;
            const auto cached = nextCache.find(baseKey);
            if (cached != nextCache.end())
                if (const auto vit = cached->second.variants.find(vkey); vit != cached->second.variants.end()) {
                    res.models[vkey] = vit->second;
                    continue;
                }
            DrawingModel cm = it->second;
            if (!cm.error && cm.modelDoc && cm.modelResult) {
                const auto ids = doc::effectiveViewSections(cm.modelDoc->active(), list);
                if (!ids.empty()) cutDrawingModel(k_, *cm.modelDoc, *cm.modelResult, ids, cm);
            }
            cm.modelDoc.reset();
            cm.modelResult.reset();
            if (cached != nextCache.end()) cached->second.variants[vkey] = cm;
            res.models[vkey] = std::move(cm);
        }
    for (auto& [key, m] : res.models) m.modelDoc.reset(), m.modelResult.reset();
    if (recording_ && !capture_) drawingModelCache_ = std::move(nextCache);
    return true;
}

}
