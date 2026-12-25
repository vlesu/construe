// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_annotations/annotations.h"

#include "api_annotations/annotation_record.h"

#include "api/core.h"
#include "api/errors.h"
#include "api/model_lookup.h"
#include "api/theme_host.h"
#include "base_geom/constants.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/specs.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/shape.h"
#include "regen/assembly_model.h"
#include "regen/inactive.h"
#include "regen/names.h"
#include "regen/part_model.h"
#include "sketch/data.h"
#include "sketch/sketch.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace construe::api_annotations {

using api::invalidDefinition;
using api::notFound;
using api::ThemeHost;

namespace {

bool partLike(const doc::Element& el) { return !el.isDrawing() && !el.isSpecification(); }

Status requireModel(const doc::Document& d) {
    const doc::Element& a = d.active();
    if (!partLike(a)) return api::notPart(a.id());
    return okStatus();
}

bool assemblyFaceRef(const doc::Element& el, const std::string& ref) {
    const naming::PathName pn = naming::splitPath(ref);
    if (pn.path.empty()) return false;
    const std::string top = regen::refTopInstance(ref);
    if (std::none_of(el.instances().begin(), el.instances().end(), [&](const doc::Instance& i) { return i.id() == top; })) return false;
    const auto name = naming::parse(pn.leaf);
    return name && name->kind == naming::EntityKind::Face;
}

Result<doc::Document> applyAnnotation(const doc::Document& base, const std::string& id, const Json& def, bool replace) {
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (def.contains("id")) return invalidDefinition("id not allowed", "/id");
    Json aj = Json::object();
    aj["id"] = id;
    for (auto it = def.begin(); it != def.end(); ++it) aj[it.key()] = it.value();
    std::string prefix;
    auto r = applyElementRecord(base, "annotations", aj, replace, &prefix);
    if (!r) return recordError(r.error(), prefix);
    return r;
}

Status checkAnnotationRefs(const doc::Element& el, const Json& def, const std::string& self) {
    const std::string type = def["type"].get<std::string>();
    auto faceOk = [&](const std::string& name) {
        if (el.isAssembly()) return assemblyFaceRef(el, name);
        auto pn = naming::parse(name);
        return pn && pn->kind == naming::EntityKind::Face;
    };
    if (def.contains("face") && !faceOk(def["face"].get<std::string>()))
        return invalidDefinition(el.isAssembly() ? "instance face reference" : "face name", "/face");
    if (def.contains("faces"))
        for (size_t i = 0; i < def["faces"].size(); ++i)
            if (!faceOk(def["faces"][i].get<std::string>()))
                return invalidDefinition(el.isAssembly() ? "instance face reference" : "face name", "/faces/" + std::to_string(i));
    if (def.contains("dimension") && el.isAssembly()) return invalidDefinition("no sketch dimensions in an assembly", "/dimension");
    if (def.contains("dimension")) {
        const std::string sk = def["dimension"]["sketch"], cid = def["dimension"]["constraint"];
        const auto f = el.find(sk);
        if (!f) return notFound(sk);
        const auto* sd = f->sketchData();
        if (!sd) return Error("API_NOT_SKETCH").with("id", sk);
        const sketch::Constraint* c = nullptr;
        for (const auto& x : sd->constraints)
            if (x.id == cid) c = &x;
        if (!c) return notFound(cid);
        if (!pmi::toleranceDimension(c->type)) return invalidDefinition("dimension type", "/dimension/constraint");
        if (def.contains("field") && !pmi::sizeDimension(c->type)) return invalidDefinition("field requires a size dimension", "/field");
        if (pmi::angleClassFit(def) && !pmi::angularDimension(c->type))
            return invalidDefinition("angleClass requires an angular dimension", "/angleClass");
    }
    for (const auto& a : el.annotations()) {
        if (a["id"].get<std::string>() == self) continue;
        const std::string at = a["type"].get<std::string>();
        if (type == "fit" && at == "fit") {
            if (def.contains("dimension") && a.contains("dimension") && a["dimension"] == def["dimension"])
                return invalidDefinition("dimension already has a tolerance", "/dimension");
            if (def.contains("face") && a.contains("face") && a["face"] == def["face"])
                return invalidDefinition("face already has a tolerance", "/face");
        }
        if (type == "datum" && at == "datum" && a["letter"] == def["letter"]) return invalidDefinition("datum letter in use", "/letter");
    }
    return okStatus();
}

}

Result<std::string> Annotations::addAnnotation(const Json& def) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    const auto d = h.document();
    if (auto s = requireModel(*d); !s) return s.error();
    doc::Document nd = *d;
    const std::string id = doc::allocate(nd, doc::IdKind::Annotation);
    auto r = applyAnnotation(nd, id, def, false);
    if (!r) return r.error();
    if (auto s = checkAnnotationRefs(d->active(), def, id); !s) return s.error();
    if (auto s = h.commit(std::move(*r), "undo.addAnnotation"); !s) return s.error();
    return id;
}

Status Annotations::updateAnnotation(const std::string& id, const Json& def) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    const auto d = h.document();
    if (auto s = requireModel(*d); !s) return s;
    const auto& el = d->active();
    const int i = el.annotationIndex(id);
    if (i < 0) return notFound(id);
    if (!def.is_object() || !def.contains("type") || def["type"] != el.annotations()[size_t(i)]["type"])
        return invalidDefinition("type cannot change", "/type");
    auto r = applyAnnotation(*d, id, def, true);
    if (!r) return r.error();
    if (auto s = checkAnnotationRefs(el, def, id); !s) return s;
    return h.commit(std::move(*r), "undo.editAnnotation");
}

Status Annotations::deleteAnnotation(const std::string& id) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    const auto d = h.document();
    if (auto s = requireModel(*d); !s) return s;
    if (d->active().annotationIndex(id) < 0) return notFound(id);
    doc::Document nd = *d;
    std::erase_if(nd.active().annotations(), [&](const Json& a) { return a["id"].get<std::string>() == id; });
    return h.commit(std::move(nd), "undo.deleteAnnotation");
}

namespace {

Result<std::vector<NestedAnnotation>> collect(const ThemeHost& h, const StateRef& ref, bool nested) {
    const auto dp = h.document();
    const doc::Document& d = *dp;
    const auto& el = d.active();
    const kernel::Kernel& k = h.kernel();
    std::vector<NestedAnnotation> out;
    if (!partLike(el) || (nested && !el.isAssembly())) return out;
    const api::PartResultPtr published = h.result();
    std::shared_ptr<const regen::PartState> hold;
    if (el.isAssembly()) {
        if (published && published->assembly) hold = published->final;
        if (!hold) return api::apiError("API_STATE_UNAVAILABLE");
    } else {
        auto st = h.state(ref);
        if (!st) return st.error();
        hold = *st;
    }
    const regen::PartState& s = *hold;
    const std::string selfDir = regen::parentDir(h.selfPath());
    const std::set<std::string> inactive = el.isAssembly() && published && published->assembly
                                               ? regen::inactiveObjects(el, *published->assembly) : std::set<std::string>{};
    auto resolveAll = [&](const doc::Element& src, const std::string& prefix, const std::string& source) {
        const bool own = prefix.empty();
        auto full = [&](const std::string& ref) { return own ? ref : prefix + "/" + ref; };
        std::set<std::string> letters;
        for (const auto& a : src.annotations())
            if (a["type"] == "datum") letters.insert(a["letter"].get<std::string>());
        std::set<std::string> seenLetters;
        for (const auto& a : src.annotations()) {
            AnnotationInfo info;
            info.id = own ? a["id"].get<std::string>() : prefix + "/" + a["id"].get<std::string>();
            info.def = a;
            if (own && inactive.count(info.id)) {
                info.partShown = false;
                out.push_back({std::move(info), source, prefix});
                continue;
            }
            if (own && el.isAssembly() && a.contains("face") && a["face"].is_string())
                info.partShown = drawing::instancePathShown(d, el, a["face"].get<std::string>(), [&](const std::string& f) {
                    return api::linkedDocument(&h.links(), regen::linkPath(selfDir, f));
                });
            const std::string type = a["type"].get<std::string>();
            auto fail = [&](Error e) {
                if (!info.error) info.error = std::move(e);
            };
            std::optional<kernel::SurfaceInfo> surface;
            if (a.contains("face")) {
                const std::string face = full(a["face"].get<std::string>());
                const auto rr = naming::resolve(face, naming::EntityKind::Face, s.names);
                const auto fate = naming::refFate(rr, true);
                if (fate == naming::RefFate::Lost) {
                    fail(Error("PMI_REF_LOST").with("name", face));
                } else if (fate == naming::RefFate::Ambiguous) {
                    fail(Error("PMI_REF_AMBIGUOUS").with("name", face).with("actual", double(rr.entities.size())));
                } else {
                    const auto& fe = s.names.faces.at(rr.entities.front().index);
                    const auto& body = s.bodies.at(fe.body);
                    info.bodyId = body.id;
                    info.face = fe.full;
                    Point3 c = kernel::measure(k).faceCentroid(body.shape, fe.face);
                    if (a.contains("at")) c = Point3(a["at"][0].get<double>(), a["at"][1].get<double>(), a["at"][2].get<double>());
                    info.anchor = kernel::geometry(k).closestPointOnFace(body.shape, fe.face, c);
                    info.normal = kernel::geometry(k).faceNormalAt(body.shape, fe.face, *info.anchor);
                    surface = kernel::geometry(k).faceSurface(body.shape, fe.face);
                }
            }
            if (type == "roughness" && a.contains("faces"))
                for (const auto& fj : a["faces"]) {
                    const std::string face = full(fj.get<std::string>());
                    const auto rr = naming::resolve(face, naming::EntityKind::Face, s.names);
                    const auto fate = naming::refFate(rr, true);
                    if (fate == naming::RefFate::Lost) {
                        fail(Error("PMI_REF_LOST").with("name", face));
                    } else if (fate == naming::RefFate::Ambiguous) {
                        fail(Error("PMI_REF_AMBIGUOUS").with("name", face).with("actual", double(rr.entities.size())));
                    } else {
                        const auto& fe = s.names.faces.at(rr.entities.front().index);
                        const auto& body = s.bodies.at(fe.body);
                        info.moreFaces.push_back(fe.full);
                        info.moreBodies.push_back(body.id);
                        info.moreAnchors.push_back(kernel::geometry(k).closestPointOnFace(body.shape, fe.face, kernel::measure(k).faceCentroid(body.shape, fe.face)));
                    }
                }
            if (type == "fit") {
                if (a.contains("face") && !info.error) {
                    if (!surface || surface->kind != kernel::SurfaceInfo::Kind::Cylinder) fail(Error("PMI_NOT_CYLINDER").with("name", full(a["face"].get<std::string>())));
                    else info.nominal = 2 * surface->radius;
                }
                if (a.contains("dimension")) {
                    const std::string sk = a["dimension"]["sketch"], cid = a["dimension"]["constraint"];
                    const auto f = src.find(sk);
                    const sketch::Constraint* c = nullptr;
                    if (f && f->sketchData())
                        for (const auto& x : f->sketchData()->constraints)
                            if (x.id == cid) c = &x;
                    if (!c) {
                        fail(Error("PMI_REF_LOST").with("name", cid));
                    } else if (!pmi::toleranceDimension(c->type) || (a.contains("field") && !pmi::sizeDimension(c->type)) ||
                               (pmi::angleClassFit(a) && !pmi::angularDimension(c->type))) {
                        fail(Error("PMI_DIMENSION_KIND").with("id", cid));
                    } else {
                        Result<sketch::SketchData> withProjections = own ? h.sketchData(sk) : Result<sketch::SketchData>(Error("API_NOT_FOUND"));
                        const sketch::SketchData& skd = withProjections ? *withProjections : *f->sketchData();
                        auto m = sketch::measure(skd, cid);
                        info.angular = pmi::angularDimension(c->type);
                        if (!m) fail(Error("PMI_REF_LOST").with("name", cid));
                        else info.nominal = std::abs(*m) * (info.angular ? 180 / PI : 1.0);
                        if (m && pmi::angleClassFit(a)) {
                            auto dv = drawing::sketchAngleDeviations(a, skd, cid);
                            if (!dv) fail(dv.error());
                            else info.upper = dv->upper, info.lower = dv->lower;
                        }
                    }
                }
                if (!info.error && !pmi::angleClassFit(a)) {
                    if (a.contains("field")) {
                        auto dv = pmi::fieldDeviations(a["field"].get<std::string>(), info.nominal.value_or(0));
                        if (!dv) fail(dv.error());
                        else info.upper = dv->upper, info.lower = dv->lower;
                    } else {
                        info.upper = a["upper"].get<double>();
                        info.lower = a["lower"].get<double>();
                    }
                }
            }
            if (type == "geometric" && a.contains("datums"))
                for (const auto& l : a["datums"])
                    if (!letters.count(l.get<std::string>())) fail(Error("PMI_DATUM_UNDEFINED").with("name", l.get<std::string>()));
            if (type == "datum" && !seenLetters.insert(a["letter"].get<std::string>()).second)
                fail(Error("PMI_DATUM_DUPLICATE").with("name", a["letter"].get<std::string>()));
            out.push_back({std::move(info), source, prefix});
        }
    };
    if (!nested) resolveAll(el, {}, {});
    if (nested && published && published->assembly)
        for (const auto& e : published->assembly->instances) {
            if ((e.kind != "assembly" && e.kind != "part") || e.suppressed || e.error || e.hidden) continue;
            const doc::Document* ED = &d;
            if (!e.file.empty()) {
                const regen::LinkedDoc* ld = api::loadedLink(&h.links(), e.file);
                if (!ld) continue;
                ED = static_cast<const doc::Document*>(ld->doc);
            }
            const int ei = ED->elementIndex(e.element);
            if (ei < 0) continue;
            resolveAll(ED->elements()[size_t(ei)], e.path, e.kind == "assembly" ? "assembly" : "part");
        }
    if (el.isAssembly() && published && published->assembly && published->assembly->exploded) {
        const regen::AssemblyState& as = *published->assembly;
        for (auto& n : out) {
            AnnotationInfo& info = n.info;
            if (info.bodyId.empty() || !info.anchor) continue;
            info.move = as.explodedMoveOf(info.bodyId);
            info.anchor = info.move.apply(*info.anchor);
            if (info.normal) info.normal = info.move.applyDir(*info.normal);
            for (size_t j = 0; j < info.moreAnchors.size(); ++j)
                info.moreAnchors[j] = as.explodedMoveOf(info.moreBodies[j]).apply(info.moreAnchors[j]);
        }
    }
    return out;
}

}

Result<std::vector<AnnotationInfo>> Annotations::annotations(const StateRef& ref) const {
    auto r = collect(ThemeHost(*s_), ref, false);
    if (!r) return r.error();
    std::vector<AnnotationInfo> out;
    out.reserve(r->size());
    for (auto& n : *r) out.push_back(std::move(n.info));
    return out;
}

Result<std::vector<NestedAnnotation>> Annotations::nestedAnnotations() const {
    return collect(ThemeHost(*s_), StateRef::final(), true);
}

}
