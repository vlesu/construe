// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_net/agent.h"

#include "api_net/session_ops.h"

#include "api/core.h"
#include "api/theme_host.h"
#include "api_catalog/client.h"
#include "doc/model.h"
#include "io_mesh/body_mesh.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/tessellation.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/part_queries.h"
#include "regen/results.h"
#include "base_geom/math.h"
#include "base_util/files.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <cstdint>
#include <limits>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>
#include <set>
#include <functional>
#include <sstream>

namespace construe::api::net::agent {

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

Error invalid(const std::string& detail, const std::string& path = "") {
    Error e("API_INVALID_PARAMS");
    e.with("detail", detail);
    if (!path.empty()) e.path = path;
    return e;
}

Json vec3(const Eigen::Vector3d& v) { return Json::array({v.x(), v.y(), v.z()}); }

Json bboxJson(const BBox3& b) {
    if (b.isEmpty()) return nullptr;
    return Json::array({vec3(b.min()), vec3(b.max())});
}

Json documentJson(Session& s) {
    try {
        return Json::parse(api::core(s).documentText());
    } catch (...) {
        return Json::object();
    }
}

bool isRefKey(const std::string& k) { return k == "face" || k == "edge" || k == "vertex" || k == "faces" || k == "edges"; }

void collectRefs(const Json& j, std::vector<std::string>& out) {
    if (j.is_object()) {
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (isRefKey(it.key())) {
                if (it.value().is_string()) out.push_back(it.value().get<std::string>());
                else if (it.value().is_array())
                    for (const auto& x : it.value())
                        if (x.is_string()) out.push_back(x.get<std::string>());
            }
            collectRefs(it.value(), out);
        }
    } else if (j.is_array()) {
        for (const auto& x : j) collectRefs(x, out);
    }
}

Json paramsOf(const Json& feature) {
    Json p = feature;
    for (const char* k : {"id", "type", "name", "suppressed"}) p.erase(k);
    return p;
}

const Json* activeElementOf(const Json& doc, const std::string& active) {
    const auto it = doc.find("elements");
    if (it == doc.end() || !it->is_array()) return nullptr;
    for (const auto& e : *it)
        if (e.is_object() && e.value("id", "") == active) return &e;
    return nullptr;
}

std::string surfaceKind(kernel::SurfaceInfo::Kind k) {
    switch (k) {
        case kernel::SurfaceInfo::Kind::Plane: return "plane";
        case kernel::SurfaceInfo::Kind::Cylinder: return "cylinder";
        case kernel::SurfaceInfo::Kind::Cone: return "cone";
        case kernel::SurfaceInfo::Kind::Sphere: return "sphere";
        case kernel::SurfaceInfo::Kind::Torus: return "torus";
        case kernel::SurfaceInfo::Kind::Other: return "other";
    }
    return "other";
}

std::string curveKind(kernel::CurveInfo::Kind k) {
    switch (k) {
        case kernel::CurveInfo::Kind::Line: return "line";
        case kernel::CurveInfo::Kind::Circle: return "circle";
        case kernel::CurveInfo::Kind::Other: return "other";
    }
    return "other";
}

Eigen::Vector3d vertexOf(const exchange::BodyMesh& m, uint32_t i) {
    return {m.positions[3 * i], m.positions[3 * i + 1], m.positions[3 * i + 2]};
}

Eigen::Vector3d normalOf(const exchange::BodyMesh& m, uint32_t i) {
    if (m.normals.size() < 3 * size_t(i) + 3) return Eigen::Vector3d::Zero();
    return {m.normals[3 * i], m.normals[3 * i + 1], m.normals[3 * i + 2]};
}

Eigen::Vector3d nearestOnTriangle(const Eigen::Vector3d& p, const Eigen::Vector3d& a, const Eigen::Vector3d& b, const Eigen::Vector3d& c) {
    const Eigen::Vector3d ab = b - a, ac = c - a, ap = p - a;
    const double d1 = ab.dot(ap), d2 = ac.dot(ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const Eigen::Vector3d bp = p - b;
    const double d3 = ab.dot(bp), d4 = ac.dot(bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
    const Eigen::Vector3d cp = p - c;
    const double d5 = ab.dot(cp), d6 = ac.dot(cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const double denom = 1.0 / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}

double segmentDistance(const Eigen::Vector3d& p, const Eigen::Vector3d& a, const Eigen::Vector3d& b) {
    const Eigen::Vector3d d = b - a;
    const double l2 = d.squaredNorm();
    const double t = l2 > 0 ? std::clamp((p - a).dot(d) / l2, 0.0, 1.0) : 0.0;
    return (a + t * d - p).norm();
}

struct BodyInfo {
    std::string bodyId;
    BBox3 bbox;
    double volume = 0, area = 0;
};

struct Shown {
    regen::StatePtr state;
    const kernel::Kernel* k = nullptr;
    std::vector<BodyInfo> infos;
    std::shared_ptr<std::map<size_t, exchange::BodyMesh>> meshes = std::make_shared<std::map<size_t, exchange::BodyMesh>>();
};

std::mutex& shownMu() {
    static std::mutex mu;
    return mu;
}

Result<Shown> shown(Session& s) {
    auto state = session::shownState(s);
    if (!state) return state.error();
    const kernel::Kernel& k = session::kernelOf(s);
    std::lock_guard lk(shownMu());
    static Shown last;
    if (last.state == *state && last.k == &k) return last;
    Shown out;
    out.state = *state;
    out.k = &k;
    for (const auto& b : (*state)->bodies) {
        BodyInfo bi;
        bi.bodyId = b.id;
        bi.bbox = kernel::measure(*out.k).bbox(b.shape);
        const auto mp = kernel::mass(*out.k).massProperties(b.shape);
        bi.volume = mp.volume;
        bi.area = mp.area;
        out.infos.push_back(bi);
    }
    last = out;
    return out;
}

Result<exchange::BodyMesh> meshOf(const Shown& sh, size_t i) {
    {
        std::lock_guard lk(shownMu());
        if (auto it = sh.meshes->find(i); it != sh.meshes->end()) return it->second;
    }
    auto m = session::bodyMesh(*sh.k, *sh.state, int(i), kernel::TessParams{TESS_CHORD, TESS_ANGLE});
    if (!m) return m.error();
    std::lock_guard lk(shownMu());
    (*sh.meshes)[i] = *m;
    return m;
}

struct Entity {
    std::optional<kernel::SurfaceInfo> surface;
    std::optional<kernel::CurveInfo> curve;
    double length = 0;
};

Entity entityOf(const Shown& sh, const std::string& name) {
    Entity out;
    const auto& names = sh.state->names;
    const auto it = names.byName.find(name);
    if (it == names.byName.end()) return out;
    if (it->second.kind == naming::EntityKind::Face) {
        const auto& fe = names.faces.at(size_t(it->second.index));
        out.surface = kernel::geometry(*sh.k).faceSurface(sh.state->bodies.at(size_t(fe.body)).shape, fe.face);
    } else if (it->second.kind == naming::EntityKind::Edge) {
        const auto& ee = names.edges.at(size_t(it->second.index));
        const kernel::Shape& shape = sh.state->bodies.at(size_t(ee.body)).shape;
        out.curve = kernel::geometry(*sh.k).edgeCurve(shape, ee.logical);
        for (const int ke : ee.kernelEdges) out.length += kernel::measure(*sh.k).edgeLength(shape, ke);
    }
    return out;
}

Json placementJson(const regen::Motion3& m) {
    return {{"origin", vec3(m.t)}, {"x", vec3(Eigen::Vector3d(m.R.col(0)))}, {"y", vec3(Eigen::Vector3d(m.R.col(1)))}, {"z", vec3(Eigen::Vector3d(m.R.col(2)))}};
}

void coveredSpans(const exchange::BodyMesh& m, const exchange::FaceRange& fr, const Eigen::Vector3d& p, const Eigen::Vector3d& d,
                  std::vector<std::pair<double, double>>& out) {
    const Eigen::Vector3d u = d.unitOrthogonal(), v = d.cross(u);
    constexpr double TWO_PI = 2 * std::numbers::pi;
    auto angle = [&](uint32_t i) {
        const Eigen::Vector3d w = vertexOf(m, i) - p;
        return std::atan2(w.dot(v), w.dot(u));
    };
    for (uint32_t t = fr.firstTriangle; t < fr.firstTriangle + fr.count; ++t) {
        const double a0 = angle(m.triangles[3 * t]);
        double lo = 0, hi = 0;
        for (int k = 1; k < 3; ++k) {
            double a = angle(m.triangles[3 * t + uint32_t(k)]) - a0;
            while (a > std::numbers::pi) a -= TWO_PI;
            while (a <= -std::numbers::pi) a += TWO_PI;
            lo = std::min(lo, a), hi = std::max(hi, a);
        }
        double from = std::fmod(a0 + lo + 2 * TWO_PI, TWO_PI);
        const double to = from + (hi - lo);
        if (to <= TWO_PI) out.emplace_back(from, to);
        else out.emplace_back(from, TWO_PI), out.emplace_back(0.0, to - TWO_PI);
    }
}

double coveredAngle(std::vector<std::pair<double, double>> spans) {
    std::sort(spans.begin(), spans.end());
    double total = 0, from = -1, to = -1;
    for (const auto& [a, b] : spans) {
        if (a > to + 1e-9) {
            total += std::max(0.0, to - from);
            from = a, to = b;
        } else {
            to = std::max(to, b);
        }
    }
    total += std::max(0.0, to - from);
    return total;
}

void diffJson(const Json& a, const Json& b, const std::string& path, Json& out, size_t& budget) {
    if (budget == 0) return;
    if (a == b) return;
    if (a.is_object() && b.is_object()) {
        std::set<std::string> keys;
        for (auto it = a.begin(); it != a.end(); ++it) keys.insert(it.key());
        for (auto it = b.begin(); it != b.end(); ++it) keys.insert(it.key());
        for (const auto& k : keys) {
            const Json na = a.contains(k) ? a[k] : Json(), nb = b.contains(k) ? b[k] : Json();
            diffJson(na, nb, path + "/" + k, out, budget);
        }
        return;
    }
    --budget;
    out.push_back({{"path", path}, {"old", a}, {"new", b}});
}

std::vector<uint32_t> codePoints(const std::string& s) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const int n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
        uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        for (int k = 1; k < n && i + size_t(k) < s.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + size_t(k)]) & 0x3F);
        out.push_back(cp);
        i += size_t(n);
    }
    return out;
}

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out += char(cp);
    else if (cp < 0x800) out += char(0xC0 | (cp >> 6)), out += char(0x80 | (cp & 0x3F));
    else if (cp < 0x10000) out += char(0xE0 | (cp >> 12)), out += char(0x80 | ((cp >> 6) & 0x3F)), out += char(0x80 | (cp & 0x3F));
    else
        out += char(0xF0 | (cp >> 18)), out += char(0x80 | ((cp >> 12) & 0x3F)), out += char(0x80 | ((cp >> 6) & 0x3F)),
            out += char(0x80 | (cp & 0x3F));
}

bool letter(uint32_t cp) {
    return (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= 0xC0 && cp <= 0x24F && cp != 0xD7 && cp != 0xF7) ||
           (cp >= 0x400 && cp <= 0x4FF);
}

uint32_t lowerCp(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return cp + 32;
    if (cp >= 0x410 && cp <= 0x42F) return cp + 32;
    if (cp == 0x401 || cp == 0x451) return 0x435;
    return cp;
}

std::vector<std::string> words(const std::string& text) {
    std::vector<std::string> out;
    std::string w;
    uint32_t prev = 0;
    for (const uint32_t cp : codePoints(text)) {
        if (!letter(cp)) {
            if (!w.empty()) out.push_back(w), w.clear();
            prev = 0;
            continue;
        }
        const bool upper = cp >= 'A' && cp <= 'Z';
        if (upper && ((prev >= 'a' && prev <= 'z') || (prev >= '0' && prev <= '9')) && !w.empty()) out.push_back(w), w.clear();
        appendUtf8(w, lowerCp(cp));
        prev = cp;
    }
    if (!w.empty()) out.push_back(w);
    return out;
}

std::string stem(const std::string& w) {
    const auto cps = codePoints(w);
    if (cps.size() < 5) return w;
    std::string out;
    for (size_t i = 0; i + 1 < cps.size(); ++i) appendUtf8(out, cps[i]);
    return out;
}

using Words = std::map<std::string, int>;

void addWords(Words& to, const std::string& text, int score) {
    for (const auto& w : words(text)) to[w] = std::max(to[w], score);
}

struct QueryWord {
    std::string word, stem;
    size_t stemLetters = 0;
};

int best(const Words& ws, const QueryWord& q) {
    int b = 0;
    for (auto it = ws.lower_bound(q.stem); it != ws.end() && it->first.compare(0, q.stem.size(), q.stem) == 0; ++it)
        if (it->first.compare(0, q.word.size(), q.word) == 0 || (q.stem != q.word && codePoints(it->first).size() <= q.stemLetters + 1))
            b = std::max(b, it->second);
    return b;
}

struct Searchable {
    std::string name, area;
    Json kind;
    std::vector<std::string> params;
    std::string firstLine;
    Words words;
    std::vector<std::pair<std::string, Words>> kinds;
};

const std::vector<Searchable>& searchables() {
    static const std::vector<Searchable> all = [] {
        std::vector<Searchable> out;
        for (const auto& name : api_catalog::names()) {
            const auto d = api_catalog::entry(name);
            if (!d) continue;
            Searchable e;
            e.name = name;
            e.area = name.substr(0, name.find('.'));
            e.kind = (*d)["kind"];
            const std::string text = d->value("description", std::string());
            e.firstLine = api_catalog::firstLine(text);
            addWords(e.words, text, 1);
            std::set<std::string> seen;
            for (auto it = (*d)["params"].begin(); it != (*d)["params"].end(); ++it) {
                e.params.push_back(it.key());
                addWords(e.words, it.key(), 2);
                for (const auto& k : api_catalog::kindsOf(it.value()["schema"])) {
                    if (!seen.insert(k.kind).second) continue;
                    Words kw;
                    addWords(kw, k.description, 2);
                    if (k.schema.contains("properties"))
                        for (auto f = k.schema["properties"].begin(); f != k.schema["properties"].end(); ++f) addWords(kw, f.key(), 2);
                    addWords(kw, k.kind, 3);
                    e.kinds.emplace_back(k.kind, std::move(kw));
                }
            }
            addWords(e.words, name, 3);
            out.push_back(std::move(e));
        }
        return out;
    }();
    return all;
}

std::map<std::string, Words>& interfaceWords() {
    static std::map<std::string, Words> w;
    return w;
}

Result<size_t> count(const Json& params, const char* key, size_t fallback) {
    if (!params.contains(key)) return fallback;
    const Json& v = params[key];
    if (!v.is_number_integer() || v.get<long long>() < 0) return invalid(std::string(key) + " is a non-negative integer", std::string("/") + key);
    return size_t(v.get<long long>());
}

const char* const STATUS_THEME = "api_net.elementStatus";

struct PartStatuses {
    std::mutex mu;
    uint64_t revision = 0;
    std::map<std::string, std::map<std::string, Json>> byElement;
};

struct SessionStatuses {
    std::map<std::string, std::map<std::string, Json>> byElement;
    std::shared_ptr<PartStatuses> parts = std::make_shared<PartStatuses>();
};

std::mutex g_statusMu;
std::map<const Session*, SessionStatuses>& statusTable() {
    static std::map<const Session*, SessionStatuses> m;
    return m;
}

struct ElementStatuses : ThemeData {
    const Session* owner = nullptr;
    ~ElementStatuses() override {
        std::lock_guard lk(g_statusMu);
        statusTable().erase(owner);
    }
};

void ensureStatuses(Session& s) {
    ThemeHost(s).themeData(STATUS_THEME, [&s] {
        auto d = std::make_unique<ElementStatuses>();
        d->owner = &s;
        std::lock_guard lk(g_statusMu);
        statusTable()[&s];
        return d;
    });
}

std::shared_ptr<PartStatuses> partStatuses(Session& s) {
    ensureStatuses(s);
    std::lock_guard lk(g_statusMu);
    return statusTable()[&s].parts;
}

bool namesContext(const Json& j) {
    if (j.is_string()) {
        const std::string v = j.get<std::string>();
        size_t i = 1;
        while (i < v.size() && std::isdigit(static_cast<unsigned char>(v[i]))) ++i;
        return v.size() > 2 && v[0] == 'i' && i > 1 && i < v.size() && v[i] == '/';
    }
    if (j.is_object() || j.is_array())
        for (const auto& x : j)
            if (namesContext(x)) return true;
    return false;
}

Json statusRecord(const regen::FeatureResult& r) {
    Json messages = Json::array();
    for (const auto& m : r.messages) messages.push_back({{"error", m.error}, {"message", api_catalog::errorToJson(m.e)}});
    return {{"status", regen::featureStatusName(r.status)}, {"messages", messages}};
}

struct StatusHooksInstaller {
    StatusHooksInstaller() {
        ThemeHooks h;
        h.theme = STATUS_THEME;
        h.beforePublish = [](Session& s, const doc::Document& d, const regen::PartResult& r, const std::string&, const Cancel*) {
            std::map<std::string, Json> features;
            for (const auto& [id, fr] : r.featureStatus) features[id] = statusRecord(fr);
            std::lock_guard lk(g_statusMu);
            if (const auto it = statusTable().find(&s); it != statusTable().end()) it->second.byElement[d.active().id()] = std::move(features);
            return true;
        };
        registerThemeHooks(std::move(h));
        ThemeSessionHooks sh;
        sh.theme = STATUS_THEME;
        sh.documentReplaced = [](Session& s) {
            ensureStatuses(s);
            std::lock_guard lk(g_statusMu);
            statusTable()[&s] = SessionStatuses{};
        };
        sh.mirrored = [](const Session& src, Session& mirror) {
            ensureStatuses(mirror);
            std::lock_guard lk(g_statusMu);
            const auto it = statusTable().find(&src);
            if (it != statusTable().end()) statusTable()[&mirror] = it->second;
        };
        registerThemeSessionHooks(std::move(sh));
    }
};
const StatusHooksInstaller g_statusHooks;

std::optional<std::map<std::string, Json>> lastStatuses(const Session& s, const std::string& element) {
    std::lock_guard lk(g_statusMu);
    const auto st = statusTable().find(&s);
    if (st == statusTable().end()) return std::nullopt;
    const auto it = st->second.byElement.find(element);
    if (it == st->second.byElement.end()) return std::nullopt;
    return it->second;
}

}

Json paged(Json out, const char* key, const Json& list, size_t offset, size_t limit) {
    limit = std::clamp<size_t>(limit, 1, LIST_LIMIT);
    const size_t from = std::min(offset, list.size());
    Json part = Json::array();
    for (size_t i = from; i < list.size() && part.size() < limit; ++i) part.push_back(list[i]);
    out[key] = part;
    out["total"] = list.size();
    if (from > 0 || from + part.size() < list.size()) {
        out["offset"] = from;
        out["truncated"] = true;
        if (from + part.size() < list.size()) out["next"] = from + part.size();
    }
    return out;
}

Result<Json> describe(const Json& params) {
    const auto offset = count(params, "offset", 0);
    if (!offset) return offset.error();
    for (const char* k : {"name", "area", "kind"})
        if (params.contains(k) && !params[k].is_string()) return invalid(std::string(k) + " is a string", std::string("/") + k);
    const std::string name = params.value("name", std::string()), area = params.value("area", std::string());
    if (!name.empty()) {
        auto d = api_catalog::describeForAgent(name, params.value("kind", std::string()));
        if (!d) return d.error();
        if (!d->contains("kinds")) return *d;
        const Json kinds = (*d)["kinds"];
        Json out = paged(*d, "kinds", kinds, *offset);
        if (!out.value("truncated", false)) out.erase("total");
        return out;
    }
    const auto all = api_catalog::areas();
    if (area.empty()) {
        Json list = Json::array();
        for (const auto& [a, n] : all) list.push_back({{"area", a}, {"commands", n}});
        return paged(Json::object(), "areas", list, *offset);
    }
    if (std::none_of(all.begin(), all.end(), [&](const auto& a) { return a.first == area; })) {
        std::vector<std::string> allowed;
        for (const auto& a : all) allowed.push_back(a.first);
        return Error("API_INVALID_PARAMS").with("detail", "no such area").with("allowed", allowed);
    }
    Json list = Json::array();
    for (const auto& e : searchables())
        if (e.area == area) list.push_back({{"name", e.name}, {"kind", e.kind}, {"description", e.firstLine}});
    return paged(Json{{"area", area}}, "entries", list, *offset);
}

namespace {

bool isSketch(const std::string& type) { return type == "sketch" || type == "sketch3d"; }

Json treeParams(const Json& feature) {
    Json p = paramsOf(feature);
    const bool sketch = isSketch(feature.value("type", ""));
    for (auto it = p.begin(); it != p.end(); ++it)
        if (it.value().is_array() && (sketch || it.value().size() > LIST_LIMIT)) it.value() = Json{{"count", it.value().size()}};
    return p;
}

const char* const ELEMENT_LISTS[] = {"instances", "mates", "sheets"};

std::string countKey(const std::string& list) { return list.substr(0, list.size() - 1) + "Count"; }

Json elementLists(Session& s, const doc::Element& el, bool isActive) {
    Json out = Json::object();
    if (el.isAssembly()) {
        Json instances = Json::array(), mates = Json::array();
        const auto a = isActive ? session::assembly(s) : nullptr;
        std::map<std::string, const doc::Instance*> own;
        for (const auto& in : el.instances()) own[in.id()] = &in;
        auto refOf = [](const std::string& element, const std::string& file) {
            Json r = {{"element", element}};
            if (!file.empty()) r["file"] = file;
            return r;
        };
        if (a) {
            for (const auto& e : a->instances) {
                Json j = {{"id", e.path}, {"name", e.name}, {"ref", refOf(e.element, e.file)}, {"fixed", e.fixed}, {"suppressed", e.suppressed},
                          {"hidden", e.hidden}, {"position", placementJson(e.world)}};
                if (!e.frame.empty()) j["derived"] = e.frame;
                else if (!e.connection.empty()) j["derived"] = e.connection;
                else if (!e.pattern.empty()) j["derived"] = e.pattern;
                if (e.error) j["error"] = api_catalog::errorToJson(*e.error);
                instances.push_back(std::move(j));
            }
        } else {
            for (const auto& in : el.instances())
                instances.push_back({{"id", in.id()}, {"name", in.name()}, {"ref", refOf(in.refElement(), in.refFile())}, {"fixed", in.fixed()},
                                     {"suppressed", in.suppressed()}, {"hidden", in.hidden()},
                                     {"position", placementJson(regen::motionOf(in.position(), in.rotation()))}});
        }
        std::map<std::string, const regen::MateStatus*> status;
        if (a)
            for (const auto& m : a->mates) status[m.id] = &m;
        auto messagesOf = [](const regen::MateStatus& m) {
            Json msgs = Json::array();
            if (m.error) msgs.push_back(api_catalog::errorToJson(*m.error));
            if (m.warning) msgs.push_back(api_catalog::errorToJson(*m.warning));
            return msgs;
        };
        auto statusName = [](const regen::MateStatus& m) { return m.error ? "error" : m.warning ? "warning" : "ok"; };
        for (const auto& m : el.mates()) {
            Json j = {{"id", m.id()}, {"name", m.name()}, {"type", m.type()}, {"refs", m.refs()}, {"suppressed", m.suppressed()}, {"status", nullptr},
                      {"messages", Json::array()}};
            if (const auto it = status.find(m.id()); it != status.end()) j["status"] = statusName(*it->second), j["messages"] = messagesOf(*it->second);
            else if (a && m.suppressed()) j["status"] = "suppressed";
            mates.push_back(std::move(j));
        }
        if (a)
            for (const auto& m : a->nestedMates)
                mates.push_back({{"id", m.id}, {"name", m.name}, {"status", statusName(m)}, {"messages", messagesOf(m)}});
        out["instances"] = instances;
        out["mates"] = mates;
    }
    if (el.isDrawing() || el.isSpecification()) {
        Json sheets = Json::array();
        for (const auto& sh : el.sheets()) sheets.push_back({{"id", sh.id()}, {"name", sh.name()}, {"format", sh.format()}, {"scale", sh.scale()}});
        out["sheets"] = sheets;
    }
    return out;
}

}

Result<Json> tree(Session& s, const Json& params) {
    const bool full = params.value("detail", "brief") == "full";
    const std::string filter = lower(params.value("filter", ""));
    const auto offset = count(params, "offset", 0);
    if (!offset) return offset.error();
    const auto limit = count(params, "limit", RESPONSE_LIMIT);
    if (!limit) return limit.error();
    for (const char* k : {"element", "feature", "list"})
        if (params.contains(k) && !params[k].is_string()) return invalid(std::string(k) + " is an ID", std::string("/") + k);
    const std::string onlyElement = params.value("element", std::string()), onlyFeature = params.value("feature", std::string());
    const std::string list = params.value("list", std::string("features"));
    if (list != "features" && std::find(std::begin(ELEMENT_LISTS), std::end(ELEMENT_LISTS), list) == std::end(ELEMENT_LISTS))
        return Error("API_INVALID_PARAMS").with("detail", "no such list").with("allowed", std::vector<std::string>{"features", "instances", "mates", "sheets"});
    const Json doc = documentJson(s);
    const auto model = api::core(s).document().document;
    const std::string active = api::core(s).activeElement();
    auto statusOf = [&](const std::string& id) {
        const Json r = api_catalog::call(s, "features.featureStatus", Json{{"id", id}}).value("result", Json());
        return r.is_object() ? r : Json{{"status", nullptr}, {"messages", Json::array()}};
    };
    const PartResultPtr published = api::core(s).regenResult();
    const std::string self = ThemeHost(s).selfPath();
    auto evaluatedNow = [&](const std::string& element) -> std::optional<std::map<std::string, Json>> {
        if (!published) return std::nullopt;
        const std::map<std::string, regen::FeatureResult>* found = nullptr;
        PartResultPtr part;
        if (published->assembly)
            for (const auto& e : published->assembly->instances)
                if (e.file.empty() && e.element == element && e.kind == "part") {
                    const auto shared = partStatuses(s);
                    const uint64_t revision = api::core(s).revision();
                    {
                        std::lock_guard lk(shared->mu);
                        if (shared->revision == revision)
                            if (const auto it = shared->byElement.find(element); it != shared->byElement.end()) return it->second;
                    }
                    doc::Document d = *api::core(s).document().document;
                    if (d.elementIndex(element) < 0) break;
                    d.activeElement() = element;
                    if (auto r = ThemeHost(s).elementResult(d); r && *r) {
                        part = *r;
                        found = &part->featureStatus;
                        std::map<std::string, Json> out;
                        for (const auto& [id, fr] : *found) out[id] = statusRecord(fr);
                        std::lock_guard lk(shared->mu);
                        if (shared->revision != revision) shared->byElement.clear(), shared->revision = revision;
                        shared->byElement[element] = out;
                        return out;
                    }
                    break;
                }
        if (!found)
            for (const auto& [key, m] : published->models)
                if (m.modelResult && m.modelDoc && m.modelDoc->active().id() == element && key.rfind(self + "#", 0) == 0) {
                    found = &m.modelResult->featureStatus;
                    break;
                }
        if (!found) return std::nullopt;
        std::map<std::string, Json> out;
        for (const auto& [id, fr] : *found) out[id] = statusRecord(fr);
        return out;
    };
    auto inAssembly = [&](const std::string& element) {
        if (!published || !published->assembly) return false;
        for (const auto& e : published->assembly->instances)
            if (e.file.empty() && e.element == element && e.kind == "part") return true;
        return false;
    };
    std::map<std::string, std::optional<std::map<std::string, Json>>> others;
    auto otherStatuses = [&](const std::string& element) -> const std::optional<std::map<std::string, Json>>& {
        auto it = others.find(element);
        if (it == others.end()) {
            auto now = evaluatedNow(element);
            it = others.emplace(element, now ? std::move(now) : lastStatuses(s, element)).first;
        }
        return it->second;
    };
    auto featureJson = [&](const Json& f, const std::string& element, bool isActive, bool detail, bool whole) {
        const std::string id = f.value("id", "");
        Json fj = {{"id", id}, {"type", f.value("type", "")}, {"name", f.value("name", "")}, {"suppressed", f.value("suppressed", false)}};
        if (isActive) {
            const Json st = statusOf(id);
            fj["status"] = st.value("status", Json());
            fj["messages"] = st.value("messages", Json::array());
        } else {
            const auto& known = otherStatuses(element);
            const auto it = known ? known->find(id) : std::map<std::string, Json>::const_iterator();
            const bool has = known && it != known->end();
            fj["status"] = has ? it->second.value("status", Json()) : Json();
            fj["messages"] = has ? it->second.value("messages", Json::array()) : Json::array();
            if (has && inAssembly(element) && namesContext(f)) fj["context"] = true;
        }
        if (detail) {
            fj["params"] = whole ? paramsOf(f) : treeParams(f);
            std::vector<std::string> refs;
            collectRefs(paramsOf(f), refs);
            fj["refs"] = refs;
        }
        return fj;
    };
    auto elementHead = [&](const Json& e) {
        const std::string id = e.value("id", "");
        Json head{{"id", id}, {"kind", e.value("kind", "")}, {"name", e.value("name", "")}, {"active", id == active}};
        if (id != active) head["evaluated"] = otherStatuses(id).has_value();
        return head;
    };
    auto listsOf = [&](const Json& e) {
        const int i = model ? model->elementIndex(e.value("id", "")) : -1;
        return i < 0 ? Json::object() : elementLists(s, model->elements()[size_t(i)], e.value("id", "") == active);
    };
    const Json elementsDoc = doc.value("elements", Json::array());
    if (!onlyFeature.empty()) {
        for (const auto& e : elementsDoc) {
            if (!onlyElement.empty() && e.value("id", "") != onlyElement) continue;
            for (const auto& f : e.value("features", Json::array()))
                if (f.value("id", "") == onlyFeature)
                    return Json{{"element", elementHead(e)}, {"feature", featureJson(f, e.value("id", ""), e.value("id", "") == active, true, true)}};
        }
        return Error("API_NOT_FOUND").with("id", onlyFeature);
    }
    auto matches = [&](const Json& e, const Json& f) {
        if (filter.empty()) return true;
        for (const auto& v : {e.value("id", ""), e.value("name", ""), f.value("id", ""), f.value("name", ""), f.value("type", "")})
            if (lower(v).find(filter) != std::string::npos) return true;
        return false;
    };
    Json elements = Json::array();
    size_t total = 0;
    bool listsFit = true;
    bool found = onlyElement.empty();
    for (const auto& e : elementsDoc) {
        if (!onlyElement.empty() && e.value("id", "") != onlyElement) continue;
        found = true;
        Json el = elementHead(e);
        el["features"] = Json::array();
        for (const auto& f : e.value("features", Json::array()))
            if (matches(e, f)) el["features"].push_back(featureJson(f, e.value("id", ""), el["active"].get<bool>(), full, false));
        if (!filter.empty() && onlyElement.empty() && el["features"].empty() && !matches(e, Json::object())) continue;
        total += el["features"].size();
        const Json lists = listsOf(e);
        for (auto it = lists.begin(); it != lists.end(); ++it) {
            el[it.key()] = it.value();
            if (it.value().size() > LIST_LIMIT) listsFit = false;
        }
        elements.push_back(std::move(el));
    }
    if (!found) return Error("API_NOT_FOUND").with("id", onlyElement);
    if (!onlyElement.empty()) {
        Json el = elements.empty() ? Json::object() : elements[0];
        if (list != "features") {
            const Json items = el.value(list, Json::array());
            Json head = elementHead(el);
            head[list] = Json::array();
            Json out = paged(Json::object(), "items", items, *offset);
            head[list] = out["items"];
            out.erase("items");
            out["elements"] = Json::array({head});
            return out;
        }
        for (const char* l : ELEMENT_LISTS)
            if (el.contains(l) && el[l].size() > LIST_LIMIT) {
                el[countKey(l)] = el[l].size();
                el[l].erase(el[l].begin() + long(LIST_LIMIT), el[l].end());
            }
        const Json features = el.value("features", Json::array());
        Json part = Json::array();
        size_t i = std::min(*offset, features.size());
        const size_t from = i;
        Json out = {{"elements", Json::array()}, {"total", features.size()}};
        for (; i < features.size() && part.size() < LIST_LIMIT; ++i) {
            Json f = features[i];
            if (api_mcp::measure(f, *limit) > *limit / 2) {
                f.erase("params");
                f.erase("refs");
                f["truncated"] = true;
            }
            part.push_back(f);
            el["features"] = part;
            if (api_mcp::measure(Json{{"elements", Json::array({el})}}, *limit) > *limit && part.size() > 1) {
                part.erase(part.size() - 1);
                break;
            }
        }
        el["features"] = part;
        out["elements"].push_back(el);
        if (from > 0 || from + part.size() < features.size()) {
            out["offset"] = from;
            out["truncated"] = true;
            if (from + part.size() < features.size()) out["next"] = from + part.size();
        }
        return out;
    }
    Json out = {{"elements", elements}};
    if (elements.size() <= LIST_LIMIT && total <= LIST_LIMIT && listsFit && api_mcp::measure(out, *limit) <= *limit) return out;
    Json levels = Json::array();
    for (const auto& el : elements) {
        Json l = el;
        l.erase("features");
        l["featureCount"] = el["features"].size();
        for (const char* k : ELEMENT_LISTS)
            if (el.contains(k)) {
                l.erase(k);
                l[countKey(k)] = el[k].size();
            }
        levels.push_back(std::move(l));
    }
    Json r = paged(Json::object(), "elements", levels, *offset);
    r["elementCount"] = levels.size();
    r["total"] = total;
    r["truncated"] = true;
    return r;
}

const std::vector<std::pair<std::string, std::string>>& wholeEntries() {
    static const std::vector<std::pair<std::string, std::string>> e = {
        {"session.document", "agent.tree"},
        {"session.documentText", "agent.tree"},
        {"catalogs.libraryCatalog", "library.libraryFind, library.librarySections, library.libraryElement"}};
    return e;
}

Json libraryPointer(const Json& answer) {
    if (!answer.is_object() || answer.value("total", 0) <= 0) return nullptr;
    Json out = {{"use", "library.libraryFind"}, {"total", answer["total"]}};
    if (answer.contains("categories")) {
        Json cats = Json::array();
        for (const auto& c : answer["categories"]) {
            if (cats.size() >= FIND_LIBRARY) break;
            cats.push_back(c);
        }
        out["categories"] = cats;
        return out;
    }
    Json items = Json::array();
    for (const auto& it : answer.value("items", Json::array())) {
        if (items.size() >= FIND_LIBRARY) break;
        Json r = {{"id", it.value("id", "")}, {"title", it.value("title", "")}, {"standard", it.value("standard", "")}, {"section", it.value("section", Json(""))}};
        if (it.contains("matchedRow")) r["matchedRow"] = it["matchedRow"];
        items.push_back(r);
    }
    out["items"] = items;
    return out;
}

Json unknownCommandAdvice(const std::string& name) {
    auto lower = [](const std::string& t) {
        std::string out;
        for (const uint32_t cp : codePoints(t)) appendUtf8(out, lowerCp(cp));
        return out;
    };
    auto methodOf = [&](const std::string& n) { return lower(n.substr(n.find('.') == std::string::npos ? 0 : n.find('.') + 1)); };
    const std::string m = methodOf(name);
    Json out = Json::object();
    if (m.empty()) return out;
    std::vector<std::string> same, near;
    for (const auto& n : api_catalog::names()) {
        if (n == name) continue;
        const std::string nm = methodOf(n);
        if (nm == m) same.push_back(n);
        else if (nm.rfind(m, 0) == 0 || nm.find(m) != std::string::npos || m.find(nm) != std::string::npos) near.push_back(n);
    }
    Json similar = Json::array();
    for (const auto* group : {&same, &near})
        for (const auto& n : *group)
            if (similar.size() < FIND_LIBRARY) similar.push_back(n);
    if (!similar.empty()) out["similar"] = similar;
    for (const auto& [entry, use] : wholeEntries())
        if (methodOf(entry) == m) out["use"] = use;
    return out;
}

Result<Json> topology(Session& s, const Json& params) {
    const bool full = params.value("detail", "brief") == "full";
    const std::string only = params.value("body", ""), type = params.value("type", "");
    const auto offset = count(params, "offset", 0);
    if (!offset) return offset.error();
    auto sh0 = shown(s);
    if (!sh0) return sh0.error();
    const Shown& sh = *sh0;
    std::vector<size_t> page;
    for (size_t i = 0; i < sh.infos.size(); ++i)
        if (only.empty() || sh.infos[i].bodyId == only) page.push_back(i);
    if (!only.empty() && page.empty()) return Error("API_NOT_FOUND").with("id", only);
    const size_t bodyCount = page.size();
    const size_t first = only.empty() ? std::min(*offset, page.size()) : 0;
    page.erase(page.begin(), page.begin() + long(first));
    if (page.size() > LIST_LIMIT) page.resize(LIST_LIMIT);
    const size_t itemFrom = only.empty() ? 0 : *offset;
    const auto limit = count(params, "limit", RESPONSE_LIMIT / std::max<size_t>(1, page.size()));
    if (!limit) return limit.error();
    struct Gear {
        std::string id;
        regen::GearEntry g;
    };
    std::vector<Gear> gears;
    if (const auto a = session::assembly(s); a && api::core(s).document().document->active().isAssembly()) {
        for (const auto& e : a->instances) {
            if (!e.state || e.hidden || e.suppressed || e.error) continue;
            for (auto g : e.state->gears) {
                g.origin = e.world.apply(g.origin);
                g.dir = e.world.applyDir(g.dir);
                g.ref = e.world.applyDir(g.ref);
                gears.push_back({e.path + "/" + g.feature, g});
            }
        }
    } else {
        for (const auto& g : sh.state->gears) gears.push_back({g.feature, g});
    }
    std::map<std::string, Json> gearsOf;
    for (const auto& gr : gears) {
        std::string body;
        for (const auto& bi : sh.infos) {
            if (gr.id.find('/') != std::string::npos && bi.bodyId.rfind(gr.id.substr(0, gr.id.rfind('/')) + "/", 0) != 0) continue;
            BBox3 b = bi.bbox;
            if (b.isEmpty()) continue;
            b.extend(b.min() - Eigen::Vector3d::Constant(GEOMETRY_TOL * 1e3));
            b.extend(b.max() + Eigen::Vector3d::Constant(GEOMETRY_TOL * 1e3));
            if (body.empty() || b.contains(gr.g.origin)) body = bi.bodyId;
            if (b.contains(gr.g.origin)) break;
        }
        if (body.empty()) continue;
        Json& list = gearsOf[body];
        if (list.is_null()) list = Json::array();
        list.push_back({{"gear", gr.id}, {"module", gr.g.module}, {"teeth", gr.g.teeth}, {"internal", gr.g.internal},
                        {"axis", {{"point", vec3(gr.g.origin)}, {"dir", vec3(gr.g.dir)}}}});
    }
    Json bodies = Json::array();
    bool truncated = false;
    for (const size_t bi : page) {
        const BodyInfo& info = sh.infos[bi];
        auto mesh0 = meshOf(sh, bi);
        if (!mesh0) return mesh0.error();
        const auto& mesh = *mesh0;
        Json faces = Json::array(), edges = Json::array();
        std::map<std::string, int> faceKinds, edgeKinds;
        struct Hole {
            double radius;
            Eigen::Vector3d point, dir;
            std::vector<std::string> faces;
            std::vector<std::pair<double, double>> spans;
        };
        std::vector<Hole> holes;
        for (const auto& fr : mesh.faceRanges) {
            std::string kind = "other";
            if (const auto t = entityOf(sh, fr.name); t.surface) {
                kind = surfaceKind(t.surface->kind);
                if (t.surface->kind == kernel::SurfaceInfo::Kind::Cylinder && !t.surface->convex) {
                    const Eigen::Vector3d p = t.surface->point, d = t.surface->dir.normalized();
                    Hole* into = nullptr;
                    for (auto& h : holes) {
                        const bool sameRadius = std::abs(h.radius - t.surface->radius) <= GEOMETRY_TOL * std::max(1.0, h.radius);
                        const bool parallel = h.dir.cross(d).norm() <= GEOMETRY_TOL;
                        const Eigen::Vector3d w = p - h.point;
                        const bool onAxis = (w - w.dot(h.dir) * h.dir).norm() <= GEOMETRY_TOL * std::max(1.0, w.norm());
                        if (sameRadius && parallel && onAxis) {
                            into = &h;
                            break;
                        }
                    }
                    if (!into) {
                        holes.push_back({t.surface->radius, p, d, {}, {}});
                        into = &holes.back();
                    }
                    into->faces.push_back(fr.name);
                    coveredSpans(mesh, fr, into->point, into->dir, into->spans);
                }
            }
            ++faceKinds[kind];
            if (full && fr.count > 0 && (type.empty() || type == kind)) {
                const uint32_t t0 = fr.firstTriangle;
                const uint32_t i0 = mesh.triangles[3 * t0], i1 = mesh.triangles[3 * t0 + 1], i2 = mesh.triangles[3 * t0 + 2];
                const Eigen::Vector3d c = (vertexOf(mesh, i0) + vertexOf(mesh, i1) + vertexOf(mesh, i2)) / 3;
                Eigen::Vector3d n = normalOf(mesh, i0) + normalOf(mesh, i1) + normalOf(mesh, i2);
                if (n.norm() > 0) n.normalize();
                faces.push_back({{"name", fr.name}, {"type", kind}, {"point", vec3(c)}, {"normal", vec3(n)}});
            }
        }
        std::erase_if(holes, [](const Hole& h) { return coveredAngle(h.spans) < 2 * std::numbers::pi - HOLE_CLOSED_TOL; });
        for (const auto& ed : mesh.edges) {
            const Entity t = entityOf(sh, ed.name);
            const std::string kind = t.curve ? curveKind(t.curve->kind) : "other";
            ++edgeKinds[kind];
            if (full && (type.empty() || type == kind)) edges.push_back({{"name", ed.name}, {"type", kind}, {"length", t.length}});
        }
        std::sort(holes.begin(), holes.end(), [](const Hole& a, const Hole& b) {
            if (a.radius != b.radius) return a.radius < b.radius;
            return std::lexicographical_compare(a.point.data(), a.point.data() + 3, b.point.data(), b.point.data() + 3);
        });
        Json hj = Json::array();
        for (size_t i = 0; i < holes.size() && i < LIST_LIMIT; ++i)
            hj.push_back({{"radius", holes[i].radius}, {"axis", {{"point", vec3(holes[i].point)}, {"dir", vec3(holes[i].dir)}}}, {"faces", holes[i].faces}});
        Json b = {{"body", info.bodyId}, {"volume", info.volume}, {"bbox", bboxJson(info.bbox)}, {"holes", hj}};
        if (auto g = gearsOf.find(info.bodyId); g != gearsOf.end()) b["gears"] = g->second;
        if (holes.size() > LIST_LIMIT) b["holeCount"] = holes.size(), truncated = true;
        auto fitHoles = [&] {
            while (api_mcp::measure(b, *limit) > *limit && !b["holes"].empty()) {
                b["holes"].erase(b["holes"].size() - 1);
                b["holeCount"] = holes.size();
                truncated = true;
            }
        };
        if (!full) {
            b["faces"] = faceKinds;
            b["edges"] = edgeKinds;
            fitHoles();
        } else {
            b["faceCount"] = faces.size();
            b["edgeCount"] = edges.size();
            Json fp = Json::array(), ep = Json::array();
            for (size_t i = itemFrom; i < faces.size() && fp.size() < LIST_LIMIT; ++i) fp.push_back(faces[i]);
            for (size_t i = itemFrom; i < edges.size() && ep.size() < LIST_LIMIT; ++i) ep.push_back(edges[i]);
            b["faces"] = fp;
            b["edges"] = ep;
            while (api_mcp::measure(b, *limit) > *limit && (fp.size() > 1 || ep.size() > 1)) {
                if (ep.size() >= fp.size()) ep.erase(ep.size() - 1);
                else fp.erase(fp.size() - 1);
                b["faces"] = fp;
                b["edges"] = ep;
            }
            fitHoles();
            size_t step = SIZE_MAX;
            if (itemFrom + fp.size() < faces.size()) step = std::min(step, fp.size());
            if (itemFrom + ep.size() < edges.size()) step = std::min(step, ep.size());
            if (step != SIZE_MAX || itemFrom > 0) {
                truncated = true;
                b["offset"] = itemFrom;
                if (step != SIZE_MAX) b["next"] = itemFrom + std::max<size_t>(step, 1);
            }
        }
        bodies.push_back(std::move(b));
    }
    Json out = {{"bodies", bodies}};
    if (only.empty() && (first > 0 || first + bodies.size() < bodyCount)) {
        out["offset"] = first;
        out["total"] = bodyCount;
        if (first + bodies.size() < bodyCount) out["next"] = first + bodies.size();
        truncated = true;
    }
    if (truncated) out["truncated"] = true;
    return out;
}

Result<Json> pick(Session& s, const Json& params) {
    const Json pj = params.value("point", Json());
    if (!pj.is_array() || pj.size() != 3 || !pj[0].is_number() || !pj[1].is_number() || !pj[2].is_number())
        return invalid("point is [x, y, z]", "/point");
    const Eigen::Vector3d p(pj[0].get<double>(), pj[1].get<double>(), pj[2].get<double>());
    const std::string kind = params.value("kind", "face");
    if (kind != "face" && kind != "edge") return invalid("kind is face or edge", "/kind");
    auto sh = shown(s);
    if (!sh) return sh.error();
    double best = std::numeric_limits<double>::infinity();
    std::string name, body;
    for (size_t bi = 0; bi < sh->infos.size(); ++bi) {
        BBox3 box = sh->infos[bi].bbox;
        if (box.isEmpty()) continue;
        if (std::isfinite(best) && box.exteriorDistance(p) > best) continue;
        auto m = meshOf(*sh, bi);
        if (!m) return m.error();
        const auto& mesh = *m;
        if (kind == "face") {
            for (const auto& fr : mesh.faceRanges)
                for (uint32_t t = fr.firstTriangle; t < fr.firstTriangle + fr.count; ++t) {
                    const Eigen::Vector3d q = nearestOnTriangle(p, vertexOf(mesh, mesh.triangles[3 * t]), vertexOf(mesh, mesh.triangles[3 * t + 1]),
                                                                vertexOf(mesh, mesh.triangles[3 * t + 2]));
                    if (const double d = (q - p).norm(); d < best) best = d, name = fr.name, body = mesh.bodyId;
                }
        } else {
            for (const auto& ed : mesh.edges)
                for (const auto& pl : ed.polylines)
                    for (size_t i = 3; i + 2 < pl.size(); i += 3) {
                        const double d = segmentDistance(p, {pl[i - 3], pl[i - 2], pl[i - 1]}, {pl[i], pl[i + 1], pl[i + 2]});
                        if (d < best) best = d, name = ed.name, body = mesh.bodyId;
                    }
        }
    }
    if (name.empty() || best > PICK_TOL + TESS_CHORD) {
        Error e("AGENT_NOTHING_AT_POINT");
        e.with("distance", std::isfinite(best) ? best : -1.0);
        return e;
    }
    return Json{{"name", name}, {"body", body}, {"distance", best}};
}

std::optional<Error> checkExpect(const Json& expect, const Json& m, const Json& report) {
    if (!expect.is_object()) return invalid("expect is an object", "/expect");
    for (const char* k : {"tol", "tolVolume", "tolBbox"})
        if (expect.contains(k) && (!expect[k].is_number() || expect[k].get<double>() < 0))
            return invalid(std::string(k) + " is a non-negative number", std::string("/expect/") + k);
    if (expect.contains("noFeatureErrors") && !expect["noFeatureErrors"].is_boolean())
        return invalid("noFeatureErrors is true or false", "/expect/noFeatureErrors");
    const double tol = expect.value("tol", EXPECT_TOL);
    const double tolVolume = expect.value("tolVolume", tol), tolBbox = expect.value("tolBbox", tol);
    Json expected = Json::object(), actual = Json::object();
    bool bad = false;
    if (expect.contains("volume")) {
        if (!expect["volume"].is_number()) return invalid("volume is a number", "/expect/volume");
        const double v = expect["volume"].get<double>(), a = m.value("volume", 0.0);
        if (std::abs(a - v) > tolVolume * std::max(1.0, std::abs(v))) bad = true;
        expected["volume"] = v, actual["volume"] = a;
    }
    if (expect.contains("bodies")) {
        if (!expect["bodies"].is_number_integer()) return invalid("bodies is an integer", "/expect/bodies");
        if (expect["bodies"].get<long long>() != m.value("bodies", 0LL)) bad = true;
        expected["bodies"] = expect["bodies"], actual["bodies"] = m.value("bodies", 0);
    }
    if (expect.contains("bbox")) {
        const Json& b = expect["bbox"];
        auto ok3 = [](const Json& v) { return v.is_array() && v.size() == 3 && v[0].is_number() && v[1].is_number() && v[2].is_number(); };
        if (!b.is_array() || b.size() != 2 || !ok3(b[0]) || !ok3(b[1])) return invalid("bbox is [[xmin, ymin, zmin], [xmax, ymax, zmax]]", "/expect/bbox");
        const Json a = m.value("bbox", Json());
        if (!a.is_array()) bad = true;
        else
            for (int i = 0; i < 2; ++i)
                for (int k = 0; k < 3; ++k)
                    if (std::abs(a[i][k].get<double>() - b[i][k].get<double>()) > tolBbox) bad = true;
        expected["bbox"] = b, actual["bbox"] = a;
    }
    if (expect.value("noFeatureErrors", true) && report.is_object()) {
        Json errors = Json::array();
        for (const auto& f : report.value("features", Json::array()))
            if (f.value("status", "") == "error") errors.push_back(f.value("id", ""));
        if (!errors.empty()) {
            bad = true;
            expected["noFeatureErrors"] = true;
            actual["featureErrors"] = errors;
        }
    }
    if (!bad) return std::nullopt;
    Error e("AGENT_EXPECT_MISMATCH");
    e.with("expected", expected.dump()).with("actual", actual.dump());
    return e;
}

namespace {

Json publishedStatuses(Session& s) {
    Json out = {{"features", Json::object()}, {"mates", Json::object()}, {"patterns", Json::object()}};
    const PartResultPtr r = api::core(s).regenResult();
    if (!r) return out;
    for (const auto& [id, fr] : r->featureStatus) out["features"][id] = regen::featureStatusName(fr.status);
    if (const auto& a = r->assembly)
        for (const auto& m : a->mates) out["mates"][m.id] = m.error ? "error" : m.warning ? "warning" : "ok";
    return out;
}

Json lostReferences(Session& s) {
    Json out = Json::object();
    const Json r = api_catalog::call(s, "features.lostReferences", Json{{"params", {{"chordTol", 0.5}, {"angleTol", 0.5}}}}).value("result", Json());
    for (const auto& l : r.is_array() ? r : Json::array()) {
        const Json rec = {{"owner", l.value("owner", "")}, {"feature", l.value("feature", "")}, {"ref", l.value("ref", "")}};
        out[rec["owner"].get<std::string>() + " " + rec["feature"].get<std::string>() + " " + rec["ref"].get<std::string>()] = rec;
    }
    return out;
}

int statusRank(const std::string& status) { return status == "error" ? 2 : status == "warning" ? 1 : 0; }

}

Json placementsBefore(Session& s) {
    Json placements = Json::object();
    if (api::core(s).document().document->active().isAssembly())
        if (const auto a = session::assembly(s))
            for (const auto& e : a->instances) placements[e.path] = placementJson(e.world);
    Json statuses = publishedStatuses(s);
    if (api::core(s).document().document->active().isAssembly()) {
        const Json state = api_catalog::call(s, "assemblyState.assembly", Json::object()).value("result", Json());
        for (const auto& x : state.is_object() ? state.value("patterns", Json::array()) : Json::array())
            if (x.value("status", Json()).is_string()) statuses["patterns"][x.value("id", "")] = x["status"];
    }
    statuses["lost"] = lostReferences(s);
    return {{"placements", placements}, {"statuses", statuses}};
}

Json regenReport(Session& s, const Json& before, const Json& beforeState) {
    Json out = Json::object();
    const Json placements = beforeState.value("placements", Json::object());
    const Json was = beforeState.value("statuses", Json::object());
    const Json after = documentJson(s);
    const std::string active = api::core(s).activeElement();
    const Json* now = activeElementOf(after, active);
    if (!now) return out;
    const PartResultPtr r = api::core(s).regenResult();
    Json worse = Json::array(), better = Json::array();
    auto compare = [&](const std::string& oldStatus, const std::string& status, Json record) {
        if (statusRank(status) > statusRank(oldStatus)) {
            if (!oldStatus.empty()) record["was"] = oldStatus;
            worse.push_back(std::move(record));
        } else if (statusRank(status) < statusRank(oldStatus)) {
            record["was"] = oldStatus;
            better.push_back(std::move(record));
        }
    };
    auto featureRecord = [](const Json& f, const regen::FeatureResult& fr) {
        Json messages = Json::array();
        for (const auto& m : fr.messages) messages.push_back({{"error", m.error}, {"message", api_catalog::errorToJson(m.e)}});
        return Json{{"id", f.value("id", "")}, {"name", f.value("name", "")}, {"type", f.value("type", "")},
                    {"status", regen::featureStatusName(fr.status)}, {"messages", messages}};
    };
    if (r) {
        const Json oldFeatures = was.value("features", Json::object());
        for (const auto& f : now->value("features", Json::array())) {
            const auto it = r->featureStatus.find(f.value("id", ""));
            if (it == r->featureStatus.end()) continue;
            compare(oldFeatures.value(f.value("id", ""), std::string()), regen::featureStatusName(it->second.status), featureRecord(f, it->second));
        }
    }
    if (!worse.empty()) out["features"] = worse;
    if (!better.empty()) out["improved"] = better;
    {
        const Json oldLost = was.value("lost", Json::object());
        Json lost = Json::array();
        const Json lostNow = lostReferences(s);
        for (auto it = lostNow.begin(); it != lostNow.end(); ++it)
            if (!oldLost.contains(it.key())) lost.push_back(it.value());
        if (!lost.empty()) out["lost"] = lost;
    }
    const auto a = now->value("kind", "") == "assembly" ? session::assembly(s) : nullptr;
    if (!a) return out;
    const Json state = api_catalog::call(s, "assemblyState.assembly", Json::object()).value("result", Json());
    Json mates = Json::array(), patterns = Json::array(), improvedLists = Json::array();
    const Json* wasEl = activeElementOf(before, active);
    auto touched = [&](const char* key) {
        std::set<std::string> ids;
        std::map<std::string, Json> old;
        if (wasEl)
            for (const auto& x : wasEl->value(key, Json::array())) old[x.value("id", "")] = x;
        for (const auto& x : now->value(key, Json::array()))
            if (auto it = old.find(x.value("id", "")); it == old.end() || it->second != x) ids.insert(x.value("id", ""));
        return ids;
    };
    auto listCompare = [&](const char* key, Json& list) {
        const Json old = was.value(key, Json::object());
        const std::set<std::string> changedByCall = touched(key);
        for (const auto& x : state.is_object() ? state.value(key, Json::array()) : Json::array()) {
            const std::string status = x.value("status", Json()).is_string() ? x["status"].get<std::string>() : std::string();
            const std::string oldStatus = old.value(x.value("id", ""), std::string());
            Json record = x;
            if (statusRank(status) > statusRank(oldStatus) || changedByCall.count(x.value("id", ""))) {
                if (!oldStatus.empty()) record["was"] = oldStatus;
                list.push_back(std::move(record));
            } else if (statusRank(status) < statusRank(oldStatus)) {
                record["was"] = oldStatus;
                record["kind"] = std::string(key) == "mates" ? "mate" : "pattern";
                improvedLists.push_back(std::move(record));
            }
        }
    };
    listCompare("mates", mates);
    listCompare("patterns", patterns);
    for (auto& m : mates)
        for (const auto& x : now->value("mates", Json::array()))
            if (x.value("id", "") == m.value("id", "")) m["type"] = x.value("type", "");
    if (!mates.empty()) out["mates"] = mates;
    if (!patterns.empty()) out["patterns"] = patterns;
    for (auto& x : improvedLists) {
        if (!out.contains("improved")) out["improved"] = Json::array();
        out["improved"].push_back(std::move(x));
    }
    Json moved = Json::array();
    for (const auto& e : a->instances) {
        const Json p = placementJson(e.world);
        const Json old = placements.value(e.path, Json());
        bool same = old.is_object();
        if (same)
            for (const char* k : {"origin", "x", "y", "z"})
                for (size_t i = 0; i < 3; ++i)
                    if (std::abs(old[k][i].get<double>() - p[k][i].get<double>()) > PLACEMENT_TOL) same = false;
        if (!same) moved.push_back({{"id", e.path}, {"position", p}});
    }
    if (!moved.empty()) out["instances"] = paged(Json::object(), "items", moved, 0)["items"];
    if (moved.size() > LIST_LIMIT) out["instancesTotal"] = moved.size();
    return out;
}

Json changes(const Json& before, const Json& after) {
    Json added = Json::array(), removed = Json::array(), changed = Json::array();
    std::map<std::string, Json> was;
    for (const auto& e : before.value("elements", Json::array()))
        for (const auto& f : e.value("features", Json::array())) was[e.value("id", "") + "/" + f.value("id", "")] = f;
    std::set<std::string> seen;
    for (const auto& e : after.value("elements", Json::array()))
        for (const auto& f : e.value("features", Json::array())) {
            const std::string key = e.value("id", "") + "/" + f.value("id", "");
            seen.insert(key);
            const auto it = was.find(key);
            if (it == was.end()) {
                added.push_back({{"id", f.value("id", "")}, {"name", f.value("name", "")}, {"type", f.value("type", "")}, {"element", e.value("id", "")}});
            } else if (it->second != f) {
                Json params = Json::array();
                size_t budget = 50;
                diffJson(it->second, f, "", params, budget);
                changed.push_back({{"id", f.value("id", "")}, {"name", f.value("name", "")}, {"element", e.value("id", "")}, {"params", params}});
            }
        }
    for (const auto& [key, f] : was)
        if (!seen.count(key)) removed.push_back({{"id", f.value("id", "")}, {"name", f.value("name", "")}, {"element", key.substr(0, key.find('/'))}});
    Json vars = Json::array();
    std::map<std::string, Json> v0;
    for (const auto& v : before.value("variables", Json::array())) v0[v.value("name", "")] = v;
    for (const auto& v : after.value("variables", Json::array())) {
        const auto it = v0.find(v.value("name", ""));
        if (it == v0.end()) vars.push_back({{"name", v.value("name", "")}, {"old", nullptr}, {"new", v}});
        else if (it->second != v) vars.push_back({{"name", v.value("name", "")}, {"old", it->second}, {"new", v}});
        if (it != v0.end()) v0.erase(it);
    }
    for (const auto& [n, v] : v0) vars.push_back({{"name", n}, {"old", v}, {"new", nullptr}});
    return {{"features", {{"added", added}, {"removed", removed}, {"changed", changed}}}, {"variables", {{"changed", vars}}}};
}

std::vector<std::string> changedFeatures(const Json& before, const Json& after) {
    auto featuresOf = [](const Json& doc) {
        std::map<std::string, std::string> out;
        for (const auto& e : doc.value("elements", Json::array()))
            for (const auto& f : e.value("features", Json::array())) out[f.value("id", "")] = f.dump();
        return out;
    };
    const auto a = featuresOf(before), b = featuresOf(after);
    std::vector<std::string> out;
    for (const auto& [id, d] : b)
        if (auto it = a.find(id); it == a.end() || it->second != d) out.push_back(id);
    for (const auto& [id, d] : a)
        if (!b.count(id)) out.push_back(id);
    std::sort(out.begin(), out.end());
    return out;
}

Json JournalEntry::toJson() const {
    Json j = {{"seq", seq}, {"time", time}, {"session", session}, {"client", client}, {"method", method},
              {"params", params}, {"ok", ok}, {"revision", revision}};
    if (!error.is_null()) j["error"] = error;
    if (!task.empty()) j["task"] = task;
    return j;
}

bool isCommand(const std::string& method) {
    const auto d = api_catalog::describe(method);
    return d && (*d).value("kind", "") == "command";
}

const std::vector<std::pair<std::string, std::string>>& documentEntries() {
    static const std::vector<std::pair<std::string, std::string>> e = {
        {"session.newDocument", "agent.new"}, {"session.openDocument", "agent.open"}, {"session.openRecovery", "agent.open"}};
    return e;
}

Json scriptOf(const std::vector<JournalEntry>& journal, uint64_t since) {
    Json calls = Json::array();
    for (const auto& e : journal) {
        if (e.seq < since || !e.ok) continue;
        if (e.method == "agent.batch") {
            if (e.params.value("dryRun", false)) continue;
            for (const auto& c : e.params.value("calls", Json::array()))
                if (isCommand(c.value("method", ""))) calls.push_back({{"method", c["method"]}, {"params", c.value("params", Json::object())}});
        } else if (isCommand(e.method)) {
            calls.push_back({{"method", e.method}, {"params", e.params}});
        }
    }
    return {{"construeScript", SCRIPT_VERSION}, {"calls", calls}};
}

Result<Json> scriptCalls(const Json& script) {
    auto bad = [](const std::string& detail) { return Error("AGENT_SCRIPT_FORMAT").with("detail", detail); };
    if (!script.is_object()) return bad("a script is an object");
    if (!script.contains("construeScript") || !script["construeScript"].is_number_integer() || script["construeScript"].get<int>() != SCRIPT_VERSION)
        return bad("construeScript is " + std::to_string(SCRIPT_VERSION));
    if (!script.contains("calls") || !script["calls"].is_array()) return bad("calls is an array");
    for (const auto& c : script["calls"])
        if (!c.is_object() || !c.contains("method") || !c["method"].is_string()) return bad("a call is {method, params}");
    return script["calls"];
}

const std::vector<std::string>& windowSettingEntries() {
    static const std::vector<std::string> e = {"catalogs.setLibraryDirectories", "catalogs.setLibraryLanguage", "session.setEmbedGeometryCache",
                                               "session.setRegenCacheDir"};
    return e;
}

const std::vector<std::string>& exportEntries() {
    static const std::vector<std::string> e = {"drawing.exportDrawingsDxf", "drawing.exportDrawingsPdf", "drawing.exportDrawingsSvg",
                                               "drawing.exportSheet",       "sheet.exportFlatDxf",    "exchange.exportIges",
                                               "exchange.exportMeshes",     "exchange.exportStep",       "exchange.exportStl"};
    return e;
}

}

namespace construe {

int64_t api_net::nowMs() {
    using namespace api::net::agent;
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void api_net::setInterfaceWords(std::map<std::string, std::vector<std::string>> titles) {
    using namespace api::net::agent;
    auto& w = interfaceWords();
    w.clear();
    for (const auto& [name, list] : titles)
        for (const auto& t : list) addWords(w[name], t, 3);
}

Result<Json> api_net::find(const Json& params) {
    using namespace api::net::agent;
    if (!params.contains("query") || !params["query"].is_string()) return invalid("query is a string", "/query");
    const auto offset = count(params, "offset", 0);
    if (!offset) return offset.error();
    const auto limit0 = count(params, "limit", FIND_LIMIT);
    if (!limit0) return limit0.error();
    const size_t limit = std::clamp<size_t>(*limit0, 1, LIST_LIMIT);
    const std::string area = params.value("area", std::string());
    std::vector<QueryWord> query;
    for (const auto& w : words(params["query"].get<std::string>())) {
        const std::string st = stem(w);
        query.push_back({w, st, codePoints(st).size()});
    }
    struct Hit {
        size_t matched;
        int score;
        Json entry;
        std::string name, area;
    };
    std::vector<Hit> hits;
    std::set<std::string> knownAreas;
    const auto& ui = interfaceWords();
    for (const auto& e : searchables()) {
        knownAreas.insert(e.area);
        if (!area.empty() && e.area != area) continue;
        const auto uiw = ui.find(e.name);
        std::vector<int> kindScore(e.kinds.size(), 0);
        size_t matched = 0;
        int score = 0;
        for (const auto& w : query) {
            int b = best(e.words, w);
            if (uiw != ui.end()) b = std::max(b, best(uiw->second, w));
            for (size_t k = 0; k < e.kinds.size(); ++k) {
                const int s = best(e.kinds[k].second, w);
                kindScore[k] += s;
                b = std::max(b, s);
            }
            if (b > 0) ++matched, score += b;
        }
        if (matched == 0) continue;
        Json entry = {{"name", e.name}, {"kind", e.kind}, {"params", e.params}, {"description", e.firstLine}};
        const auto top = std::max_element(kindScore.begin(), kindScore.end());
        if (top != kindScore.end() && *top > 0) entry["definition"] = e.kinds[size_t(top - kindScore.begin())].first;
        hits.push_back({matched, score, std::move(entry), e.name, e.area});
    }
    if (!area.empty() && !knownAreas.count(area))
        return Error("API_INVALID_PARAMS").with("detail", "no such area").with("allowed", std::vector<std::string>(knownAreas.begin(), knownAreas.end()));
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (a.matched != b.matched) return a.matched > b.matched;
        return a.score != b.score ? a.score > b.score : a.name < b.name;
    });
    Json list = Json::array();
    for (const auto& h : hits) list.push_back(h.entry);
    if (hits.size() <= limit || !area.empty()) return paged(Json::object(), "entries", list, *offset, limit);
    std::map<std::string, size_t> byArea;
    for (const auto& h : hits) ++byArea[h.area];
    std::vector<std::pair<std::string, size_t>> sorted(byArea.begin(), byArea.end());
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    Json areasJson = Json::array();
    for (size_t i = 0; i < sorted.size() && i < LIST_LIMIT; ++i) areasJson.push_back({{"area", sorted[i].first}, {"count", sorted[i].second}});
    Json entries = Json::array();
    for (size_t i = 0; i < limit && hits[i].matched > hits[limit].matched; ++i) entries.push_back(hits[i].entry);
    Json out = {{"entries", entries}, {"total", hits.size()}, {"areas", areasJson}, {"truncated", true}};
    if (sorted.size() > LIST_LIMIT) out["areasTotal"] = sorted.size();
    return out;
}

std::string api_net::errorHint(const std::string& code) {
    using namespace api::net::agent;
    static const std::map<std::string, std::string> hints = {
        {"API_INVALID_ITEMS",
         "In a sketch one point for both ends of one curve, a text anchor or a spline pole shared with another curve is an error: give the curve its own points."},
        {"EXPR_DIMENSION",
         "A sketch dimension named in an expression is a plain number in the units of the document: write Length + 5, not Length + 5 mm."},
    };
    const auto it = hints.find(code);
    return it == hints.end() ? std::string() : it->second;
}

Json api_net::metrics(api::Session& s) {
    using namespace api::net::agent;
    Json out = {{"revision", api::core(s).revision()}, {"bodies", 0}, {"volume", 0.0}, {"bbox", nullptr}, {"features", 0}};
    if (auto sh = shown(s)) {
        BBox3 box;
        double volume = 0;
        for (const auto& info : sh->infos) {
            volume += info.volume;
            if (!info.bbox.isEmpty()) box.extend(info.bbox);
        }
        out["bodies"] = sh->infos.size();
        out["volume"] = volume;
        out["bbox"] = bboxJson(box);
    }
    const Json doc = documentJson(s);
    if (const Json* el = activeElementOf(doc, api::core(s).activeElement())) out["features"] = el->value("features", Json::array()).size();
    return out;
}

std::vector<std::string> api_net::requests() {
    using namespace api::net::agent;
    static const std::vector<std::string> r = {"agent.batch",  "agent.changes", "agent.close",    "agent.describe", "agent.dismiss",
                                               "agent.documents", "agent.find", "agent.help",     "agent.job",      "agent.journal",
                                               "agent.more",   "agent.new",     "agent.open",     "agent.pick",     "agent.render",
                                               "agent.save",   "agent.script",  "agent.task",     "agent.topology", "agent.tree",
                                               "agent.window"};
    return r;
}

std::optional<std::string> api_net::absolutePath(const std::string& path, const std::string& documentFolder) {
    using namespace api::net::agent;
    namespace fs = std::filesystem;
    fs::path p = u8path(path);
    if (!p.is_absolute()) {
        if (documentFolder.empty()) return std::nullopt;
        p = u8path(documentFolder) / p;
    }
    std::error_code ec;
    fs::path c = fs::weakly_canonical(p, ec);
    if (ec) c = p.lexically_normal();
    std::string out = u8str(c);
    while (out.size() > 1 && out.back() == '/' && !(out.size() == 3 && out[1] == ':')) out.pop_back();
    return out;
}

}
