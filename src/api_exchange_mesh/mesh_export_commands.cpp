// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_exchange_mesh/mesh.h"
#include "api/body_mesh.h"
#include "api/theme_host.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "io_mesh/body_mesh.h"

#include "api/errors.h"
#include "api/export_common.h"
#include "api/model_lookup.h"
#include "drawing_annotate/designation.h"
#include "appearance/look.h"
#include "regen/looks.h"
#include "regen/names.h"
#include "regen/part_model.h"
#include "regen/assembly_model.h"
#include "regen/results.h"
#include "regen/tables.h"
#include "printprep/formulas.h"
#include "printprep/prepare.h"
#include "pmi/pmi.h"
#include "sheet/model.h"
#include "sketch/constraint.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <numbers>
#include <chrono>
#include <filesystem>
#include <map>
#include <set>
#include <thread>

namespace construe::api_exchange_mesh {

namespace {

struct Piece {
    std::string name;
    regen::StatePtr state;
    int body = 0;
    regen::Motion3 motion;
    std::optional<std::string> color;
    std::map<std::string, std::string> faceColors;
    std::string partKey;
    std::string partFileName;
    std::string path;
    const doc::Element* element = nullptr;
    std::shared_ptr<const appearance::Looks> looks;
    int look = -1;
};

std::map<std::string, std::string> faceColorsOf(const doc::Element& el, const regen::PartState& st) {
    std::map<std::string, std::string> out;
    for (const auto& f : resolvedFaceColors(el, st)) out[f.name] = f.color;
    return out;
}

std::string fileNameOf(const doc::Document& d, const doc::Element& el) { return sanitizeFileName(drawing::exportFileStem(d, el)); }

Status checkOptions(const MeshExportOptions& o) {
    exchange::StlOptions so;
    so.chordalDeviation = o.chordalDeviation;
    so.angularDeviation = o.angularDeviation;
    if (auto s = exchange::validateOptions(so); !s) return s;
    if (o.perPart && o.fileFormat != exchange::MeshFileFormat::Stl)
        return Error("EXPORT_INVALID_OPTIONS").with("name", std::string("perPart")).with("actual", std::string("true"));
    if (o.perPart && !o.csys.empty()) return Error("EXPORT_INVALID_OPTIONS").with("name", std::string("csys")).with("actual", o.csys);
    std::set<std::string> seen;
    for (const auto& it : o.items)
        if (!seen.insert(it).second) return Error("EXPORT_INVALID_OPTIONS").with("name", std::string("items")).with("actual", o.items);
    if (!o.faces.empty() && o.print) return Error("EXPORT_INVALID_OPTIONS").with("name", std::string("faces")).with("actual", o.faces);
    seen.clear();
    for (const auto& f : o.faces)
        if (!seen.insert(f).second) return Error("EXPORT_INVALID_OPTIONS").with("name", std::string("faces")).with("actual", o.faces);
    return okStatus();
}

exchange::BodyMesh facesOnly(const exchange::BodyMesh& m, const std::set<std::string>& keep) {
    exchange::BodyMesh out;
    out.bodyId = m.bodyId;
    out.chordTol = m.chordTol;
    std::map<uint32_t, uint32_t> vmap;
    for (const auto& fr : m.faceRanges) {
        if (!keep.count(fr.name)) continue;
        exchange::FaceRange nr{fr.name, uint32_t(out.triangles.size() / 3), 0};
        for (uint32_t t = fr.firstTriangle; t < fr.firstTriangle + fr.count && 3 * size_t(t) + 2 < m.triangles.size(); ++t) {
            for (int k = 0; k < 3; ++k) {
                const uint32_t v = m.triangles[3 * size_t(t) + size_t(k)];
                auto [it, fresh] = vmap.emplace(v, uint32_t(out.positions.size() / 3));
                if (fresh) {
                    out.positions.insert(out.positions.end(), m.positions.begin() + std::ptrdiff_t(3 * v), m.positions.begin() + std::ptrdiff_t(3 * v + 3));
                    if (3 * size_t(v) + 2 < m.normals.size())
                        out.normals.insert(out.normals.end(), m.normals.begin() + std::ptrdiff_t(3 * v), m.normals.begin() + std::ptrdiff_t(3 * v + 3));
                }
                out.triangles.push_back(it->second);
            }
            ++nr.count;
        }
        out.faceRanges.push_back(nr);
    }
    return out;
}

Result<std::vector<Piece>> collectPieces(const doc::Document& d, const regen::PartResult& r, const MeshExportOptions& o,
                                         const regen::LinkMap* links, exchange::Report* skipped = nullptr, bool asShown = false) {
    std::vector<Piece> out;
    const doc::Element& el = d.active();
    const std::set<std::string> items(o.items.begin(), o.items.end());
    if (!el.isAssembly()) {
        const auto& st = r.final;
        if (!st) return Error("API_STATE_UNAVAILABLE");
        for (const auto& it : o.items)
            if (std::none_of(st->bodies.begin(), st->bodies.end(), [&](const regen::Body& b) { return b.id == it; })) return notFound(it);
        const auto fc = faceColorsOf(el, *st);
        const auto looks = regen::partLooks(d, el, *st);
        for (size_t i = 0; i < st->bodies.size(); ++i) {
            if (!items.empty() && !items.count(st->bodies[i].id)) continue;
            Piece p;
            p.name = st->bodies.size() > 1 ? el.name() + " " + st->bodies[i].id : el.name();
            p.state = st, p.body = int(i), p.color = partColor(el), p.faceColors = fc;
            p.looks = looks, p.look = int(i);
            p.partKey = el.id(), p.partFileName = fileNameOf(d, el);
            p.element = &el;
            out.push_back(std::move(p));
        }
        if (skipped) reportFeatureErrors(el, r, *skipped);
        return out;
    }
    if (!r.assembly) return Error("API_STATE_UNAVAILABLE");
    if (!o.faces.empty()) return Error("EXPORT_INVALID_OPTIONS").with("name", std::string("faces")).with("actual", o.faces);
    for (const auto& it : o.items)
        if (!r.assembly->find(it) || it.find('/') != std::string::npos) return notFound(it);
    const bool shownOnly = o.fileFormat == exchange::MeshFileFormat::Obj || o.fileFormat == exchange::MeshFileFormat::Gltf;
    auto hiddenOnPath = [&](const regen::InstanceEntry& e) {
        if (e.hidden) return true;
        for (size_t p = e.path.find('/'); p != std::string::npos; p = e.path.find('/', p + 1))
            if (const auto* x = r.assembly->find(e.path.substr(0, p)); x && x->hidden) return true;
        return false;
    };
    auto looks = std::make_shared<appearance::Looks>();
    flattenAssemblyPlaced(d, *r.assembly, links, [&](const OutputLeaf& leaf) {
        const regen::InstanceEntry& e = *leaf.entry;
        if (shownOnly && hiddenOnPath(e)) return;
        const size_t firstLook = looks->bodies.size();
        regen::appendEntryLooks(*looks, d, *r.assembly, links, e, regen::Motion3{});
        std::map<std::string, std::string> fc;
        if (leaf.part) fc = faceColorsOf(*leaf.part, *e.state);
        for (size_t i = 0; i < e.state->bodies.size(); ++i) {
            Piece p;
            p.name = e.state->bodies.size() > 1 ? leaf.chain + " " + e.state->bodies[i].id : leaf.chain;
            p.state = e.state, p.body = int(i), p.motion = leaf.world, p.faceColors = fc, p.path = e.path;
            p.color = leaf.color;
            p.partKey = leaf.variantKey;
            p.partFileName = leaf.part ? fileNameOf(*leaf.partDocument, *leaf.part) : sanitizeFileName(leaf.baseName);
            p.element = leaf.part;
            if (firstLook + i < looks->bodies.size()) p.look = int(firstLook + i);
            out.push_back(std::move(p));
        }
    }, skipped, OutputFilter{items, o.instances, o.fasteners, o.frames}, asShown);
    for (auto& p : out)
        if (p.look >= 0) p.looks = looks;
    return out;
}

std::vector<printprep::FitTarget> fitTargets(const kernel::Kernel& k, const doc::Element& el, const regen::PartState& st, int bi) {
    std::vector<printprep::FitTarget> out;
    auto deviations = [](const Json& t, double nominal, printprep::FitTarget& x) {
        if (t.contains("field")) {
            const auto d = pmi::fieldDeviations(t["field"].get<std::string>(), nominal);
            if (!d) return false;
            x.upper = d->upper, x.lower = d->lower;
        } else {
            x.upper = t["upper"].get<double>(), x.lower = t["lower"].get<double>();
        }
        return true;
    };
    std::set<int> covered;
    for (const auto& fe : st.names.faces) {
        if (fe.body != bi) continue;
        const auto dot = fe.base.find(".side(s1/");
        if (dot == std::string::npos) continue;
        const auto f = el.find(fe.base.substr(0, dot));
        const Json* tol = f && f->type() == doc::FeatureType::Hole && !f->suppressed() ? doc::featureTolerance(*f, "diameter") : nullptr;
        if (!tol) continue;
        const auto si = kernel::geometry(k).faceSurface(st.bodies.at(size_t(bi)).shape, fe.face);
        if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
        printprep::FitTarget t;
        t.id = f->id();
        t.face = fe.face;
        if (!deviations(*tol, 2 * si.radius, t)) continue;
        covered.insert(fe.face);
        out.push_back(t);
    }
    for (const auto& a : el.annotations()) {
        if (a["type"] != "fit" || !a.contains("face")) continue;
        const auto rr = naming::resolve(a["face"].get<std::string>(), naming::EntityKind::Face, st.names);
        if (naming::refFate(rr, true) != naming::RefFate::Resolved) continue;
        const auto& fe = st.names.faces.at(rr.entities.front().index);
        if (fe.body != bi || covered.count(fe.face)) continue;
        const auto si = kernel::geometry(k).faceSurface(st.bodies.at(size_t(bi)).shape, fe.face);
        if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
        printprep::FitTarget t;
        t.id = a["id"].get<std::string>();
        t.face = fe.face;
        if (!deviations(a, 2 * si.radius, t)) continue;
        out.push_back(t);
    }
    return out;
}

void dimensionTargets(const kernel::Kernel& k, const doc::Element& el, const regen::PartState& st, int bi,
                      printprep::PrintTargets& out, std::vector<Error>& warnings) {
    const kernel::Shape& body = st.bodies.at(size_t(bi)).shape;
    for (const auto& a : el.annotations()) {
        if (a.value("type", std::string()) != "fit" || !a.contains("dimension") || pmi::angleClassFit(a)) continue;
        const std::string id = a["id"].get<std::string>();
        const std::string sk = a["dimension"]["sketch"], cid = a["dimension"]["constraint"];
        auto skipped = [&] {
            if (bi == 0) warnings.push_back(Error("PRINT_FIT_SKIPPED").with("id", id).with("detail", std::string("dimension")));
        };
        const auto f = el.find(sk);
        const sketch::Constraint* c = nullptr;
        if (f && f->sketchData())
            for (const auto& x : f->sketchData()->constraints)
                if (x.id == cid) c = &x;
        if (!c || !pmi::toleranceDimension(c->type) || pmi::angularDimension(c->type)) {
            skipped();
            continue;
        }
        std::set<std::string> users;
        for (const auto& g : el.features()) {
            if (g->suppressed()) continue;
            const std::string* s = g->extrude() ? &g->extrude()->sketch() : g->revolve() ? &g->revolve()->sketch() : nullptr;
            if (s && *s == sk) users.insert(g->id());
        }
        auto facesOf = [&](const std::string& entity, int onBody) {
            std::vector<int> fs;
            for (const auto& fe : st.names.faces) {
                if (onBody >= 0 && fe.body != onBody) continue;
                const auto dot = fe.base.find(".side(");
                if (dot == std::string::npos || !users.count(fe.base.substr(0, dot))) continue;
                const std::string role = fe.base.substr(dot + 6);
                if (role == entity + ")" || role.rfind(entity + "/", 0) == 0) fs.push_back(fe.face);
            }
            return fs;
        };
        auto deviations = [&](double nominal, double& upper, double& lower) {
            if (a.contains("field")) {
                const auto d = pmi::fieldDeviations(a["field"].get<std::string>(), nominal);
                if (!d) return false;
                upper = d->upper, lower = d->lower;
            } else {
                upper = a["upper"].get<double>(), lower = a["lower"].get<double>();
            }
            return true;
        };
        bool used = false;
        if ((c->type == "diameter" || c->type == "radius") && c->refs.size() == 1) {
            for (int face : facesOf(c->refs[0], bi)) {
                const auto si = kernel::geometry(k).faceSurface(body, face);
                if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
                printprep::FitTarget t;
                t.id = id;
                t.face = face;
                if (!deviations(2 * si.radius, t.upper, t.lower)) continue;
                if (c->type == "radius") t.upper *= 2, t.lower *= 2;
                out.fits.push_back(t);
                used = true;
            }
        } else if (c->type == "distance" && c->refs.size() == 2) {
            printprep::FlatTarget t;
            t.id = id;
            t.faces = facesOf(c->refs[0], bi);
            t.opposite = facesOf(c->refs[1], bi);
            if (!t.faces.empty() && !t.opposite.empty()) {
                const auto pa = kernel::geometry(k).faceSurface(body, t.faces[0]), pb = kernel::geometry(k).faceSurface(body, t.opposite[0]);
                const double n = std::abs((pb.point - pa.point).dot(pa.dir.normalized()));
                if (pa.kind == kernel::SurfaceInfo::Kind::Plane && deviations(n, t.upper, t.lower)) {
                    out.flats.push_back(t);
                    used = true;
                }
            }
        }
        const bool elsewhere = !c->refs.empty() && !facesOf(c->refs[0], -1).empty() && (c->type != "distance" || c->refs.size() < 2 || !facesOf(c->refs[1], -1).empty());
        if (!used && !elsewhere) skipped();
    }
}

printprep::ThreadTarget threadTarget(const kernel::Kernel& k, const kernel::Shape& body, const regen::ThreadEntry& t) {
    printprep::ThreadTarget x{t.feature, t.internal, t.origin, t.dir, t.radius, t.d, t.pitch, t.length, t.height, t.left};
    x.taper = t.taper;
    auto spec = regen::threadSpec(t.designation);
    if (!spec) {
        const auto dash = t.designation.rfind('-');
        if (dash != std::string::npos) spec = regen::threadSpec(t.designation.substr(0, dash));
    }
    if (spec) {
        const std::string system = spec->value("system", std::string("metric"));
        if (system == "pipe" || system == "pipe-taper") x.profile = printprep::ThreadProfile::Pipe55;
        else if (system == "trapezoidal") x.profile = printprep::ThreadProfile::Trapezoid;
        if (spec->contains("lead") && t.pitch > 0) x.starts = std::max(1, int(std::lround((*spec)["lead"].get<double>() / t.pitch)));
    }
    const Vec3 a = t.dir.normalized();
    for (int f = 0; f < kernel::topology(k).counts(body).faces; ++f) {
        const auto si = kernel::geometry(k).faceSurface(body, f);
        if (si.kind != kernel::SurfaceInfo::Kind::Cone || si.dir.normalized().cross(a).norm() > printprep::PRINT_SAME_TOL) continue;
        const Vec3 off = si.point - t.origin;
        if ((off - off.dot(a) * a).norm() > printprep::PRINT_SAME_TOL) continue;
        const auto range = kernel::axialRange(k, body, f, t.origin, a);
        if (!range) continue;
        for (double end : {range->first, range->second}) {
            if (std::abs(end) <= printprep::PRINT_SAME_TOL) x.chamferStart = true;
            if (std::abs(end - t.length) <= printprep::PRINT_SAME_TOL) x.chamferEnd = true;
        }
    }
    return x;
}

struct PrintedBody {
    regen::StatePtr state;
    std::vector<printprep::Change> changes;
    std::vector<Error> warnings;
};

Result<PrintedBody> printState(const kernel::Kernel& k, const Piece& p, const printprep::Options& po) {
    const regen::PartState& st = *p.state;
    const kernel::Shape& body = st.bodies.at(size_t(p.body)).shape;
    printprep::PrintTargets targets;
    std::vector<Error> warnings;
    for (const auto& t : st.threads) {
        printprep::ThreadTarget x = threadTarget(k, body, t);
        if (printprep::threadOnBody(k, body, x)) targets.threads.push_back(x);
    }
    if (p.element) {
        targets.fits = fitTargets(k, *p.element, st, p.body);
        dimensionTargets(k, *p.element, st, p.body, targets, warnings);
    }
    if (!po.printDirection.empty()) {
        for (const auto& fe : st.names.faces) {
            if (fe.body != p.body) continue;
            const auto si = kernel::geometry(k).faceSurface(body, fe.face);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder || si.convex) continue;
            targets.holes.push_back({fe.full, fe.face});
        }
    }
    for (const auto& g : st.gears) {
        const Point3 tip = g.origin + (g.width / 2) * g.dir + (g.da / 2) * g.ref;
        if (kernel::measure(k).distanceToShape(body, tip) > 0.1 * g.module) continue;
        targets.gears.push_back({g.feature, g.internal, g.origin, g.dir, g.width, g.d, g.da, g.df, g.alpha});
    }
    auto pr = printprep::prepareBody(k, body, targets, po);
    if (!pr) return pr.error();
    auto ns = std::make_shared<regen::PartState>(st);
    ns->bodies[size_t(p.body)].shape = pr->shape;
    ns->names = naming::NameTable{};
    PrintedBody out{regen::StatePtr(ns), std::move(pr->changes), std::move(warnings)};
    out.warnings.insert(out.warnings.end(), pr->warnings.begin(), pr->warnings.end());
    return out;
}

Result<std::vector<Piece>> printPieces(const kernel::Kernel& k, std::vector<Piece> pieces, const printprep::Options& po,
                                       std::vector<PrintReport>* report = nullptr) {
    std::map<std::pair<const regen::PartState*, int>, regen::StatePtr> done;
    for (auto& p : pieces) {
        const auto key = std::make_pair(p.state.get(), p.body);
        auto it = done.find(key);
        if (it == done.end()) {
            auto s = printState(k, p, po);
            if (!s) return s.error();
            if (report) report->push_back({p.name, s->changes, s->warnings});
            it = done.emplace(key, s->state).first;
        }
        p.state = it->second;
        p.faceColors.clear();
    }
    return pieces;
}

Result<std::vector<exchange::ExportMesh>> meshesOf(const kernel::Kernel& k, const std::vector<Piece>& pieces, const MeshExportOptions& o,
                                             bool world) {
    BBox3 bb;
    bb.setEmpty();
    for (const auto& p : pieces) {
        regen::extendPlaced(bb, kernel::measure(k).bbox(p.state->bodies[size_t(p.body)].shape), p.motion);
    }
    exchange::StlOptions so;
    so.chordalDeviation = o.chordalDeviation;
    so.angularDeviation = o.angularDeviation;
    const kernel::TessParams tp = exchange::tessParams(so, bb);
    std::vector<exchange::ExportMesh> out;
    const std::set<std::string> faces(o.faces.begin(), o.faces.end());
    std::set<std::string> found;
    for (const auto& p : pieces) {
        auto m = bodyMesh(k, *p.state, p.body, tp);
        if (!m) return m.error();
        if (!m->failedFaces.empty()) return Error("EXPORT_TESSELLATION").with("id", m->bodyId).with("ids", m->failedFaces);
        if (!faces.empty()) {
            for (const auto& fr : m->faceRanges)
                if (faces.count(fr.name)) found.insert(fr.name);
            *m = facesOnly(*m, faces);
            if (m->triangles.empty()) continue;
        }
        exchange::ExportMesh e;
        e.name = p.name;
        e.mesh = std::move(*m);
        if (world && !p.path.empty()) e.mesh.bodyId = p.path + "/" + e.mesh.bodyId;
        if (world) {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) e.rotation[size_t(3 * i + j)] = p.motion.R(i, j);
            e.translation = {p.motion.t.x(), p.motion.t.y(), p.motion.t.z()};
        }
        e.color = p.color;
        e.faceColors = p.faceColors;
        e.looks = p.looks, e.look = p.look;
        out.push_back(std::move(e));
    }
    for (const auto& f : o.faces)
        if (!found.count(f)) return notFound(f);
    return out;
}

}

Result<ExportId> Meshes::exportStl(const std::string& p0, const exchange::StlOptions& options) {
    auto out = ThemeHost(*s_).outputPath(p0);
    if (!out) return out.error();
    const std::string& p = *out;
    if (auto s = exchange::validateOptions(options); !s) return s.error();
    return ThemeHost(*s_).enqueueExport((*ThemeHost(*s_).document()), [kp = &ThemeHost(*s_).kernel(), p, options](const doc::Document& snap, const regen::PartResult& pr, const regen::LinkMap&,
                                                   exchange::Report& report) -> Status {
        if (!pr.final) return Error("API_STATE_UNAVAILABLE");
        reportFeatureErrors(snap.active(), pr, report);
        const regen::PartState& st = *pr.final;
        std::vector<int> chosen;
        if (options.allBodies) {
            for (size_t i = 0; i < st.bodies.size(); ++i) chosen.push_back(static_cast<int>(i));
        } else {
            for (const auto& bid : options.bodies) {
                auto it = std::find_if(st.bodies.begin(), st.bodies.end(), [&](const regen::Body& b) { return b.id == bid; });
                if (it == st.bodies.end()) return notFound(bid);
                chosen.push_back(static_cast<int>(it - st.bodies.begin()));
            }
            std::sort(chosen.begin(), chosen.end());
        }
        BBox3 bb;
        bb.setEmpty();
        for (int i : chosen) bb.extend(kernel::measure(*kp).bbox(st.bodies[i].shape));
        const kernel::TessParams tp = exchange::tessParams(options, bb);
        std::vector<exchange::BodyMesh> meshes;
        for (int i : chosen) {
            auto m = bodyMesh(*kp, st, i, tp);
            if (!m) return m.error();
            if (!m->failedFaces.empty())
                return Error("EXPORT_TESSELLATION").with("id", m->bodyId).with("ids", m->failedFaces);
            meshes.push_back(std::move(*m));
        }
        return exchange::writeStl(p, meshes, options.format);
    }, p);
}

Result<std::vector<PrintReport>> Meshes::printReport(const MeshExportOptions& options) {
    if (auto s = checkOptions(options); !s) return s.error();
    auto d = ThemeHost(*s_).exportDocument(options.element);
    if (!d) return d.error();
    auto pr = ThemeHost(*s_).elementResult(*d);
    if (!pr) return pr.error();
    auto pieces = collectPieces(*d, **pr, options, &ThemeHost(*s_).links());
    if (!pieces) return pieces.error();
    std::vector<PrintReport> out;
    auto printed = printPieces(ThemeHost(*s_).kernel(), std::move(*pieces), options.print.value_or(printprep::Options{}), &out);
    if (!printed) return printed.error();
    return out;
}

Result<std::vector<exchange::MeshCheck>> Meshes::meshReport(const MeshExportOptions& options) {
    if (auto s = checkOptions(options); !s) return s.error();
    auto d = ThemeHost(*s_).exportDocument(options.element);
    if (!d) return d.error();
    auto pr = ThemeHost(*s_).elementResult(*d);
    if (!pr) return pr.error();
    auto pieces = collectPieces(*d, **pr, options, &ThemeHost(*s_).links());
    if (!pieces) return pieces.error();
    if (options.print) pieces = printPieces(ThemeHost(*s_).kernel(), std::move(*pieces), *options.print);
    if (!pieces) return pieces.error();
    auto meshes = meshesOf(ThemeHost(*s_).kernel(), *pieces, options, true);
    if (!meshes) return meshes.error();
    return exchange::checkMeshes(*meshes);
}

namespace {

Result<ExportId> exportMeshesPlaced(Session* s_, const std::string& p0, const MeshExportOptions& options, bool asShown) {
    auto out = ThemeHost(*s_).outputPath(p0);
    if (!out) return out.error();
    const std::string& p = *out;
    if (auto s = checkOptions(options); !s) return s.error();
    auto d = ThemeHost(*s_).exportDocument(options.element);
    if (!d) return d.error();
    if (!options.csys.empty()) {
        const auto f = d->active().find(options.csys);
        if (!f || f->type() != doc::FeatureType::Csys) return notFound(options.csys);
    }
    return ThemeHost(*s_).enqueueExport(std::move(*d), [kp = &ThemeHost(*s_).kernel(), p, options, asShown](const doc::Document& snap, const regen::PartResult& pr,
                                                           const regen::LinkMap& links, exchange::Report& report) -> Status {
        auto pieces = collectPieces(snap, pr, options, &links, &report, asShown);
        if (!pieces) return pieces.error();
        if (options.print) pieces = printPieces(*kp, std::move(*pieces), *options.print);
        if (!pieces) return pieces.error();
        auto reportLooks = [&](const std::vector<exchange::ExportMesh>& meshes) {
            const bool obj = options.fileFormat == exchange::MeshFileFormat::Obj, mf3 = options.fileFormat == exchange::MeshFileFormat::ThreeMf;
            if (!obj && !mf3) return;
            for (const auto& m : meshes) {
                if (!m.looks || m.look < 0 || size_t(m.look) >= m.looks->bodies.size()) continue;
                const appearance::BodyLook& bl = m.looks->bodies[size_t(m.look)];
                std::set<std::string> what;
                auto see = [&](const appearance::Appearance& a) {
                    if (!a.normalMap.empty()) what.insert("normalMap");
                    if (!a.roughnessMap.empty()) what.insert("roughnessMap");
                    if (obj && a.metallic != 0) what.insert("metallic");
                };
                see(bl.body);
                for (const auto& [_, a] : bl.faces) see(a);
                if (what.empty()) continue;
                exchange::ReportEntry re{m.mesh.bodyId, m.name, "body", exchange::ReportKind::Approximate, {}, {}};
                for (const auto& w : what) re.reasons.push_back("appearanceNotTransferred:" + w);
                report.push_back(std::move(re));
            }
        };
        exchange::MeshFileOptions fo{options.fileFormat, options.stlFormat};
        fo.assembly = options.assembly;
        fo.assemblyName = snap.active().name();
        if (!options.perPart) {
            auto meshes = meshesOf(*kp, *pieces, options, true);
            if (!meshes) return meshes.error();
            if (!options.csys.empty()) {
                if (!pr.final) return Error("API_STATE_UNAVAILABLE");
                const auto mv = toCsysMotion(*pr.final, options.csys);
                if (!mv) return mv.error();
                for (auto& m : *meshes) moveMesh(m, *mv);
            }
            reportLooks(*meshes);
            return exchange::writeMeshFile(p, *meshes, fo);
        }
        std::error_code ec;
        if (!std::filesystem::is_directory(std::filesystem::u8path(p), ec))
            return Error("IO_WRITE").with("detail", std::string("not a directory")).with("file", p);
        std::vector<std::string> order;
        std::map<std::string, std::vector<Piece>> byPart;
        std::map<std::string, regen::StatePtr> firstState;
        for (const auto& pc : *pieces) {
            if (!byPart.count(pc.partKey)) order.push_back(pc.partKey), firstState[pc.partKey] = pc.state;
            if (pc.state != firstState[pc.partKey]) continue;
            auto& v = byPart[pc.partKey];
            if (std::any_of(v.begin(), v.end(), [&](const Piece& q) { return q.body == pc.body; })) continue;
            v.push_back(pc);
        }
        UniqueFileNames fileNames;
        for (const auto& key : order) {
            auto meshes = meshesOf(*kp, byPart[key], options, false);
            if (!meshes) return meshes.error();
            const std::string stem = fileNames.take(byPart[key].front().partFileName);
            const auto u8 = (std::filesystem::u8path(p) / std::filesystem::u8path(stem + ".stl")).u8string();
            const std::string file(reinterpret_cast<const char*>(u8.data()), u8.size());
            reportLooks(*meshes);
            if (auto s = exchange::writeMeshFile(file, *meshes, fo); !s) return s;
        }
        return okStatus();
    }, p);
}

}

Result<ExportId> Meshes::exportMeshes(const std::string& p0, const MeshExportOptions& options) {
    return exportMeshesPlaced(s_, p0, options, false);
}

Result<ExportId> Meshes::exportMeshesAsShown(const std::string& p0, const MeshExportOptions& options) {
    return exportMeshesPlaced(s_, p0, options, true);
}

}
