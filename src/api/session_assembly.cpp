// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/session_state.h"
#include "doc/library_standard.h"
#include "api/assembly_detail.h"

#include "api/body_mesh.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "kernel/operation_params.h"
#include "regen/tables.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "regen/refs.h"
#include "base_geom/approx.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include <Eigen/Eigenvalues>

#include "sketch/trim.h"

#include "api/errors.h"
#include "api/rename_refs.h"
#include "api/model_lookup.h"
#include "api/feature_commands.h"
#include "api/owned_cuts.h"
#include "api/export_common.h"
#include "api/sections.h"
#include "regen_assembly/assembly_solve.h"
#include "font/font.h"

#include "base_ids/ids.h"
#include "base_util/files.h"
#include "base_util/strings.h"
#include "base_util/number_format.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "doc/schema.h"
#include "doc/traverse.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"

#include <algorithm>
#include <cctype>
#include <array>
#include <chrono>
#include <filesystem>
#include <numbers>
#include <tuple>
#include <regex>
#include <set>

namespace construe::api {

namespace assembly_detail {

Result<std::vector<Json>> libraryCutDefs(const library::Package& p, const library::Cut& c, const std::string& size, const regen::Motion3& F0,
                                         const std::map<std::string, std::string>& formulas) {
    auto tool = library::cutTool(p, c, size, formulas);
    if (!tool) return tool.error();
    auto vec = [](const Vec3& v) { return Json::array({v.x(), v.y(), v.z()}); };
    std::vector<Json> out;
    for (int copyIndex = 0; copyIndex < tool->count; ++copyIndex) {
        regen::Motion3 turn;
        turn.R = Eigen::AngleAxisd(tool->angle * 3.14159265358979323846 / 180.0 * copyIndex / tool->count, Vec3::UnitY()).toRotationMatrix();
        const regen::Motion3 F = F0 * turn;
        const bool rev = !tool->revolve.empty() || tool->disc;
        Json def = Json::object();
        if (tool->disc) {
            const auto& dc = *tool->disc;
            const Vec3 o(dc.center[0], dc.center[1], dc.center[2]);
            const Vec3 ax = dc.axis == 'z' ? Vec3::UnitZ() : dc.axis == 'y' ? Vec3::UnitY() : Vec3::UnitX();
            const Vec3 fx = dc.axis == 'z' ? Vec3::UnitX() : dc.axis == 'y' ? Vec3::UnitZ() : Vec3::UnitY();
            def["frame"] = Json{{"origin", vec(F.apply(o))}, {"x", vec(F.R * fx)}, {"y", vec(F.R * ax.cross(fx))}, {"z", vec(F.R * ax)}};
            const double r = dc.radius, h = dc.width / 2;
            def["revolve"] = Json::array({Json::array({0.0, -h}), Json::array({r, -h}), Json::array({r, h}), Json::array({0.0, h})});
        } else {
            def["frame"] = Json{{"origin", vec(F.t)},
                                {"x", vec(F.R * Vec3::UnitX())},
                                {"y", vec(F.R * (rev ? Vec3(-Vec3::UnitZ()) : Vec3(Vec3::UnitY())))},
                                {"z", vec(F.R * (rev ? Vec3(Vec3::UnitY()) : Vec3(Vec3::UnitZ())))}};
        }
        if (!tool->revolve.empty()) {
            Json pts = Json::array();
            for (const auto& q : tool->revolve) pts.push_back(Json::array({q[0], q[1]}));
            def["revolve"] = pts;
            Json arcs = Json::array();
            for (size_t k = 0; k < tool->through.size(); ++k)
                if (tool->through[k]) arcs.push_back(Json{{"to", k}, {"through", Json::array({(*tool->through[k])[0], (*tool->through[k])[1]})}});
            if (!arcs.empty()) def["arcs"] = arcs;
        } else if (tool->box) {
            const auto& b = *tool->box;
            def["box"] = Json{{"x", Json::array({b[0][0], b[0][1]})}, {"y", Json::array({b[1][0], b[1][1]})}, {"z", Json::array({b[2][0], b[2][1]})}};
        } else if (tool->prism) {
            Json pts = Json::array();
            for (const auto& q : tool->prism->profile) pts.push_back(Json::array({q[0], q[1]}));
            def["prism"] = Json{{"profile", pts}, {"z", Json::array({tool->prism->z[0], tool->prism->z[1]})}};
        }
        out.push_back(std::move(def));
    }
    return out;
}

std::optional<regen::Motion3> atPlaceMotion(const regen::Motion3& M, const Vec3& p, const Vec3& n) {
    const Vec3 y = M.R * Vec3::UnitY();
    const double yn = y.dot(n);
    if (std::abs(yn) <= 1e-6) return std::nullopt;
    regen::Motion3 T;
    T.t = Vec3(0, (p - M.t).dot(n) / yn, 0);
    if (yn > 0) T.R = Eigen::AngleAxisd(std::numbers::pi, Vec3::UnitX()).toRotationMatrix();
    return M * T;
}

Placement placementOf(const regen::Motion3& m) {
    const Eigen::Quaterniond q(m.R);
    return {{m.t.x(), m.t.y(), m.t.z()}, {q.w(), q.x(), q.y(), q.z()}};
}

bool samePlacement(const std::array<double, 3>& p1, const std::array<double, 4>& q1, const std::array<double, 3>& p2,
                   const std::array<double, 4>& q2) {
    double diff = 0, qd = 0;
    for (int k = 0; k < 3; ++k) diff = std::max(diff, std::abs(p1[size_t(k)] - p2[size_t(k)]));
    for (int k = 0; k < 4; ++k) qd += q1[size_t(k)] * q2[size_t(k)];
    return diff <= 1e-9 && std::abs(std::abs(qd) - 1) <= 1e-12;
}

std::vector<doc::Section> sectionsOfDefs(const std::vector<Json>& defs, const std::string& top) {
    std::vector<doc::Section> all;
    for (const auto& def : defs)
        if (def.is_object()) all.push_back(doc::sectionFromJsonValue(def));
    return regen::activeSections(all, top);
}

}
using namespace assembly_detail;

void SessionState::placeNewInstance(const doc::Element& el, doc::Instance& in, const std::string& base,
                               const std::optional<std::array<double, 3>>& position) const {
    std::set<std::string> taken;
    for (const auto& x : el.instances()) taken.insert(x.name());
    for (int n = 1;; ++n)
        if (!taken.count(base + " <" + std::to_string(n) + ">")) {
            in.name() = base + " <" + std::to_string(n) + ">";
            break;
        }
    in.fixed() = el.instances().empty();
    if (position) {
        in.position() = *position;
    } else if (auto a = assembly(); a && !a->instances.empty()) {
        BBox3 all;
        all.setEmpty();
        for (const auto& e : a->instances)
            if (e.state)
                for (const auto& b : e.state->bodies) {
                    regen::extendPlaced(all, kernel::measure(k_).bbox(b.shape), e.world);
                }
        if (!all.isEmpty()) in.position() = {all.max().x() + INSERT_GAP_FRACTION * all.diagonal().norm(), all.min().y(), all.min().z()};
    }
}

std::vector<doc::Instance::FormPlacement> SessionState::instanceForm(const regen::AssemblyState& st, const regen::InstanceEntry& node) {
    std::vector<doc::Instance::FormPlacement> out;
    if (!node.flex) return out;
    for (const auto& u : node.flex->flexUnits) {
        const std::string path = node.path + "/" + u;
        const auto* e = st.find(path);
        const auto* parent = st.find(path.substr(0, path.rfind('/')));
        if (!e || !parent) continue;
        const Placement p = placementOf(regen::inverse(parent->world) * e->world);
        out.push_back({u, p.position, p.rotation});
    }
    return out;
}

void SessionState::syncAssemblyPositions() {
    if (!doc().active().isAssembly()) return;
    PartResultPtr pr;
    {
        std::lock_guard lk(mu_);
        pr = published_;
    }
    if (!pr || !pr->assembly || pr->revision != revision_) return;
    doc::Document nd = doc();
    bool changed = false;
    if (nd.active().explodedActive()) {
        if (!pr->assembly->exploded) return;
        doc::Exploded x = *nd.active().explodedView();
        std::vector<doc::ExplodedPlacement> ps;
        for (const auto& in : nd.active().instances()) {
            const auto* e = pr->assembly->find(in.id());
            if (!e || e->suppressed || e->error || pr->assembly->explodedFollow.count(in.id())) continue;
            const Placement p = placementOf(e->world);
            ps.push_back({in.id(), p.position, p.rotation});
        }
        if (x.placements())
            for (const auto& p : *x.placements())
                if (p.instance.find('/') != std::string::npos && !pr->assembly->explodedFollow.count(p.instance)) ps.push_back(p);
        auto same = [](const doc::ExplodedPlacement& a, const doc::ExplodedPlacement& b) {
            double diff = 0, qd = 0;
            for (int k = 0; k < 3; ++k) diff = std::max(diff, std::abs(a.position[size_t(k)] - b.position[size_t(k)]));
            for (int k = 0; k < 4; ++k) qd += a.rotation[size_t(k)] * b.rotation[size_t(k)];
            return a.instance == b.instance && diff <= 1e-9 && std::abs(std::abs(qd) - 1) <= 1e-12;
        };
        const bool equal = x.placements() && x.placements()->size() == ps.size() &&
                           std::equal(ps.begin(), ps.end(), x.placements()->begin(), same);
        if (!equal) x.placements() = ps;
        if (pr->assembly->explodedAuto || pr->assembly->explodedNew) x.suppressedMates() = pr->assembly->explodedSuppressed;
        x.knownMates().emplace();
        for (const auto& m : nd.active().mates()) x.knownMates()->push_back(m.id());
        if (!(x == *nd.active().explodedView())) {
            *nd.active().explodedView() = x;
            undo_->replaceCurrentService(std::move(nd));
        }
        return;
    }
    for (auto& in : nd.active().instances()) {
        const auto* e = pr->assembly->find(in.id());
        if (e && !e->error && !e->suppressed && e->kind == "assembly") {
            std::vector<doc::Instance::FormPlacement> form;
            for (auto& f : instanceForm(*pr->assembly, *e)) {
                const bool had = std::any_of(in.form().begin(), in.form().end(), [&](const auto& x) { return x.path == f.path; });
                const auto* ue = pr->assembly->find(in.id() + "/" + f.path);
                if (had || (ue && ue->formChanged)) form.push_back(std::move(f));
            }
            const bool same = form.size() == in.form().size() &&
                              std::equal(form.begin(), form.end(), in.form().begin(), [](const auto& a, const auto& b) {
                                  return a.path == b.path && samePlacement(a.position, a.rotation, b.position, b.rotation);
                              });
            if (!same) {
                in.form() = std::move(form);
                changed = true;
            }
        }
        if (!e || e->fixed || e->freeDof < 0) continue;
        const Placement p = placementOf(e->world);
        double diff = 0;
        for (int k = 0; k < 3; ++k) diff = std::max(diff, std::abs(p.position[size_t(k)] - in.position()[size_t(k)]));
        double qd = 0;
        for (int k = 0; k < 4; ++k) qd += p.rotation[size_t(k)] * in.rotation()[size_t(k)];
        if (diff > 1e-9 || std::abs(std::abs(qd) - 1) > 1e-12) {
            in.position() = p.position;
            in.rotation() = p.rotation;
            changed = true;
        }
    }
    for (auto& m : nd.active().mates()) {
        if (m.type() != "gear" || m.suppressed()) continue;
        const auto ms = std::find_if(pr->assembly->mates.begin(), pr->assembly->mates.end(), [&](const auto& x) { return x.id == m.id(); });
        if (ms == pr->assembly->mates.end() || ms->error) continue;
        const auto g = regen::mateGearPairAngles(k_, *pr->assembly, m);
        if (!g) continue;
        if (!m.angles() || std::abs((*m.angles())[0] - (*g)[0]) > 1e-9 || std::abs((*m.angles())[1] - (*g)[1]) > 1e-9) {
            m.angles() = *g;
            changed = true;
        }
    }
    for (auto& fp : nd.active().features()) {
        if (fp->type() != doc::FeatureType::Drive || fp->suppressed() || !fp->pattern()) continue;
        Json def = fp->pattern()->def();
        if (!def.value("coupling", true) || !def.contains("wheels") || !def["wheels"].is_array()) continue;
        auto& wheels = def["wheels"];
        size_t driver = 0;
        for (size_t i = 0; i < wheels.size(); ++i)
            if (wheels[i].value("role", std::string()) == "driver") {
                driver = i;
                break;
            }
        bool any = false;
        for (size_t i = 0; i < wheels.size(); ++i) {
            if (i == driver) continue;
            const auto g = regen::mateGearAngles(k_, *pr->assembly, wheels[driver].value("ref", std::string()), wheels[i].value("ref", std::string()));
            if (!g) continue;
            const Json now = Json::array({(*g)[0], (*g)[1]});
            const Json& was = wheels[i].contains("angles") ? wheels[i]["angles"] : Json();
            if (was.is_array() && was.size() == 2 && std::abs(was[0].get<double>() - (*g)[0]) <= 1e-9 && std::abs(was[1].get<double>() - (*g)[1]) <= 1e-9) continue;
            wheels[i]["angles"] = now;
            any = true;
        }
        if (!any) continue;
        doc::Feature f = *fp;
        std::get<doc::PatternData>(f.data()).def() = def;
        fp = std::make_shared<const doc::Feature>(std::move(f));
        changed = true;
    }
    for (auto& m : nd.active().mates()) {
        if (m.type() != "concentric" || !m.noRotation() || m.rotationAngle() || m.suppressed()) continue;
        const auto ms = std::find_if(pr->assembly->mates.begin(), pr->assembly->mates.end(), [&](const auto& x) { return x.id == m.id(); });
        if (ms == pr->assembly->mates.end() || ms->error) continue;
        if (const auto g = regen::mateConcentricAngle(k_, *pr->assembly, {m.refs()[0], m.refs()[1]})) {
            m.rotationAngle() = *g;
            changed = true;
        }
    }
    if (changed) undo_->replaceCurrentService(std::move(nd));
}

Status SessionState::checkAssemblyFeature(const Json& def) const {
    if (!doc().active().isAssembly()) return okStatus();
    const std::string type = def.is_object() && def.contains("type") && def["type"].is_string() ? def["type"].get<std::string>() : std::string();
    if (type != "plane" && type != "axis" && type != "csys" && type != "point" && type != "sketch" && type != "sketch3d" && type != "extrude" && type != "revolve" && type != "hole" && type != "frame" &&
        type != "pattern" && type != "tabSlot" && type != "drive" && type != "moldPocket" && type != "moldCooling")
        return notPart(doc().active().id());
    if ((type == "extrude" || type == "revolve") && (!def.contains("operation") || def["operation"] != "cut"))
        return invalidDefinition("operation", "/operation");
    if (type == "drive" && def.contains("wheels") && def["wheels"].is_array())
        for (const auto& w : def["wheels"]) {
            const std::string r = w.is_object() ? w.value("ref", std::string()) : std::string();
            const std::string top = r.substr(0, r.find('/'));
            const auto& ins = doc().active().instances();
            if (std::none_of(ins.begin(), ins.end(), [&](const doc::Instance& in) { return in.id() == top; })) return invalidDefinition("wheels", "/wheels");
        }
    if (def.contains("targets") && def["targets"].is_array())
        for (const auto& t : def["targets"]) {
            const std::string p = t.is_string() ? t.get<std::string>() : std::string();
            const std::string top = p.substr(0, p.find('/'));
            const auto& ins = doc().active().instances();
            const auto fr = doc().active().find(top);
            const bool member = fr && fr->type() == doc::FeatureType::Frame && p.size() > top.size() + 1;
            if (!member && std::none_of(ins.begin(), ins.end(), [&](const doc::Instance& in) { return in.id() == top; }))
                return invalidDefinition("targets", "/targets");
        }
    return okStatus();
}

const doc::Element* SessionState::elementOfEntry(const regen::InstanceEntry& e) const { return entryElement(doc(), &links_, e); }

const doc::Element* SessionState::modelOf(const std::string& file, const std::string& element) const {
    return api::modelElement(doc(), &links_, file.empty() ? file : regen::linkPath(regen::parentDir(selfPath()), file), element);
}

regen::StatePtr SessionState::assemblyVirtual() const {
    std::lock_guard lk(mu_);
    if (!published_ || !published_->assembly || !doc().active().isAssembly()) return nullptr;
    return published_->final;
}

bool SessionState::followLibraryDiameters() {
    if (!doc().active().isAssembly()) return false;
    PartResultPtr r;
    {
        std::lock_guard lk(mu_);
        if (!published_ || published_->revision != revision_ || !published_->assembly) return false;
        r = published_;
    }
    const regen::AssemblyState& st = *r->assembly;
    const auto cat = libraryCatalog();
    doc::Document nd = doc();
    bool changed = false;
    doc::Element& A = nd.active();
    for (auto& in : A.instances()) {
        if (!in.followCuts() || !doc::isLibraryRef(in.refFile())) continue;
        const doc::LibraryPart* lp = nd.libraryPart(doc::libraryRefId(in.refFile()));
        const library::CatalogItem* item = lp ? cat->find(lp->package) : nullptr;
        if (!item || !lp->document) continue;
        const auto& atts = item->package.description.attachments;
        const auto at = std::find_if(atts.begin(), atts.end(), [](const library::Attachment& x) { return !x.diameter.empty(); });
        if (at == atts.end()) continue;
        const std::string own = in.id() + "/" + at->ref;
        std::string place;
        for (const auto& m : A.mates())
            if (m.refs().size() == 2 && (m.refs()[0] == own || m.refs()[1] == own)) place = m.refs()[0] == own ? m.refs()[1] : m.refs()[0];
        if (place.empty()) continue;
        const regen::AssemblyRef ar = regen::parseAssemblyRef(st, place);
        const regen::InstanceEntry* e = ar.kind == regen::AssemblyRef::Kind::Part ? ar.entry : nullptr;
        if (!e || !e->state) continue;
        const auto idx = regen::mateFace(k_, *e->state, ar.leaf);
        if (!idx) continue;
        const auto& fe = e->state->names.faces.at(size_t(*idx));
        const auto si = kernel::geometry(k_).faceSurface(e->state->bodies.at(size_t(fe.body)).shape, fe.face);
        if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
        const double d = 2 * si.radius;
        doc::Instance::VariantRow* vr = nullptr;
        for (auto& x : in.variantRows())
            if (x.table == lp->sizesTable) vr = &x;
        if (!vr) continue;
        std::string row = library::sizeForDiameter(item->package, *at, vr->row, d).value_or(vr->row);
        const doc::VariantTable* vt = lp->document->variantTable(lp->sizesTable);
        if (!vt || !vt->row(row)) row = vr->row;
        const doc::Variable* var = nullptr;
        for (const auto& v : lp->document->variables())
            if (v.name == at->diameter) var = &v;
        if (!var) continue;
        const std::string text = fixedTrimmed(d, 6) + " mm";
        auto ov = std::find_if(in.overrides().begin(), in.overrides().end(), [&](const doc::Instance::Override& o) { return o.variable == var->id; });
        if (row == vr->row && ov != in.overrides().end() && ov->expr == text) continue;
        vr->row = row;
        if (ov != in.overrides().end()) ov->expr = text;
        else in.overrides().push_back({var->id, text});
        changed = true;
    }
    if (!changed) return false;
    undo_->replaceCurrentService(std::move(nd));
    documentChanged(ChangeReason::Service);
    return true;
}

bool SessionState::syncLibraryCuts(doc::Document& pd, const doc::Element& A, const regen::AssemblyState& st, const std::string& partFile,
                              const std::string& ownerFile, const std::function<bool(const Json&)>& ownedHere) const {
    struct Want {
        std::string key;
        Json def;
        std::string name;
    };
    std::map<std::string, std::vector<Want>> desired;
    std::set<std::string> keep;
    std::set<std::string> suppress;
    const auto cat = libraryCatalog();
    const doc::Document& ad = doc();
    for (const auto& in : A.instances()) {
        if (!in.followCuts() || !doc::isLibraryRef(in.refFile())) continue;
        if (in.suppressed()) {
            suppress.insert(in.id());
            continue;
        }
        const doc::LibraryPart* lp = ad.libraryPart(doc::libraryRefId(in.refFile()));
        const library::CatalogItem* item = lp ? cat->find(lp->package) : nullptr;
        std::string size;
        if (lp)
            for (const auto& r : in.variantRows())
                if (r.table == lp->sizesTable) size = r.row;
        const regen::InstanceEntry* ie = st.find(in.id());
        if (!item || item->package.fingerprint != lp->fingerprint || size.empty() || !ie) {
            keep.insert(in.id());
            continue;
        }
        std::map<std::string, std::string> formulas;
        for (const auto& o : in.overrides()) formulas[o.variable] = o.expr;
        bool failed = false;
        std::vector<std::pair<std::string, Want>> mine;
        for (const auto& c : item->package.description.cuts) {
            const auto at = std::find_if(item->package.description.attachments.begin(), item->package.description.attachments.end(),
                                         [&](const library::Attachment& x) { return x.name == c.attachment; });
            if (at == item->package.description.attachments.end()) continue;
            const std::string own = in.id() + "/" + at->ref;
            std::string place;
            if (at->cutOnly()) {
                if (const auto it = in.cutPlaces().find(at->name); it != in.cutPlaces().end()) place = it->second;
            } else {
                for (const auto& m : A.mates())
                    if (m.refs().size() == 2 && (m.refs()[0] == own || m.refs()[1] == own)) place = m.refs()[0] == own ? m.refs()[1] : m.refs()[0];
            }
            if (place.empty()) continue;
            const regen::InstanceEntry* e = st.find(naming::splitPath(place).path);
            if (!e || !e->state || !e->connection.empty() || !e->pattern.empty() || !e->frame.empty() || doc::isLibraryRef(e->file)) continue;
            if (e->file != partFile) continue;
            const int ei = pd.elementIndex(e->element);
            if (ei < 0 || pd.elements()[size_t(ei)].isAssembly()) continue;
            regen::Motion3 Mt = ie->world;
            if (c.atPlace) {
                const auto pr = regen::worldMatePrimitive(k_, st, place);
                const auto moved = pr && pr->kind == regen::MatePrimitive::Kind::Plane ? atPlaceMotion(Mt, pr->p, pr->w) : std::nullopt;
                if (!moved) {
                    failed = true;
                    break;
                }
                Mt = *moved;
            }
            auto defs = libraryCutDefs(item->package, c, size, regen::inverse(e->world) * Mt, formulas);
            if (!defs) {
                failed = true;
                break;
            }
            for (Json& def : *defs) {
                Json full = Json::object();
                full["owner"] = Json{{"assembly", A.id()}, {"connection", in.id()}};
                if (!ownerFile.empty()) full["owner"]["file"] = ownerFile;
                full["owner"]["name"] = in.name();
                full["owner"]["library"] = true;
                full["owner"]["follow"] = true;
                full["source"] = e->path;
                full["output"] = c.name;
                full["title"] = c.title;
                for (auto& [k, v] : def.items()) full[k] = v;
                mine.push_back({e->element, Want{in.id() + "\t" + c.name + "\t" + e->path, std::move(full), libraryText(c.title) + " (" + in.name() + ")"}});
            }
        }
        if (failed) {
            keep.insert(in.id());
            continue;
        }
        for (auto& [el, w] : mine) desired[el].push_back(std::move(w));
    }
    bool changed = false;
    for (auto& el : pd.elements()) {
        if (el.isAssembly()) continue;
        auto& want = desired[el.id()];
        std::vector<bool> used(want.size(), false);
        std::map<std::string, int> seen;
        std::vector<doc::FeaturePtr> kept;
        for (const auto& f : el.features()) {
            const Json* o = f->type() == doc::FeatureType::ConnectionCut && f->pattern() ? &f->pattern()->def()["owner"] : nullptr;
            const bool mine = o && o->contains("library") && o->contains("follow") && !o->contains("detached") &&
                              o->value("assembly", std::string()) == A.id() && ownedHere(*o) && !keep.count(o->value("connection", std::string()));
            if (!mine) {
                kept.push_back(f);
                continue;
            }
            if (suppress.count((*o)["connection"].get<std::string>())) {
                if (f->suppressed()) {
                    kept.push_back(f);
                } else {
                    auto nf = std::make_shared<doc::Feature>(*f);
                    nf->suppressed() = true;
                    kept.push_back(nf);
                    changed = true;
                }
                continue;
            }
            const Json& d = f->pattern()->def();
            const std::string key = (*o)["connection"].get<std::string>() + "\t" + d.value("output", std::string()) + "\t" + d.value("source", std::string());
            int ord = seen[key]++;
            size_t hit = want.size();
            for (size_t k = 0; k < want.size(); ++k)
                if (!used[k] && want[k].key == key && ord-- == 0) {
                    hit = k;
                    break;
                }
            if (hit == want.size()) {
                if (el.rollback().kind == doc::Rollback::Kind::After && el.rollback().feature == f->id())
                    el.rollback() = kept.empty() ? doc::Rollback{doc::Rollback::Kind::Start, {}} : doc::Rollback{doc::Rollback::Kind::After, kept.back()->id()};
                changed = true;
                continue;
            }
            used[hit] = true;
            if (!f->suppressed() && jsonNear(d, want[hit].def, solutions::SOL_SYNC_TOL)) {
                kept.push_back(f);
                continue;
            }
            auto nf = std::make_shared<doc::Feature>(*f);
            nf->data() = doc::PatternData{want[hit].def};
            nf->suppressed() = false;
            kept.push_back(nf);
            changed = true;
        }
        std::vector<doc::FeaturePtr> news;
        for (size_t k = 0; k < want.size(); ++k) {
            if (used[k]) continue;
            auto nf = std::make_shared<doc::Feature>();
            nf->id() = doc::allocate(pd, doc::IdKind::Feature);
            nf->type() = doc::FeatureType::ConnectionCut;
            nf->name() = want[k].name;
            nf->data() = doc::PatternData{want[k].def};
            news.push_back(nf);
            changed = true;
        }
        el.features() = std::move(kept);
        for (auto& nf : news) insertAtRollback(el, nf);
    }
    return changed;
}

regen::AssemblyPtr SessionState::assembly() const {
    std::lock_guard lk(mu_);
    if (!published_ || !doc().active().isAssembly()) return nullptr;
    return published_->assembly;
}

std::optional<kernel::Shape> SessionState::assemblyCutAway(const regen::AssemblyState& a, const std::vector<Json>& defs,
                                                      const std::string& top) const {
    const std::vector<doc::Section> active = sectionsOfDefs(defs, top);
    if (active.empty()) return std::nullopt;
    const SectionFrame fr = assemblySectionFrame(k_, a);
    std::vector<kernel::Shape> tools;
    for (const auto& s : active)
        if (auto t = assemblySectionTool(k_, a, doc(), s, fr, assemblyVirtual().get())) tools.push_back(*t);
    return regen::commonCutAway(k_, tools);
}

}
