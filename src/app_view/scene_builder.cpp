// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/scene_builder.h"

#include "app_widgets/busy_indicator_api.h"
#include "app_widgets/captions.h"
#include "app_widgets/messages.h"

#include "app_widgets/selection_field_api.h"
#include "app_widgets/theme.h"
#include "kernel/tolerances.h"
#include "api_assembly/assembly_state.h"
#include "api_sheet/sheet_metal.h"
#include "api_appearance/appearance.h"
#include "api_elements/elements.h"
#include "api_features/features.h"
#include "api_geometry/geometry.h"
#include "api_sections/sections.h"
#include "api_sketch/sketch.h"
#include "api/core.h"
#include "doc/model.h"
#include "regen/assembly_model.h"
#include "regen/elastic_part.h"
#include "elastic/elastic.h"
#include "sketch/result.h"

#include <functional>
#include <map>
#include <memory>
#include <numbers>
#include <algorithm>
#include <cmath>

namespace construe::app {

namespace {

std::pair<double, double> chordBounds(double diag) {
    const double lo = diag > 0 ? std::max(kernel::KERNEL_MIN_CHORD, VIEW_MIN_CHORD_REL * diag) : kernel::KERNEL_MIN_CHORD;
    const double hi = diag > 0 ? std::min(kernel::KERNEL_MAX_CHORD, VIEW_MAX_CHORD_REL * diag) : kernel::KERNEL_MAX_CHORD;
    return {lo, std::max(lo, hi)};
}

}

std::vector<size_t> SceneBuilder::cutFaces(const exchange::BodyMesh& m) {
    std::vector<size_t> out;
    for (size_t i = 0; i < m.faceRanges.size(); ++i)
        if (m.faceRanges[i].name.empty()) out.push_back(i);
    return out;
}

double SceneBuilder::chordFor(double mmPerPx, double diag) {
    const double t = VIEW_CHORD_PX * mmPerPx;
    const double k = std::floor(std::log(t / VIEW_CHORD_BASE_MM) / std::log(VIEW_CHORD_STEP) + 1e-9);
    const double c = VIEW_CHORD_BASE_MM * std::pow(VIEW_CHORD_STEP, k);
    const auto [lo, hi] = chordBounds(diag);
    return std::clamp(c, lo, hi);
}

double SceneBuilder::acceptChordFor(double mmPerPx, double diag) {
    const double t = VIEW_CHORD_PX * mmPerPx;
    return std::max(chordFor(mmPerPx, diag), std::min(VIEW_CHORD_REUSE * t, chordBounds(diag).second));
}

double SceneBuilder::threadRingRadius(double r, bool internal) {
    if (internal) return r * (std::cos(VIEW_ANGLE_TOL / 2) - THREAD_RING_GAP);
    return r * (1 + THREAD_RING_GAP) / std::cos(std::numbers::pi / THREAD_RING_SEGMENTS);
}

bool SceneBuilder::needsRetessellation(const std::vector<DrawBody>& bodies, double mmPerPx) {
    for (const auto& b : bodies)
        if (b.mesh.chordTol > 0 && b.mesh.chordTol > acceptChordFor(mmPerPx, b.diag) * (1 + 1e-9)) return true;
    return false;
}

std::vector<DrawBody> SceneBuilder::bodiesOf(const api::StateRef& ref, const QColor& color, float alpha, bool pickable,
                                             const std::string& keyPrefix, double mmPerPx, const std::vector<api::Json>* sections) const {
    std::vector<DrawBody> out;
    auto infos = api_geometry::of(s_).bodies(ref);
    if (!infos) return out;
    for (const auto& b : *infos) {
        busyTick();
        const double diag = b.bbox.isEmpty() ? 0 : b.bbox.diagonal().norm();
        kernel::TessParams tp{chordFor(mmPerPx, diag), VIEW_ANGLE_TOL};
        const double accept = acceptChordFor(mmPerPx, diag);
        const bool cut = sections && !sections->empty();
        bool ready = true;
        Result<exchange::BodyMesh> m = Error("API_NOT_FOUND");
        if (cut) {
            auto sm = api_sections::requestSectionTessellation(s_, b.bodyId, ref, tp, *sections, accept);
            if (sm) {
                ready = sm->ready;
                m = std::move(sm->mesh);
            } else {
                m = sm.error();
            }
        } else {
            m = api_geometry::of(s_).tessellation(b.bodyId, ref, tp, accept);
        }
        if (!m) continue;
        if (!ready) sectionsPending_ = true;
        DrawBody d;
        d.diag = diag;
        d.key = keyPrefix + "/" + b.bodyId + "/" + std::to_string(m->chordTol) + "/" +
                std::to_string(reinterpret_cast<uintptr_t>(m->positions.data())) + std::to_string(m->positions.size()) + (ready ? "" : "/w");
        d.mesh = std::move(*m);
        if (cut) d.hatchFaces = cutFaces(d.mesh);
        d.color = color;
        d.alpha = alpha;
        d.pickable = pickable;
        out.push_back(std::move(d));
    }
    return out;
}

std::vector<api::Json> SceneBuilder::viewSections(const std::vector<api_sections::SectionInfo>& all, const std::optional<std::string>& editing,
                                                  const api::Json* panelDef) {
    std::vector<api::Json> out;
    for (const auto& s : all)
        if (!s.hidden && !(panelDef && editing && *editing == s.id)) out.push_back(s.def);
    if (panelDef) out.push_back(*panelDef);
    return out;
}

SceneContent SceneBuilder::build(const SceneRequest& r) const {
    SceneContent out;
    sectionsPending_ = false;
    const auto d = api::core(s_).document().document;
    const auto& el = d->active();
    const std::string rev = std::to_string(r.revision);
    auto beforeRef = [&](const std::string& featureId) {
        const int i = el.indexOf(featureId);
        return i <= 0 ? api::StateRef::initial() : api::StateRef::after(el.features()[i - 1]->id());
    };
    if (r.mode == SceneRequest::Mode::Sketch) {
        api::StateRef ref = beforeRef(r.sketch);
        if (r.unfolded && ref.kind == api::StateRef::Kind::After && api_geometry::of(s_).bodies(api::StateRef::flatAfter(ref.id)).ok())
            out.bodies = bodiesOf(api::StateRef::flatAfter(ref.id), COLOR_BODY.color, 1.0f, true, "sf" + rev, r.mmPerPx, &r.sections);
        else
            out.bodies = bodiesOf(ref, COLOR_BODY.color, 1.0f, true, "s" + rev, r.mmPerPx, &r.sections);
    } else if (r.mode == SceneRequest::Mode::FeatureEdit) {
        const api::StateRef before = r.editing ? beforeRef(*r.editing) : api::StateRef::final();
        out.bodies = bodiesOf(before, COLOR_BODY.color, r.operation == "intersect" ? float(PREVIEW_ALPHA) : 1.0f, true, "b" + rev, r.mmPerPx, &r.sections);
        if (r.preview) {
            const std::string& pid = *r.preview;
            std::vector<DrawBody> pv;
            if (r.operation == "cut")
                pv = bodiesOf({api::StateRef::Kind::PreviewTool, pid}, COLOR_PREVIEW_CUT.color, float(PREVIEW_ALPHA), false, "pt" + pid, r.mmPerPx);
            else if (r.operation == "intersect")
                pv = bodiesOf({api::StateRef::Kind::Preview, pid}, COLOR_PREVIEW_INTERSECT.color, float(PREVIEW_ALPHA), false, "p" + pid, r.mmPerPx);
            else
                pv = bodiesOf({api::StateRef::Kind::Preview, pid}, COLOR_PREVIEW_ADD.color, float(PREVIEW_ALPHA), false, "p" + pid, r.mmPerPx);
            for (auto& b : pv) {
                b.pickFaces = r.previewPickable;
                out.bodies.push_back(std::move(b));
            }
        }
    } else if (el.isAssembly()) {
        out.bodies = assemblyBodies(r);
        if (r.mode == SceneRequest::Mode::Part) addWelds(r, out);
    } else {
        const bool flat = r.unfolded && api_geometry::of(s_).bodies(api::StateRef::flat()).ok();
        out.bodies = bodiesOf(flat ? api::StateRef::flat() : api::StateRef::final(), COLOR_BODY.color,
                              r.shownBases.empty() ? 1.0f : float(PREVIEW_ALPHA), true, (flat ? "flat" : "f") + rev, r.mmPerPx, &r.sections);
        if (r.mode == SceneRequest::Mode::Part)
            if (auto ov = api_geometry::of(s_).sheetOverlaps(flat, kernel::TessParams{chordFor(r.mmPerPx, 0), VIEW_ANGLE_TOL}))
                for (const auto& m : *ov) {
                    DrawOverlap d;
                    auto at = [&](uint32_t i) { return QVector3D(m.positions[3 * i], m.positions[3 * i + 1], m.positions[3 * i + 2]); };
                    for (size_t t = 0; t + 2 < m.triangles.size(); t += 3)
                        for (int c = 0; c < 3; ++c) d.triangles.push_back(at(m.triangles[t + size_t(c)]));
                    for (const auto& e : m.edges)
                        for (const auto& pl : e.polylines) {
                            std::vector<QVector3D> line;
                            for (size_t i = 0; i + 2 < pl.size(); i += 3) line.emplace_back(pl[i], pl[i + 1], pl[i + 2]);
                            d.lines.push_back(std::move(line));
                        }
                    out.overlaps.push_back(std::move(d));
                }
        for (const auto& id : r.shownBases)
            for (auto& b : bodiesOf(api::StateRef::after(id), COLOR_BASE_BODY.color, 1.0f, false, "base" + rev + "/" + id, r.mmPerPx))
                out.bodies.push_back(std::move(b));
    }
    if (!el.isAssembly()) {
        QColor partColor = COLOR_BODY.color;
        if (el.material()) partColor = QColor(QString::fromStdString((*el.material())["color"].get<std::string>()));
        if (el.color()) partColor = QColor(QString::fromStdString(*el.color()));
        std::map<std::string, std::map<std::string, QColor>> faces;
        api::StateRef colorState = api::StateRef::final();
        if (r.mode == SceneRequest::Mode::Sketch) colorState = beforeRef(r.sketch);
        else if (r.mode == SceneRequest::Mode::FeatureEdit) colorState = r.editing ? beforeRef(*r.editing) : api::StateRef::final();
        if (auto fc = api_elements::of(s_).faceColors(colorState))
            for (const auto& c : *fc) faces[c.bodyId][c.face] = QColor(QString::fromStdString(c.color));
        std::shared_ptr<const appearance::Looks> looks;
        if (r.textured)
            if (auto lk = api_appearance::of(s_).resolvedAppearances(colorState)) looks = *lk;
        for (auto& b : out.bodies) {
            if (!b.pickable || b.color != COLOR_BODY.color) continue;
            b.color = partColor;
            if (auto it = faces.find(b.mesh.bodyId); it != faces.end()) b.faceColors = it->second;
            b.key += "/" + partColor.name().toStdString() + "/" + std::to_string(b.faceColors.size());
            if (looks)
                for (size_t li = 0; li < looks->bodies.size(); ++li)
                    if (looks->bodies[li].bodyId == b.mesh.bodyId) b.looks = looks, b.look = int(li);
        }
    }
    if (!el.isAssembly() && el.context())
        if (auto cm = api_assembly::of(s_).contextTessellation(kernel::TessParams{chordFor(r.mmPerPx, 0), VIEW_ANGLE_TOL}, acceptChordFor(r.mmPerPx, 0)))
            for (auto& m : *cm) {
                DrawBody db;
                db.key = "ctx" + rev + "/" + m.bodyId + "/" + std::to_string(reinterpret_cast<uintptr_t>(m.positions.data()));
                db.mesh = std::move(m);
                db.color = COLOR_CONTEXT.color;
                db.alpha = float(INSTANCE_TRANSPARENT_ALPHA);
                db.pickable = true;
                out.bodies.push_back(std::move(db));
            }
    double maxDim = 0;
    BBox3 all;
    if (auto infos = api_geometry::of(s_).bodies(api::StateRef::final()))
        for (const auto& b : *infos)
            if (!b.bbox.isEmpty()) {
                maxDim = std::max(maxDim, b.bbox.sizes().maxCoeff());
                all.extend(b.bbox);
            }
    for (const auto& b : out.bodies)
        if (el.isAssembly())
            for (size_t i = 0; i + 2 < b.mesh.positions.size(); i += 3) {
                const Point3 p(b.mesh.positions[i], b.mesh.positions[i + 1], b.mesh.positions[i + 2]);
                all.extend(p);
                maxDim = std::max(maxDim, all.sizes().maxCoeff());
            }
    out.planeHalf = std::max(PLANE_MIN_HALF_MM, PLANE_BBOX_FACTOR * maxDim);
    api::StateRef shown = api::StateRef::final();
    if (r.mode == SceneRequest::Mode::Sketch) shown = beforeRef(r.sketch);
    else if (r.mode == SceneRequest::Mode::FeatureEdit)
        shown = r.preview ? api::StateRef{api::StateRef::Kind::Preview, *r.preview} : (r.editing ? beforeRef(*r.editing) : api::StateRef::final());
    if (auto g = api_geometry::of(s_).referenceGeometry(shown)) {
        const Point3 c = all.isEmpty() ? Point3::Zero() : Point3(all.center());
        auto nameOf = [&](const std::string& id) {
            const auto f = el.find(id);
            return QString::fromStdString(f ? f->name() : id);
        };
        for (const auto& [id, pl] : g->planes) {
            const Point3 pc = pl.toWorld(pl.toLocal(c));
            out.refPlanes.push_back({id, nameOf(id), pl, QVector3D(float(pc.x()), float(pc.y()), float(pc.z()))});
        }
        for (const auto& [id, a] : g->axes)
            out.refAxes.push_back({id, nameOf(id), QVector3D(float(a.point.x()), float(a.point.y()), float(a.point.z())),
                                   QVector3D(float(a.dir.x()), float(a.dir.y()), float(a.dir.z()))});
        auto qv = [](const Vec3& v) { return QVector3D(float(v.x()), float(v.y()), float(v.z())); };
        for (const auto& [id, cs] : g->csys) out.csys.push_back({id, nameOf(id), qv(cs.origin), qv(cs.x), qv(cs.y), qv(cs.normal)});
        for (const auto& [id, pt] : g->points) out.refPoints.push_back({id, nameOf(id), qv(pt)});
        for (const auto& [id, cv] : g->curves) {
            DrawCurve dc{id, nameOf(id), {}};
            for (const auto& p : cv.points) dc.points.push_back(qv(p));
            out.curves.push_back(std::move(dc));
        }
        for (const auto& [id, m] : g->surfaces) {
            DrawBody db;
            db.key = "surface/" + rev + "/" + id + "/" + std::to_string(int(shown.kind)) + shown.id + "/" + std::to_string(m.positions.size());
            db.mesh = m;
            db.color = COLOR_SURFACE.color;
            db.alpha = float(SURFACE_ALPHA);
            db.pickable = false;
            db.pickAs = PickTarget{PickTarget::Kind::Plane, {}, paramSurfacePickName(id)};
            out.bodies.push_back(std::move(db));
        }
    }
    if (el.isAssembly() && r.mode != SceneRequest::Mode::Sketch)
        if (const auto a = api_assembly::of(s_).assembly()) {
            const Point3 c = all.isEmpty() ? Point3::Zero() : Point3(all.center());
            auto q = [](const Point3& p) { return QVector3D(float(p.x()), float(p.y()), float(p.z())); };
            for (const auto& d : api_geometry::of(s_).nestedReferenceGeometry()) {
                const auto* e = a->find(d.node);
                const QString label = QString::fromStdString((e ? e->name + ": " : std::string()) + d.name);
                const std::string id = d.node + "/" + d.id;
                if (d.kind == regen::AssemblyDatum::Kind::Plane) {
                    out.nested.planes.push_back({id, label, d.plane, q(d.plane.toWorld(d.plane.toLocal(c)))});
                } else if (d.kind == regen::AssemblyDatum::Kind::Axis) {
                    out.nested.axes.push_back({id, label, q(d.point), QVector3D(float(d.dir.x()), float(d.dir.y()), float(d.dir.z()))});
                } else if (d.kind == regen::AssemblyDatum::Kind::Point) {
                    if (r.partPlanes) out.refPoints.push_back({id, label, q(d.point)});
                } else if (d.kind == regen::AssemblyDatum::Kind::Csys) {
                    if (r.partPlanes) out.refPoints.push_back({id, label, q(d.plane.origin)});
                } else {
                    if (r.partPlanes) {
                        const Plane& fr = d.entities.frame;
                        out.nested.planes.push_back({id, label + QString(txt("ui.common.plane2")), fr, q(fr.toWorld(fr.toLocal(c)))});
                    }
                    for (const auto& pl : d.polylines) {
                        std::vector<QVector3D> line;
                        for (const auto& p : pl) line.push_back(q(p));
                        out.nested.sketchLines.push_back(std::move(line));
                    }
                }
            }
            if (r.partPlanes) {
                const auto d = api::core(s_).document().document;
                for (const auto& e : a->instances) {
                    if (!e.state || e.error || e.suppressed || e.hidden || !e.pattern.empty() || !e.connection.empty()) continue;
                    regen::Motion3 m = e.world;
                    const std::string top = e.path.substr(0, e.path.find('/'));
                    if (const auto it = r.dragMotions.find(top); it != r.dragMotions.end())
                        if (const auto* te = a->find(top)) m = it->second * regen::Motion3{te->world.R.transpose(), -(te->world.R.transpose() * te->world.t)} * e.world;
                    const int pe = e.file.empty() ? d->elementIndex(e.element) : -1;
                    auto nameOf = [&](const std::string& id) {
                        const auto f = pe >= 0 ? d->elements()[size_t(pe)].find(id) : nullptr;
                        return QString::fromStdString(f ? f->name() : id);
                    };
                    auto add = [&](const std::string& id, const QString& name, const Plane& local) {
                        Plane w;
                        w.origin = m.apply(local.origin);
                        w.x = m.R * local.x, w.y = m.R * local.y, w.normal = m.R * local.normal;
                        out.nested.planes.push_back({e.path + "/" + id, QString::fromStdString(e.name + ": ") + name, w,
                                                     q(w.toWorld(w.toLocal(c)))});
                    };
                    for (const auto& pd : DATUM_PLANES) add(pd.id, QString::fromUtf8(txt(pd.label)), *api_geometry::Geometry::datumPlane(pd.id));
                    for (const auto& [id, pl] : e.state->planes) add(id, nameOf(id), pl);
                    for (const auto& [id, sk] : e.state->sketches) add(id, nameOf(id) + txt("ui.common.plane2"), sk.frame);
                    auto axis = [&](const std::string& id, const QString& name, const Point3& p, const Vec3& dir) {
                        const Vec3 wd = m.R * dir;
                        out.nested.partAxes.push_back({e.path + "/" + id, QString::fromStdString(e.name + ": ") + name, q(m.apply(p)),
                                                       QVector3D(float(wd.x()), float(wd.y()), float(wd.z()))});
                    };
                    const Vec3 units[3] = {Vec3::UnitX(), Vec3::UnitY(), Vec3::UnitZ()};
                    for (int i = 0; i < 3; ++i) axis(DATUM_AXES[i].id, QString::fromUtf8(txt(DATUM_AXES[i].label)), Point3::Zero(), units[i]);
                    for (const auto& [id, ax] : e.state->axes) axis(id, nameOf(id), ax.point, ax.dir);
                    for (const auto& g : e.state->gears) axis(g.feature, nameOf(g.feature), g.origin, g.dir);
                    out.nested.partOrigins.push_back({e.path + "/origin", q(m.apply(Point3::Zero()))});
                    const regen::Motion3 delta = m * regen::inverse(e.world);
                    auto worldAxis = [&](const std::string& id, const QString& name, const Vec3& p, const Vec3& dir) {
                        const Vec3 wd = delta.R * dir;
                        out.nested.partAxes.push_back({id, QString::fromStdString(e.name + ": ") + name, q(delta.apply(p)),
                                                       QVector3D(float(wd.x()), float(wd.y()), float(wd.z()))});
                    };
                    for (const auto& fa : api_assembly::of(s_).faceAxes(e.path)) worldAxis(fa.ref, faceAxisCaption(s_, fa), fa.point, fa.dir);
                    for (const auto& ref : r.derivedRefs) {
                        if (ref.rfind(e.path + "/", 0) != 0 || ref.find('/', e.path.size() + 1) < ref.find('(')) continue;
                        const auto p = api_assembly::of(s_).matePrimitive(ref);
                        if (!p) continue;
                        if (p->kind == regen::MatePrimitive::Kind::Point) out.nested.partOrigins.push_back({ref, q(delta.apply(p->p))});
                        else worldAxis(ref, {}, p->p, p->w);
                    }
                }
            }
        }
    if (auto threads = api_geometry::of(s_).threads(shown); threads && !threads->empty()) {
        DrawBody tb;
        tb.key = "thread" + rev + std::to_string(threads->size());
        tb.mesh.bodyId = "threads";
        tb.color = COLOR_THREAD.color;
        tb.pickable = false;
        tb.edgeColor = COLOR_THREAD.color;
        for (const auto& t : *threads) {
            int rings = int(std::floor(t.length / t.pitch)) + 1;
            int step = 1;
            while (rings / step > THREAD_MAX_RINGS) ++step;
            const Vec3 u = t.dir.unitOrthogonal(), v = t.dir.cross(u);
            exchange::EdgePolylines e;
            for (int i = 0; i < rings; i += step) {
                const Point3 c = t.origin + (i * t.pitch) * t.dir;
                const double rr = threadRingRadius(t.radius + t.taper * i * t.pitch / 2, t.internal);
                std::vector<float> pl;
                for (int k = 0; k <= THREAD_RING_SEGMENTS; ++k) {
                    const double a = 2 * std::numbers::pi * k / THREAD_RING_SEGMENTS;
                    const Point3 q = c + rr * (std::cos(a) * u + std::sin(a) * v);
                    pl.insert(pl.end(), {float(q.x()), float(q.y()), float(q.z())});
                }
                e.polylines.push_back(std::move(pl));
            }
            tb.mesh.edges.push_back(std::move(e));
        }
        out.bodies.push_back(std::move(tb));
    }
    for (const auto& b : out.bodies) out.failedFaces += b.mesh.failedFaces.size();
    out.sectionsPending = sectionsPending_;
    return out;
}

std::vector<DrawWeld> SceneBuilder::weldLines(const doc::Element& asmEl, const std::vector<DrawBody>& bodies) {
    std::vector<DrawWeld> out;
    for (const auto& w : asmEl.welds()) {
        if (!w.contains("edges")) continue;
        DrawWeld dw;
        dw.id = w.value("id", std::string());
        for (const auto& e : w["edges"]) {
            const std::string ref = e.get<std::string>();
            for (const auto& b : bodies) {
                const auto slash = b.mesh.bodyId.rfind('/');
                if (slash == std::string::npos) continue;
                const std::string path = b.mesh.bodyId.substr(0, slash + 1);
                if (ref.rfind(path, 0) != 0) continue;
                const std::string name = ref.substr(path.size());
                for (const auto& ed : b.mesh.edges) {
                    if (ed.name != name) continue;
                    for (const auto& pl : ed.polylines) {
                        std::vector<QVector3D> q;
                        for (size_t i = 0; i + 2 < pl.size(); i += 3) q.emplace_back(pl[i], pl[i + 1], pl[i + 2]);
                        if (q.size() >= 2) dw.polylines.push_back(std::move(q));
                    }
                }
            }
        }
        if (!dw.polylines.empty()) out.push_back(std::move(dw));
    }
    return out;
}

void SceneBuilder::addWelds(const SceneRequest& r, SceneContent& out) const {
    const auto a = api_assembly::of(s_).assembly();
    if (!a) return;
    auto ws = api_sheet::of(s_).weldDisplay({chordFor(r.mmPerPx, 0), VIEW_ANGLE_TOL}, r.sections);
    const std::string sectionsKey = r.sections.empty() ? std::string() : "/" + std::to_string(std::hash<std::string>{}(api::Json(r.sections).dump()));
    if (!ws) return;
    for (auto& w : *ws) {
        std::optional<regen::Motion3> move;
        if (auto dm = r.dragMotions.find(w.host); dm != r.dragMotions.end())
            if (const auto* t = a->find(w.host)) move = dm->second * regen::Motion3{t->world.R.transpose(), -(t->world.R.transpose() * t->world.t)};
        auto at = [&](float x, float y, float z) { return move ? move->apply(Point3(x, y, z)) : Point3(x, y, z); };
        DrawWeld dw;
        dw.id = w.id;
        for (const auto& pl : w.polylines) {
            std::vector<QVector3D> q;
            for (const auto& p : pl) {
                const Point3 m = at(float(p.x()), float(p.y()), float(p.z()));
                q.emplace_back(float(m.x()), float(m.y()), float(m.z()));
            }
            if (q.size() >= 2) dw.polylines.push_back(std::move(q));
        }
        if (!dw.polylines.empty()) out.weldLines.push_back(std::move(dw));
        if (!w.body) continue;
        DrawBody db;
        db.mesh = std::move(*w.body);
        if (move) {
            for (size_t i = 0; i + 2 < db.mesh.positions.size(); i += 3) {
                const Point3 p = at(db.mesh.positions[i], db.mesh.positions[i + 1], db.mesh.positions[i + 2]);
                for (int k = 0; k < 3; ++k) db.mesh.positions[i + size_t(k)] = float(p[k]);
            }
            for (size_t i = 0; i + 2 < db.mesh.normals.size(); i += 3) {
                const Vec3 n = move->applyDir(Vec3(db.mesh.normals[i], db.mesh.normals[i + 1], db.mesh.normals[i + 2]));
                for (int k = 0; k < 3; ++k) db.mesh.normals[i + size_t(k)] = float(n[k]);
            }
            for (auto& ed : db.mesh.edges)
                for (auto& pl : ed.polylines)
                    for (size_t i = 0; i + 2 < pl.size(); i += 3) {
                        const Point3 p = at(pl[i], pl[i + 1], pl[i + 2]);
                        for (int k = 0; k < 3; ++k) pl[i + size_t(k)] = float(p[k]);
                    }
        }
        db.mesh.edges.clear();
        db.color = COLOR_WELD_BODY.color;
        db.pickable = false;
        db.pickAs = PickTarget{PickTarget::Kind::Weld, {}, w.id};
        std::string key = "w" + std::to_string(r.revision) + "/" + db.mesh.bodyId + "/" + std::to_string(db.mesh.chordTol) + sectionsKey;
        if (move)
            for (int k = 0; k < 3; ++k) key += "/" + std::to_string(move->t[k]) + "/" + std::to_string(move->R(k, 0)) + std::to_string(move->R(k, 1));
        db.key = key;
        out.bodies.push_back(std::move(db));
    }
}

QColor SceneBuilder::instanceColor(const doc::Document& d, const regen::InstanceEntry& e) {
    const std::string top = e.path.substr(0, e.path.find('/'));
    for (const auto& in : d.active().instances())
        if (in.id() == top && in.color()) return QColor(QString::fromStdString(*in.color()));
    if (!e.connection.empty()) return COLOR_FASTENER.color;
    const doc::Document* ed = &d;
    const bool library = doc::isLibraryRef(e.file);
    if (library) {
        const doc::LibraryPart* lp = d.libraryPart(doc::libraryRefId(e.file));
        ed = lp && lp->document ? lp->document.get() : nullptr;
    } else if (!e.file.empty()) {
        ed = nullptr;
    }
    const int ei = ed ? ed->elementIndex(e.element) : -1;
    if (ei >= 0) {
        const auto& pe = ed->elements()[size_t(ei)];
        if (pe.color()) return QColor(QString::fromStdString(*pe.color()));
        if (pe.material() && pe.material()->contains("color")) return QColor(QString::fromStdString((*pe.material())["color"].get<std::string>()));
    }
    return library ? COLOR_LIBRARY_PART.color : COLOR_BODY.color;
}

std::vector<DrawBody> SceneBuilder::assemblyBodies(const SceneRequest& r) const {
    std::vector<DrawBody> out;
    const auto a = api_assembly::of(s_).assembly();
    if (!a) return out;
    const auto d = api::core(s_).document().document;
    std::map<std::string, std::shared_ptr<const exchange::BodyMesh>> shared;
    std::shared_ptr<const appearance::Looks> looks;
    std::map<std::string, int> lookOf;
    if (r.textured)
        if (auto lk = api_appearance::of(s_).resolvedAppearances(api::StateRef::final()); lk && *lk) {
            looks = *lk;
            for (size_t li = 0; li < looks->bodies.size(); ++li) lookOf[looks->bodies[li].bodyId] = int(li);
        }
    for (const auto& e : a->instances) {
        if (!e.state || e.hidden || e.suppressed || e.error) continue;
        const QColor color = instanceColor(*d, e);
        regen::Motion3 world = e.world;
        if (!r.dragMotions.empty()) {
            for (std::string top = e.path;;) {
                if (auto dm = r.dragMotions.find(top); dm != r.dragMotions.end())
                    if (const auto* t = a->find(top)) {
                        const regen::Motion3 inv{t->world.R.transpose(), -(t->world.R.transpose() * t->world.t)};
                        world = dm->second * (inv * e.world);
                        break;
                    }
                const size_t sl = top.rfind('/');
                if (sl == std::string::npos) break;
                top.resize(sl);
            }
        }
        const auto stretchIt = r.stretch.find(e.path);
        const double ky = stretchIt == r.stretch.end() ? 1.0 : stretchIt->second;
        auto local = [ky](float x, float y, float z) { return Point3(x, ky * y, z); };
        for (const auto& b : e.state->bodies) {
            kernel::TessParams tp{chordFor(r.mmPerPx, 0), VIEW_ANGLE_TOL};
            const double accept = acceptChordFor(r.mmPerPx, 0);
            DrawBody db;
            bool waiting = false;
            if (r.sections.empty()) {
                const std::string shareKey = (e.stateKey ? "k" + std::to_string(e.stateKey)
                                                         : "p" + std::to_string(reinterpret_cast<uintptr_t>(e.state.get())) + "r" +
                                                               std::to_string(r.revision)) + "/" + b.id;
                auto& slot = shared[shareKey];
                if (!slot) {
                    auto m = api_assembly::of(s_).instanceTessellation(e.path, b.id, tp, accept);
                    if (!m) continue;
                    slot = std::make_shared<const exchange::BodyMesh>(std::move(*m));
                }
                db.local = slot;
                db.meshKey = "m/" + shareKey + "/" + std::to_string(slot->chordTol) + "/" + std::to_string(slot->positions.size()) + "/" +
                             std::to_string(slot->faceRanges.size()) + "/" + std::to_string(slot->edges.size());
                db.mesh = *slot;
            } else {
                auto m = api_assembly::requestInstanceSectionTessellation(s_, e.path, b.id, tp, r.sections, accept);
                if (!m) continue;
                if (!m->ready) sectionsPending_ = true;
                db.mesh = std::move(m->mesh);
                db.hatchFaces = cutFaces(db.mesh);
                waiting = !m->ready;
            }
            db.mesh.bodyId = e.path + "/" + b.id;
            if (auto li = lookOf.find(db.mesh.bodyId); li != lookOf.end()) db.looks = looks, db.look = li->second;
            const auto& W = world;
            for (size_t i = 0; i + 2 < db.mesh.positions.size(); i += 3) {
                const Point3 p = W.apply(local(db.mesh.positions[i], db.mesh.positions[i + 1], db.mesh.positions[i + 2]));
                for (int k = 0; k < 3; ++k) db.mesh.positions[i + size_t(k)] = float(p[k]);
            }
            for (size_t i = 0; i + 2 < db.mesh.normals.size(); i += 3) {
                const Vec3 n = W.applyDir(Vec3(db.mesh.normals[i], db.mesh.normals[i + 1], db.mesh.normals[i + 2]));
                for (int k = 0; k < 3; ++k) db.mesh.normals[i + size_t(k)] = float(n[k]);
            }
            for (auto& ed : db.mesh.edges)
                for (auto& pl : ed.polylines)
                    for (size_t i = 0; i + 2 < pl.size(); i += 3) {
                        const Point3 p = W.apply(local(pl[i], pl[i + 1], pl[i + 2]));
                        for (int k = 0; k < 3; ++k) pl[i + size_t(k)] = float(p[k]);
                    }
            for (auto& v : db.mesh.vertices) {
                const Point3 p = W.apply(local(v.position[0], v.position[1], v.position[2]));
                for (int k = 0; k < 3; ++k) v.position[size_t(k)] = float(p[k]);
            }
            if (db.local)
                db.model = QMatrix4x4(float(W.R(0, 0)), float(W.R(0, 1)), float(W.R(0, 2)), float(W.t[0]),
                                      float(W.R(1, 0)), float(W.R(1, 1)), float(W.R(1, 2)), float(W.t[1]),
                                      float(W.R(2, 0)), float(W.R(2, 1)), float(W.R(2, 2)), float(W.t[2]),
                                      0.f, 0.f, 0.f, 1.f);
            if (db.local && ky != 1.0) db.model.scale(1.f, float(ky), 1.f);
            db.color = r.highlight.count(e.path) ? COLOR_INTERFERENCE.color : color;
            db.alpha = e.transparent ? float(INSTANCE_TRANSPARENT_ALPHA) : 1.0f;
            db.pickable = true;
            std::string key = "a" + std::to_string(r.revision) + "/" + db.mesh.bodyId + "/" + std::to_string(db.mesh.chordTol) + "/" + db.color.name().toStdString() +
                              std::to_string(db.alpha);
            for (int k = 0; k < 3; ++k) key += "/" + std::to_string(W.t[k]);
            for (int k = 0; k < 9; ++k) key += "/" + std::to_string(W.R(k / 3, k % 3));
            if (ky != 1.0) key += "/s" + std::to_string(ky);
            key += "/" + std::to_string(db.mesh.positions.size()) + "/" + std::to_string(db.mesh.faceRanges.size()) + "/" +
                   std::to_string(db.mesh.edges.size()) + "/" + std::to_string(std::hash<std::string>{}(api::Json(r.sections).dump())) +
                   (waiting ? "/w" : "");
            db.key = key;
            out.push_back(std::move(db));
        }
    }
    return out;
}

std::vector<DrawForceLabel> SceneBuilder::forceLabels(const regen::AssemblyState& a) {
    std::vector<DrawForceLabel> out;
    for (const auto& e : a.instances) {
        if (e.depth != 0 || !e.state || !e.state->elastic || e.hidden || e.suppressed || e.error) continue;
        const regen::ElasticEntry& el = *e.state->elastic;
        if (!el.current || el.state.empty()) continue;
        const bool moment = el.params.kind == elastic::Kind::Torsion || el.params.kind == elastic::Kind::Spiral;
        const QString t = text(moment ? "ui.view.momentLabel" : "ui.view.forceLabel",
                               {{"name", QString::fromStdString(e.name)}, {"force", formatNumber(el.current->force)}});
        out.push_back({e.path, t, QVector3D(float(e.world.t.x()), float(e.world.t.y()), float(e.world.t.z()))});
    }
    return out;
}

std::vector<DrawRegion> SceneBuilder::regions(const SceneRequest& r) const {
    std::vector<DrawRegion> out;
    if (r.mode != SceneRequest::Mode::Part && !r.profilesPanel) return out;
    std::set<std::string> shown;
    for (const auto& id : r.shownSketches ? *r.shownSketches : api_features::of(s_).visibleSketches()) shown.insert(id);
    if (r.profilesPanel && !r.panelSketch.empty()) shown.insert(r.panelSketch);
    for (const auto& id : shown) {
        auto st = api_sketch::of(s_).sketchState(id);
        if (!st) continue;
        for (const auto& reg : st->result.profiles.regions) {
            Point2 lo(1e300, 1e300), hi(-1e300, -1e300);
            auto ext = [&](const Point2& q) { lo = lo.cwiseMin(q), hi = hi.cwiseMax(q); };
            for (const auto& seg : reg.outer.segments) {
                if (seg.kind == sketch::Segment::Kind::Line) ext(seg.p1), ext(seg.p2);
                else if (seg.kind == sketch::Segment::Kind::Spline)
                    for (const auto& q : seg.curve.poles) ext(q);
                else {
                    const double m = std::max(seg.radius, seg.minorRadius);
                    ext(seg.center - Point2(m, m)), ext(seg.center + Point2(m, m));
                }
            }
            const double diag = hi.x() >= lo.x() ? (hi - lo).norm() : 0.0;
            auto m = api_sketch::of(s_).regionMesh(id, reg.regionId, chordFor(r.mmPerPx, diag));
            if (!m) continue;
            DrawRegion dr{id, reg.regionId, {}};
            for (const auto& t : m->triangles)
                for (int k : t) {
                    const Point3 w = st->frame.toWorld(m->vertices[size_t(k)]);
                    dr.triangles.push_back(QVector3D(float(w.x()), float(w.y()), float(w.z())));
                }
            out.push_back(std::move(dr));
        }
    }
    return out;
}

SceneContent buildScene(api::Session& s, const SceneRequest& r) { return SceneBuilder(s).build(r); }
std::vector<DrawRegion> sceneRegions(api::Session& s, const SceneRequest& r) { return SceneBuilder(s).regions(r); }
double sceneChordFor(double mmPerPx, double diag) { return SceneBuilder::chordFor(mmPerPx, diag); }
double sceneAcceptChordFor(double mmPerPx, double diag) { return SceneBuilder::acceptChordFor(mmPerPx, diag); }
bool sceneNeedsRetessellation(const std::vector<DrawBody>& bodies, double mmPerPx) {
    return SceneBuilder::needsRetessellation(bodies, mmPerPx);
}
double threadRingRadius(double r, bool internal) { return SceneBuilder::threadRingRadius(r, internal); }
std::vector<api::Json> viewSections(const std::vector<api_sections::SectionInfo>& all, const std::optional<std::string>& editing,
                                    const api::Json* panelDef) {
    return SceneBuilder::viewSections(all, editing, panelDef);
}
std::vector<DrawWeld> weldLines(const doc::Element& asmEl, const std::vector<DrawBody>& bodies) {
    return SceneBuilder::weldLines(asmEl, bodies);
}
QColor instanceColor(const doc::Document& d, const regen::InstanceEntry& e) { return SceneBuilder::instanceColor(d, e); }
std::vector<DrawForceLabel> forceLabels(const regen::AssemblyState& a) { return SceneBuilder::forceLabels(a); }

bool isolatedBody(const std::string& bodyId, const std::set<std::string>& isolated) {
    for (const auto& x : isolated)
        if (bodyId == x || (bodyId.size() > x.size() && bodyId.compare(0, x.size(), x) == 0 && bodyId[x.size()] == '/')) return true;
    return false;
}

void isolateScene(SceneContent& scene, const std::set<std::string>& isolated) {
    if (isolated.empty()) return;
    auto& b = scene.bodies;
    b.erase(std::remove_if(b.begin(), b.end(), [&](const DrawBody& x) { return x.pickAs || !isolatedBody(x.mesh.bodyId, isolated); }), b.end());
    scene.weldLines.clear();
}

void overlayFaceColors(SceneContent& scene, const std::map<std::string, QColor>& faces) {
    if (faces.empty()) return;
    for (auto& b : scene.bodies) {
        if (!b.pickable) continue;
        size_t n = 0;
        for (const auto& fr : b.mesh.faceRanges)
            if (const auto it = faces.find(fr.name); it != faces.end()) {
                b.faceColors[fr.name] = it->second;
                ++n;
            }
        if (n == 0) continue;
        std::string k = "|overlay";
        for (const auto& [name, c] : b.faceColors) k += "|" + name + "=" + c.name().toStdString();
        b.key += k;
    }
}

}
