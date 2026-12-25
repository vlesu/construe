// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_cam/cam.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "base_util/files.h"
#include "cam/check.h"
#include "cam/document.h"
#include "cam/library.h"
#include "cam/machining.h"
#include "cam/planning.h"
#include "cam/post.h"
#include "cam/simulate.h"
#include "cutsim/stock.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "regen/names.h"
#include "regen/part_model.h"
#include "toolpath/moves.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>

namespace construe::api_cam {

namespace {

constexpr double CAM_PATH_CHORD = 0.05;
constexpr const char* PATH_JOBS = "cam.paths";

ThemeHost H(Session* s) { return ThemeHost(*s); }

const doc::Element* elementOf(const doc::Document& d, const std::string& id) {
    const int i = d.elementIndex(id);
    return i < 0 ? nullptr : &d.elements()[size_t(i)];
}
bool partLike(const doc::Element& e) { return e.kind() == "part" || e.isBody(); }

Result<size_t> machiningIndex(const doc::Document& d, const std::string& id) {
    for (size_t i = 0; i < d.elements().size(); ++i)
        if (d.elements()[i].id() == id && d.elements()[i].isMachining()) return i;
    return notFound(id);
}

struct Library : ThemeData {
    std::string dir;
    cam::UserLibrary lib;
};
Library& library(ThemeHost& h) {
    return static_cast<Library&>(h.themeData("cam.library", [] { return std::make_unique<Library>(); }));
}
const Library* libraryOf(const ThemeHost& h) { return static_cast<const Library*>(h.themeData("cam.library")); }

std::vector<cam::Tool> allTools(const ThemeHost& h) {
    std::vector<cam::Tool> t = cam::builtinTools();
    if (const Library* l = libraryOf(h)) t.insert(t.end(), l->lib.tools.begin(), l->lib.tools.end());
    return t;
}

struct PartCtx {
    kernel::Shape body;
    int bodyIndex = 0;
    std::shared_ptr<const regen::PartState> state;
    std::optional<kernel::Shape> stockBody;
    std::vector<cam::ThreadFeature> threads;
};

Result<std::shared_ptr<const regen::PartState>> stateOfElement(ThemeHost& h, const std::string& element) {
    auto d = h.exportDocument(element);
    if (!d) return d.error();
    const doc::Element& el = d->active();
    if (!partLike(el)) return notPart(element);
    auto r = h.elementResult(*d);
    if (!r) return r.error();
    if (!*r || !(*r)->final) return Error("API_STATE_UNAVAILABLE").with("id", element);
    return (*r)->final;
}

int bodyIndexOf(const regen::PartState& st, const std::string& body) {
    for (size_t i = 0; i < st.bodies.size(); ++i)
        if (st.bodies[i].id == body) return int(i);
    return 0;
}

std::optional<std::vector<int>> resolveFaces(const naming::NameTable& t, int body, const std::string& name) {
    if (name.rfind("face:", 0) == 0) return std::vector<int>{std::atoi(name.c_str() + 5)};
    const auto r = naming::resolve(name, naming::EntityKind::Face, t);
    if (r.status != naming::ResolveStatus::Exact && r.status != naming::ResolveStatus::Remapped) return std::nullopt;
    std::vector<int> out;
    for (const auto& e : r.entities)
        if (e.kind == naming::EntityKind::Face && size_t(e.index) < t.faces.size() && t.faces[size_t(e.index)].body == body)
            out.push_back(t.faces[size_t(e.index)].face);
    if (out.empty()) return std::nullopt;
    return out;
}

std::string faceName(const naming::NameTable& t, int body, int face) {
    for (const auto& f : t.faces)
        if (f.body == body && f.face == face) return f.full;
    return "face:" + std::to_string(face);
}

Result<PartCtx> partOf(ThemeHost& h, const doc::Document& d, const cam::Machining& m) {
    PartCtx p;
    auto st = stateOfElement(h, m.part);
    if (!st) return st.error();
    p.state = *st;
    p.bodyIndex = bodyIndexOf(**st, m.body);
    if ((*st)->bodies.empty()) return Error("API_STATE_UNAVAILABLE").with("id", m.part);
    p.body = (*st)->bodies[size_t(p.bodyIndex)].shape;
    if (m.stock.kind == "body") {
        auto sb = stateOfElement(h, m.stock.element.empty() ? m.part : m.stock.element);
        if (!sb) return sb.error();
        if ((*sb)->bodies.empty()) return Error("CAM_STOCK").with("detail", std::string("no stock body"));
        p.stockBody = (*sb)->bodies[size_t(bodyIndexOf(**sb, m.stock.body))].shape;
    }
    if (m.machine.lathe()) {
        const doc::Element* pe = elementOf(d, m.part);
        if (pe) {
            const kernel::Kernel& k = h.kernel();
            for (const auto& tr : cam::threadRefs(*pe)) {
                const auto faces = resolveFaces(p.state->names, p.bodyIndex, tr.face);
                if (!faces) continue;
                double z0 = 1e300, z1 = -1e300;
                for (int e : kernel::topology(k).faceEdges(p.body, faces->front())) {
                    const auto [a, b] = kernel::topology(k).edgeVertices(p.body, e);
                    for (int v : {a, b})
                        if (v >= 0) {
                            const double z = kernel::measure(k).vertexPoint(p.body, v).z();
                            z0 = std::min(z0, z), z1 = std::max(z1, z);
                        }
                }
                if (z0 > z1) continue;
                const Point3 c = kernel::measure(k).faceCentroid(p.body, faces->front());
                const Point3 q = kernel::geometry(k).closestPointOnFace(p.body, faces->front(), c);
                const Vec3 n = kernel::geometry(k).faceNormalAt(p.body, faces->front(), q);
                cam::ThreadFeature f;
                f.designation = tr.designation;
                f.z0 = z0, f.z1 = z1, f.left = tr.left;
                f.internal = n.x() * q.x() + n.y() * q.y() < 0;
                p.threads.push_back(f);
            }
        }
    }
    return p;
}

void resolveZeros(const kernel::Kernel& k, const PartCtx& p, cam::Machining& m) {
    for (auto& s : m.setups) {
        if (s.zeroRef.empty()) continue;
        if (s.zero == "faceCenter") {
            if (const auto f = resolveFaces(p.state->names, p.bodyIndex, s.zeroRef)) s.zeroPoint = kernel::measure(k).faceCentroid(p.body, f->front());
        } else if (s.zero == "partVertex") {
            const auto r = naming::resolve(s.zeroRef, naming::EntityKind::Vertex, p.state->names);
            for (const auto& e : r.entities)
                if (e.kind == naming::EntityKind::Vertex && size_t(e.index) < p.state->names.vertices.size())
                    s.zeroPoint = kernel::measure(k).vertexPoint(p.body, p.state->names.vertices[size_t(e.index)].vertex);
        }
    }
}

Result<cam::Machining> machiningIn(const doc::Document& d, const std::string& id) {
    if (auto i = machiningIndex(d, id); !i) return i.error();
    return cam::machiningOf(d, id);
}

struct PathInput {
    cam::Machining m;
    PartCtx part;
    cam::StockShape stock;
};

Result<PathInput> pathInput(ThemeHost& h, const std::string& id) {
    const auto d = h.document();
    auto m = machiningIn(*d, id);
    if (!m) return m.error();
    auto p = partOf(h, *d, *m);
    if (!p) return p.error();
    resolveZeros(h.kernel(), *p, *m);
    auto st = cam::stockShape(h.kernel(), m->stock, p->body, p->stockBody ? &*p->stockBody : nullptr);
    if (!st) return st.error();
    return PathInput{std::move(*m), std::move(*p), std::move(*st)};
}

Result<std::vector<std::vector<cam::OperationPath>>> setupPathsAll(const kernel::Kernel& k, const PathInput& in, const Cancel* cancel) {
    std::vector<std::vector<cam::OperationPath>> out;
    const naming::NameTable& names = in.part.state->names;
    const int body = in.part.bodyIndex;
    auto refFaces = [&](const std::string& r) { return resolveFaces(names, body, r); };
    for (size_t s = 0; s < in.m.setups.size(); ++s) {
        auto ps = cam::setupPaths(k, in.m, s, in.part.body, in.stock, cam::builtinCuttingTable(), refFaces, cancel);
        if (!ps) return ps.error();
        out.push_back(std::move(*ps));
    }
    return out;
}

Result<CamPaths> computePaths(const kernel::Kernel& k, const PathInput& in, const Cancel* cancel) {
    auto all = setupPathsAll(k, in, cancel);
    if (!all) return all.error();
    CamPaths out;
    out.ready = true;
    const BBox3 pb = kernel::measure(k).bbox(in.part.body);
    for (size_t s = 0; s < all->size(); ++s) {
        const cam::SetupFrame f = cam::setupFrame(in.m.setups[s], in.stock.box, pb);
        auto toPart = [&](const Point3& q) { return Point3(f.rotation.transpose() * (q + f.zero)); };
        for (const auto& op : (*all)[s]) {
            CamPath p;
            p.setup = in.m.setups[s].id;
            p.operation = op.operation;
            for (const auto& o : in.m.setups[s].operations)
                if (o.id == op.operation) p.name = o.name;
            p.length = op.stats.cutLength + op.stats.rapidLength;
            p.time = op.stats.time;
            p.warnings = op.warnings;
            p.error = op.error;
            const Point3 start(0, 0, f.stock.max().z() + 10);
            bool first = true;
            for (const auto& sg : toolpath::expand(op.path, start, CAM_PATH_CHORD)) {
                if (first) {
                    p.points.push_back(toPart(sg.a));
                    p.rapid.push_back(true);
                    first = false;
                }
                p.points.push_back(toPart(sg.b));
                p.rapid.push_back(sg.rapid);
            }
            out.operations.push_back(std::move(p));
        }
    }
    return out;
}

struct PathJobs : ThemeData {
    struct Out {
        std::mutex mu;
        std::optional<Result<CamPaths>> value;
    };
    std::string key;
    std::shared_ptr<Cancel> cancel;
    std::shared_ptr<Out> out;
    std::map<std::string, CamPaths> shown;
    void cancelAll() {
        if (cancel) cancel->requested = true;
        cancel.reset();
        out.reset();
        key.clear();
    }
    ~PathJobs() override { cancelAll(); }
    void sessionClosing() override { cancelAll(); }
};
PathJobs& pathJobs(ThemeHost& h) { return static_cast<PathJobs&>(h.themeData(PATH_JOBS, [] { return std::make_unique<PathJobs>(); })); }

Status commitRecord(ThemeHost& h, const doc::Document& d, size_t index, const Json& record, const std::string& label) {
    Json je = doc::elementToJsonValue(d.elements()[index]);
    Json keep = Json::object();
    for (const char* k : {"id", "kind", "name", "group"})
        if (je.contains(k)) keep[k] = je[k];
    for (auto it = record.begin(); it != record.end(); ++it)
        if (it.key() != "id" && it.key() != "kind" && it.key() != "name" && it.key() != "group") keep[it.key()] = it.value();
    auto nd = doc::replaceElementJson(d, index, keep);
    if (!nd) return nd.error();
    CommitOptions o;
    o.subject = d.elements()[index].id();
    return h.commit(std::move(*nd), label, o);
}

}

Cam::Cam(Session& s) : s_(&s) {}

Cam of(Session& s) { return Cam(s); }

Result<std::string> Cam::addMachining(const std::string& part, const std::string& machine) {
    ThemeHost h = H(s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    doc::Document nd = *h.document();
    const doc::Element* pe = elementOf(nd, part);
    if (!pe) return notFound(part);
    if (!partLike(*pe)) return notPart(part);
    const cam::Machine* mc = nullptr;
    for (const auto& x : cam::builtinMachines())
        if (machine.empty() ? x.kind == "mill3" && !mc : x.id == machine) mc = &x;
    if (const Library* l = libraryOf(h); !mc && l)
        for (const auto& x : l->lib.machines)
            if (x.id == machine) mc = &x;
    if (!mc) return notFound(machine);
    Json rec = cam::newMachiningRecord(part, *mc);
    doc::Element e;
    e.id() = doc::allocate(nd, doc::IdKind::Element);
    e.kind() = "machining";
    e.name() = doc::defaultElementName(nd, e.kind());
    e.machining() = rec;
    const std::string id = e.id();
    nd.elements().push_back(std::move(e));
    nd.activeElement() = id;
    if (auto s = doc::validate(nd); !s) return s.error();
    CommitOptions o;
    o.subject = id;
    if (auto s = h.commit(std::move(nd), "undo.addMachining", o); !s) return s.error();
    return id;
}

Result<Json> Cam::machining(const std::string& id) const {
    const auto d = H(s_).document();
    auto i = machiningIndex(*d, id);
    if (!i) return i.error();
    return d->elements()[*i].machining().value_or(Json::object());
}

Status Cam::setMachining(const std::string& id, const Json& record) {
    ThemeHost h = H(s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    const auto d = h.document();
    auto i = machiningIndex(*d, id);
    if (!i) return i.error();
    if (!record.is_object()) return invalidDefinition("record must be an object");
    if (d->elements()[*i].machining() && *d->elements()[*i].machining() == record) return okStatus();
    return commitRecord(h, *d, *i, record, "undo.editMachining");
}

Status Cam::setMachine(const std::string& id, const std::string& machine) {
    ThemeHost h = H(s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    const auto d = h.document();
    auto i = machiningIndex(*d, id);
    if (!i) return i.error();
    const cam::Machine* mc = nullptr;
    for (const auto& x : cam::builtinMachines())
        if (x.id == machine) mc = &x;
    if (const Library* l = libraryOf(h); !mc && l)
        for (const auto& x : l->lib.machines)
            if (x.id == machine) mc = &x;
    if (!mc) return notFound(machine);
    Json rec = d->elements()[*i].machining().value_or(Json::object());
    rec["machine"] = cam::machineToJson(*mc);
    rec["post"] = Json{{"id", mc->post.empty() ? std::string("fanuc") : mc->post}};
    if (d->elements()[*i].machining() && *d->elements()[*i].machining() == rec) return okStatus();
    return commitRecord(h, *d, *i, rec, "undo.editMachining");
}

Result<std::string> Cam::addTool(const std::string& id, const std::string& tool) {
    ThemeHost h = H(s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    const auto d = h.document();
    auto i = machiningIndex(*d, id);
    if (!i) return i.error();
    const auto tools = allTools(h);
    const auto it = std::find_if(tools.begin(), tools.end(), [&](const cam::Tool& t) { return t.id == tool; });
    if (it == tools.end()) return notFound(tool);
    Json rec = d->elements()[*i].machining().value_or(Json::object());
    Json list = rec.value("tools", Json::array());
    std::set<std::string> ids;
    int number = 0;
    for (const auto& t : list) {
        ids.insert(t.value("id", std::string()));
        number = std::max(number, t.value("number", 0));
    }
    cam::Tool c = *it;
    for (int n = 2; ids.count(c.id); ++n) c.id = it->id + "-" + std::to_string(n);
    c.number = number + 1;
    list.push_back(cam::toolToJson(c));
    rec["tools"] = list;
    if (auto s = commitRecord(h, *d, *i, rec, "undo.editMachining"); !s) return s.error();
    return c.id;
}

Result<CamCheck> Cam::check(const std::string& id, const std::vector<std::string>& directions) {
    ThemeHost h = H(s_);
    const auto d = h.document();
    auto m = machiningIn(*d, id);
    if (!m) return m.error();
    auto p = partOf(h, *d, *m);
    if (!p) return p.error();
    const kernel::Kernel& k = h.kernel();
    const std::vector<cam::Tool> tools = m->tools.empty() ? allTools(h) : m->tools;
    Result<cam::CheckResult> r = cam::CheckResult{};
    if (m->machine.lathe()) {
        r = cam::checkTurning(k, p->body, Point3::Zero(), Vec3::UnitZ(), tools, cam::Thresholds{});
    } else {
        std::vector<std::string> dirs = directions;
        if (dirs.empty())
            for (const auto& s : m->setups)
                if (std::find(dirs.begin(), dirs.end(), s.axis) == dirs.end() && !s.operations.empty()) dirs.push_back(s.axis);
        r = cam::checkMilling(k, p->body, dirs, tools, cam::Thresholds{});
    }
    if (!r) return r.error();
    CamCheck out;
    out.directions = r->directions;
    const naming::NameTable& t = p->state->names;
    for (const auto& x : r->remarks) {
        CamRemark c{x.code, x.severity, x.values, {}};
        for (int f : x.faces) c.faces.push_back(faceName(t, p->bodyIndex, f));
        out.remarks.push_back(std::move(c));
    }
    for (size_t f = 0; f < r->faces.size(); ++f) {
        if (r->faces[f] == cam::FaceState::Warning) out.warningFaces.push_back(faceName(t, p->bodyIndex, int(f)));
        if (r->faces[f] == cam::FaceState::Bad) out.badFaces.push_back(faceName(t, p->bodyIndex, int(f)));
    }
    return out;
}

Status Cam::suggest(const std::string& id) {
    ThemeHost h = H(s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    const auto d = h.document();
    auto i = machiningIndex(*d, id);
    if (!i) return i.error();
    auto m = cam::machiningOf(*d, id);
    if (!m) return m.error();
    auto p = partOf(h, *d, *m);
    if (!p) return p.error();
    const kernel::Kernel& k = h.kernel();
    const auto library = allTools(h);
    std::vector<std::string> dirs;
    if (!m->machine.lathe()) {
        double rMin = 0;
        for (const auto& t : library)
            if (t.kind == "flatEndMill") rMin = rMin == 0 ? t.diameter() / 2 : std::min(rMin, t.diameter() / 2);
        dirs = cam::chooseDirections(k, p->body, rMin, cam::Thresholds{});
    }
    auto feats = cam::partFeatures(k, p->body, m->machine.lathe(), dirs, p->threads);
    if (!feats) return feats.error();
    cam::Machining base = *m;
    base.tools.clear();
    cam::Machining sm = cam::suggestOperations(base, *feats, dirs, library);
    for (auto& s : sm.setups)
        for (auto& o : s.operations)
            for (auto& r : o.refs)
                if (r.rfind("face:", 0) == 0) r = faceName(p->state->names, p->bodyIndex, std::atoi(r.c_str() + 5));
    Json rec = d->elements()[*i].machining().value_or(Json::object());
    const Json full = cam::machiningToJson(sm);
    rec["setups"] = full.value("setups", Json::array());
    rec["tools"] = full.value("tools", Json::array());
    return commitRecord(h, *d, *i, rec, "undo.suggestMachining");
}

Result<CamPaths> Cam::paths(const std::string& id) {
    ThemeHost h = H(s_);
    auto in = pathInput(h, id);
    if (!in) return in.error();
    return computePaths(h.kernel(), *in, nullptr);
}

Result<CamPaths> Cam::requestPaths(const std::string& id) {
    ThemeHost h = H(s_);
    PathJobs& jobs = pathJobs(h);
    const std::string key = id + "|" + std::to_string(h.revision());
    auto waiting = [&]() -> CamPaths {
        CamPaths w;
        if (auto it = jobs.shown.find(id); it != jobs.shown.end()) w = it->second;
        w.ready = false;
        return w;
    };
    if (jobs.out && jobs.key == key) {
        std::optional<Result<CamPaths>> done;
        {
            std::lock_guard lk(jobs.out->mu);
            done = jobs.out->value;
        }
        if (!done) return waiting();
        jobs.out.reset();
        jobs.cancel.reset();
        if (!*done) return done->error();
        jobs.shown[id] = **done;
        return **done;
    }
    if (auto it = jobs.shown.find(id); it != jobs.shown.end() && jobs.key == key && !jobs.out) return it->second;
    jobs.cancelAll();
    auto in = pathInput(h, id);
    if (!in) return in.error();
    jobs.key = key;
    jobs.out = std::make_shared<PathJobs::Out>();
    const kernel::Kernel* k = &h.kernel();
    jobs.cancel = h.runInBackground([k, input = std::move(*in), out = jobs.out](const Cancel* cancel) {
        auto r = computePaths(*k, input, cancel);
        std::lock_guard lk(out->mu);
        out->value = std::move(r);
    });
    return waiting();
}

void Cam::cancelPaths() {
    ThemeHost h = H(s_);
    if (auto* d = h.themeData(PATH_JOBS)) static_cast<PathJobs*>(d)->cancelAll();
}

Result<CamSimulation> Cam::simulate(const std::string& id, int limit, double step, double tolerance) {
    if (step <= 0) return badArg("step");
    ThemeHost h = H(s_);
    auto in = pathInput(h, id);
    if (!in) return in.error();
    const kernel::Kernel& k = h.kernel();
    auto all = setupPathsAll(k, *in, nullptr);
    if (!all) return all.error();
    cam::SimulationParams sp;
    sp.step = step;
    sp.tolerance = tolerance;
    if (limit > 0) sp.limit = size_t(limit);
    auto r = cam::simulateMachining(k, in->m, in->part.body, in->stock, *all, sp);
    if (!r) return r.error();
    CamSimulation out;
    out.segments = int(r->segments);
    out.total = int(r->total);
    if (r->setup < in->m.setups.size()) out.setup = in->m.setups[r->setup].id;
    out.operation = r->operation;
    out.tool = r->tool;
    for (const auto& c : r->collisions)
        out.collisions.push_back({c.setup < in->m.setups.size() ? in->m.setups[c.setup].id : std::string(), c.operation,
                                  c.at.kind, c.at.at});
    out.maxUndercut = r->comparison.maxUndercut;
    out.maxGouge = r->comparison.maxGouge;
    out.undercutAt = r->comparison.undercutAt;
    out.gougeAt = r->comparison.gougeAt;
    out.vertices = r->surface.vertices;
    out.colors = r->surface.colors;
    out.triangles = r->surface.triangles;
    out.volume = r->volume;
    out.partVolume = r->partVolume;
    return out;
}

Result<std::string> Cam::program(const std::string& id, int setup, const std::string& post, const Json& params) {
    ThemeHost h = H(s_);
    auto in = pathInput(h, id);
    if (!in) return in.error();
    if (setup < 0 || size_t(setup) >= in->m.setups.size()) return badArg("setup");
    const std::string pid = post.empty() ? in->m.post : post;
    const cam::Post* p = cam::findPost(pid);
    if (!p) return Error("CAM_POST").with("name", pid);
    const kernel::Kernel& k = h.kernel();
    const naming::NameTable& names = in->part.state->names;
    auto refFaces = [&](const std::string& r) { return resolveFaces(names, in->part.bodyIndex, r); };
    auto ps = cam::setupPaths(k, in->m, size_t(setup), in->part.body, in->stock, cam::builtinCuttingTable(), refFaces);
    if (!ps) return ps.error();
    const auto d = h.document();
    cam::ProgramInput pi;
    const doc::Element* el = elementOf(*d, id);
    pi.name = el ? el->name() : id;
    pi.number = setup + 1;
    pi.machining = &in->m;
    pi.setup = size_t(setup);
    pi.paths = std::move(*ps);
    pi.frame = cam::setupFrame(in->m.setups[size_t(setup)], in->stock.box, kernel::measure(k).bbox(in->part.body));
    return cam::postProgram(pi, *p, params.is_object() ? params : in->m.postParams);
}

Result<std::vector<std::string>> Cam::exportPrograms(const std::string& id, const std::string& dir, const std::string& post) {
    ThemeHost h = H(s_);
    auto folder = h.outputPath(dir);
    if (!folder) return folder.error();
    auto rec = machining(id);
    if (!rec) return rec.error();
    const auto d = h.document();
    const doc::Element* el = elementOf(*d, id);
    const size_t n = rec->value("setups", Json::array()).size();
    std::vector<std::string> out;
    for (size_t s = 0; s < n; ++s) {
        auto text = program(id, int(s), post);
        if (!text) return text.error();
        const std::string path = u8str(u8path(*folder) / u8path((el ? el->name() : id) + " " + std::to_string(s + 1) + ".nc"));
        std::ofstream f(u8path(path), std::ios::binary);
        f << *text;
        if (!f) return Error("IO_WRITE").with("path", path);
        out.push_back(path);
    }
    return out;
}

Status Cam::exportSetupSheet(const std::string& id, const std::string& path, const std::string& language, const std::string& png) {
    ThemeHost h = H(s_);
    auto file = h.outputPath(path);
    if (!file) return file.error();
    auto in = pathInput(h, id);
    if (!in) return in.error();
    const kernel::Kernel& k = h.kernel();
    auto all = setupPathsAll(k, *in, nullptr);
    if (!all) return all.error();
    const auto d = h.document();
    const doc::Element* el = elementOf(*d, id);
    std::vector<cam::ProgramInput> inputs;
    for (size_t s = 0; s < all->size(); ++s) {
        cam::ProgramInput pi;
        pi.name = el ? el->name() : id;
        pi.number = int(s) + 1;
        pi.machining = &in->m;
        pi.setup = s;
        pi.paths = (*all)[s];
        pi.frame = cam::setupFrame(in->m.setups[s], in->stock.box, kernel::measure(k).bbox(in->part.body));
        inputs.push_back(std::move(pi));
    }
    std::ofstream f(u8path(*file), std::ios::binary);
    f << cam::setupSheet(inputs, png, language);
    if (!f) return Error("IO_WRITE").with("path", *file);
    return okStatus();
}

Result<exchange::BodyMesh> Cam::partMesh(const std::string& id, double chordTol) {
    ThemeHost h = H(s_);
    const auto d = h.document();
    auto m = machiningIn(*d, id);
    if (!m) return m.error();
    auto st = stateOfElement(h, m->part);
    if (!st) return st.error();
    if ((*st)->bodies.empty()) return Error("API_STATE_UNAVAILABLE").with("id", m->part);
    return h.bodyMesh(**st, bodyIndexOf(**st, m->body), kernel::TessParams(chordTol, 0.3));
}

std::vector<CamLibraryItem> Cam::machines() const {
    std::vector<CamLibraryItem> out;
    for (const auto& m : cam::builtinMachines()) out.push_back({m.id, m.name, m.kind, false});
    if (const Library* l = libraryOf(H(s_)))
        for (const auto& m : l->lib.machines) out.push_back({m.id, m.name, m.kind, true});
    return out;
}

std::vector<CamLibraryItem> Cam::tools() const {
    std::vector<CamLibraryItem> out;
    for (const auto& t : cam::builtinTools()) out.push_back({t.id, t.name, t.kind, false});
    if (const Library* l = libraryOf(H(s_)))
        for (const auto& t : l->lib.tools) out.push_back({t.id, t.name, t.kind, true});
    return out;
}

std::vector<CamLibraryItem> Cam::posts() const {
    std::vector<CamLibraryItem> out;
    for (const auto& p : cam::builtinPosts()) out.push_back({p.id, p.name, "post", false});
    return out;
}

Status Cam::setUserLibrary(const std::string& dir) {
    ThemeHost h = H(s_);
    Library& l = library(h);
    if (dir.empty()) {
        l.dir.clear();
        l.lib = {};
        return okStatus();
    }
    auto r = cam::readUserLibrary(dir);
    if (!r) return r.error();
    l.dir = dir;
    l.lib = std::move(*r);
    return okStatus();
}

Status Cam::saveToUserLibrary(const Json& item) {
    ThemeHost h = H(s_);
    Library& l = library(h);
    if (l.dir.empty()) return badArg("library");
    const std::string kind = item.is_object() ? item.value("kind", std::string()) : std::string();
    if (kind == "mill3" || kind == "mill3+2" || kind == "lathe") {
        auto m = cam::machineFromJson(item);
        if (!m) return m.error();
        std::erase_if(l.lib.machines, [&](const cam::Machine& x) { return x.id == m->id; });
        l.lib.machines.push_back(*m);
    } else {
        auto t = cam::toolFromJson(item);
        if (!t) return t.error();
        std::erase_if(l.lib.tools, [&](const cam::Tool& x) { return x.id == t->id; });
        l.lib.tools.push_back(*t);
    }
    return cam::writeUserLibrary(l.dir, l.lib);
}

}
