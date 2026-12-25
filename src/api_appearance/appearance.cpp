// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_appearance/appearance.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "appearance/appearance.h"
#include "appearance/library.h"
#include "appearance/png.h"
#include "appearance/shading.h"
#include "base_geom/math.h"
#include "base_ids/hash.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "io_mesh/png_encode.h"
#include "kernel/kernel_measure.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/part_queries.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <set>

namespace construe::api_appearance {

using namespace construe::api;

namespace {

inline constexpr const char* THEME = "api_appearance";

struct PendingImages : ThemeData {
    std::map<std::string, doc::DocImage> images;
};

std::map<std::string, doc::DocImage>& pendingOf(Session& s) {
    return static_cast<PendingImages&>(ThemeHost(s).themeData(THEME, [] { return std::make_unique<PendingImages>(); })).images;
}

regen::AssemblyPtr publishedAssembly(const ThemeHost& h, const doc::Document& d) {
    if (!d.active().isAssembly()) return nullptr;
    const auto r = h.result();
    return r ? r->assembly : nullptr;
}

regen::StatePtr elementState(ThemeHost& h, const doc::Document& d, const std::string& id) {
    doc::Document pd = d;
    pd.activeElement() = id;
    auto r = h.elementResult(pd);
    if (!r || !*r) return nullptr;
    return (*r)->final;
}

Error badTarget(const std::string& name) { return Error("APPEARANCE_BAD_TARGET").with("name", name); }

std::string joinPath(const std::vector<std::string>& p) {
    std::string s;
    for (const auto& x : p) s += (s.empty() ? "" : "/") + x;
    return s;
}

void forEachSlot(doc::Document& d, const std::function<void(Json&)>& fn) {
    for (auto& e : d.elements()) {
        if (e.appearance()) fn(*e.appearance());
        for (auto& [_, a] : e.bodyAppearances()) fn(a);
        for (auto& [_, a] : e.faceAppearances()) fn(a);
        if (e.material() && e.material()->contains("appearance")) fn((*e.material())["appearance"]);
        for (auto& in : e.instances())
            if (in.appearance()) fn(*in.appearance());
        for (auto& [_, a] : e.instanceAppearances()) fn(a);
    }
}

std::vector<std::string> imageRefs(const appearance::Appearance& a) {
    std::vector<std::string> out;
    for (const std::string* r : {&a.baseTexture, &a.normalMap, &a.roughnessMap})
        if (!r->empty() && r->rfind("lib:", 0) != 0) out.push_back(*r);
    return out;
}

BBox3 statesBox(const kernel::Kernel& k, const regen::PartState& st, const std::string& body) {
    BBox3 box;
    for (const auto& b : st.bodies)
        if (body.empty() || b.id == body) box.extend(kernel::measure(k).bbox(b.shape));
    return box;
}

std::string faceBody(const regen::PartState& st, const std::string& face) {
    const auto rr = naming::resolve(face, naming::EntityKind::Face, st.names);
    if (naming::refFate(rr, true) != naming::RefFate::Resolved || rr.entities.empty()) return {};
    return st.bodies.at(size_t(st.names.faces.at(rr.entities.front().index).body)).id;
}

std::optional<appearance::Appearance> parsedOpt(const Json& j) {
    auto r = appearance::fromJson(j);
    if (!r) return std::nullopt;
    return *r;
}

std::optional<appearance::Appearance> parsedOpt(const std::optional<Json>& j) {
    if (!j) return std::nullopt;
    return parsedOpt(*j);
}

}

Result<AppearanceTarget> AppearanceTarget::fromJson(const Json& j) {
    if (!j.is_object()) return badArg("target");
    AppearanceTarget t;
    for (auto it = j.begin(); it != j.end(); ++it) {
        const std::string k = it.key();
        if (k == "path") {
            if (!it->is_array() || it->size() < 2) return badArg("target.path");
            for (const auto& x : *it) {
                if (!x.is_string()) return badArg("target.path");
                t.path.push_back(x.get<std::string>());
            }
        } else if (k == "element" || k == "body" || k == "face" || k == "instance") {
            if (!it->is_string()) return badArg("target." + k);
            (k == "element" ? t.element : k == "body" ? t.body : k == "face" ? t.face : t.instance) = it->get<std::string>();
        } else {
            return badArg("target." + k);
        }
    }
    return t;
}

Result<std::string> Appearance::addImage(const std::string& bytes, const std::string& mime, const std::string& name,
                                            const std::string& source, const std::string& license, const std::string& role) {
    if (mime != "image/png") return badArg("mime");
    if (role != "color" && role != "normal" && role != "roughness" && role != "gloss") return badArg("role");
    auto img = appearance::decodePng(bytes);
    if (!img) return img.error();
    const int side = std::max(img->width, img->height);
    if (side > appearance::IMAGE_MAX_SIDE)
        return Error("APPEARANCE_IMAGE_LIMIT").with("name", std::string("IMAGE_MAX_SIDE")).with("actual", double(side)).with("limit", double(appearance::IMAGE_MAX_SIDE));
    std::string data = bytes;
    if (role == "gloss") {
        for (size_t i = 0; i + 3 < img->rgba.size(); i += 4)
            for (size_t c = 0; c < 3; ++c) img->rgba[i + c] = uint8_t(255 - img->rgba[i + c]);
        data = exchange::encodePng(img->width, img->height, img->rgba);
    }
    if (data.size() > appearance::IMAGE_MAX_BYTES)
        return Error("APPEARANCE_IMAGE_LIMIT").with("name", std::string("IMAGE_MAX_BYTES")).with("actual", double(data.size())).with("limit", double(appearance::IMAGE_MAX_BYTES));
    const std::string id = sha256Hex(data).substr(0, 16);
    const auto held = ThemeHost(*s_).document();
    const doc::Document& d = *held;
    auto& pending = pendingOf(*s_);
    if (std::any_of(d.images().begin(), d.images().end(), [&](const doc::DocImage& x) { return x.id == id; }) || pending.count(id)) return id;
    size_t count = 1, total = data.size();
    for (const auto& x : d.images()) ++count, total += x.data.size();
    for (const auto& [_, x] : pending) ++count, total += x.data.size();
    if (count > appearance::IMAGES_MAX_COUNT)
        return Error("APPEARANCE_IMAGE_LIMIT").with("name", std::string("IMAGES_MAX_COUNT")).with("actual", double(count)).with("limit", double(appearance::IMAGES_MAX_COUNT));
    if (total > appearance::IMAGES_MAX_TOTAL_BYTES)
        return Error("APPEARANCE_IMAGE_LIMIT").with("name", std::string("IMAGES_MAX_TOTAL_BYTES")).with("actual", double(total)).with("limit", double(appearance::IMAGES_MAX_TOTAL_BYTES));
    doc::DocImage im;
    im.id = id;
    im.data = std::move(data);
    im.width = img->width, im.height = img->height;
    im.name = name, im.source = source, im.license = license;
    pending[id] = std::move(im);
    return id;
}

namespace {

Status takeImages(doc::Document& nd, std::map<std::string, doc::DocImage>& pending, const appearance::Appearance& a) {
    for (const auto& id : imageRefs(a)) {
        if (std::any_of(nd.images().begin(), nd.images().end(), [&](const doc::DocImage& x) { return x.id == id; })) continue;
        auto it = pending.find(id);
        if (it == pending.end()) return Error("DOC_SCHEMA").with("name", std::string("image")).with("detail", std::string("no such image"));
        nd.images().push_back(it->second);
    }
    std::sort(nd.images().begin(), nd.images().end(), [](const doc::DocImage& x, const doc::DocImage& y) { return x.id < y.id; });
    return okStatus();
}

Result<appearance::Appearance> withBinding(Json j, const BBox3& box) {
    if (!j.is_object()) return badArg("appearance");
    const bool partial = j.contains("projection") && j["projection"].is_object() && !j["projection"].contains("origin");
    if (!j.contains("projection") || partial) {
        appearance::Projection::Kind kind = appearance::Projection::Kind::Box;
        double scale = appearance::TEXTURE_DEFAULT_SCALE_MM;
        if (j.contains("library") && j["library"].is_object() && j["library"].contains("id") && j["library"]["id"].is_string())
            if (const auto* le = appearance::libraryEntry(j["library"]["id"].get<std::string>())) kind = le->kind, scale = le->scale;
        Json given = partial ? j["projection"] : Json::object();
        if (given.contains("kind")) {
            if (!given["kind"].is_string() || !appearance::kindFromName(given["kind"].get<std::string>()))
                return Error("DOC_SCHEMA")
                    .with("name", std::string("kind"))
                    .with("detail", std::string("unknown projection kind"))
                    .with("path", std::string("/appearance/projection/kind"));
            kind = *appearance::kindFromName(given["kind"].get<std::string>());
        }
        if (given.contains("scale") && given["scale"].is_number() && given["scale"].get<double>() > 0) scale = given["scale"].get<double>();
        appearance::Appearance probe;
        probe.projection = appearance::initialBinding(kind, box, scale);
        Json p = appearance::toJson(probe)["projection"];
        for (const char* k : {"rotation", "offset"})
            if (given.contains(k)) p[k] = given[k];
        j["projection"] = p;
    }
    return appearance::fromJson(j, "/appearance");
}

}

Status Appearance::setAppearance(const AppearanceTarget& t, const Json& appearanceJson) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    const auto held = h.document();
    doc::Document nd = *held;
    const bool onInstance = !t.instance.empty() || !t.path.empty();
    BBox3 box;
    std::optional<Json>* slot = nullptr;
    std::vector<std::pair<std::string, Json>>* keyed = nullptr;
    std::string key;
    std::vector<std::pair<std::vector<std::string>, Json>>* paths = nullptr;
    if (onInstance) {
        if (!nd.active().isAssembly()) return badTarget("instance");
        const auto a = publishedAssembly(h, *held);
        const std::string path = t.path.empty() ? t.instance : joinPath(t.path);
        const regen::InstanceEntry* e = a ? a->find(path) : nullptr;
        if (!t.path.empty() && !e) return badTarget("path");
        if (e && e->state) box = statesBox(h.kernel(), *e->state, {});
        if (!t.path.empty()) {
            paths = &nd.active().instanceAppearances();
        } else {
            doc::Instance* in = nullptr;
            for (auto& x : nd.active().instances())
                if (x.id() == t.instance) in = &x;
            if (!in) return badTarget("instance");
            slot = &in->appearance();
        }
    } else {
        const std::string id = t.element.empty() ? nd.active().id() : t.element;
        const int ei = nd.elementIndex(id);
        if (ei < 0) return badTarget("element");
        doc::Element& el = nd.elements()[size_t(ei)];
        if (el.kind() != "part" && !el.isBody()) return badTarget("element");
        const regen::StatePtr st = elementState(h, *held, el.id());
        const regen::PartState* ps = st.get();
        if (!t.face.empty()) {
            auto pn = naming::parse(t.face);
            if (!pn || pn->kind != naming::EntityKind::Face) return badTarget("face");
            if (ps) box = statesBox(h.kernel(), *ps, faceBody(*ps, t.face));
            keyed = &el.faceAppearances(), key = t.face;
        } else if (!t.body.empty()) {
            if (ps && std::none_of(ps->bodies.begin(), ps->bodies.end(), [&](const regen::Body& b) { return b.id == t.body; }))
                return badTarget("body");
            if (ps) box = statesBox(h.kernel(), *ps, t.body);
            keyed = &el.bodyAppearances(), key = t.body;
        } else {
            if (ps) box = statesBox(h.kernel(), *ps, {});
            slot = &el.appearance();
        }
    }
    std::optional<Json> value;
    if (!appearanceJson.is_null()) {
        auto a = withBinding(appearanceJson, box);
        if (!a) return a.error();
        if (auto s = takeImages(nd, pendingOf(*s_), *a); !s) return s;
        value = appearance::toJson(*a);
    }
    bool changed = false;
    if (slot) {
        changed = *slot != value;
        *slot = value;
    } else if (keyed) {
        const auto old = std::find_if(keyed->begin(), keyed->end(), [&](const auto& p) { return p.first == key; });
        changed = value ? (old == keyed->end() || old->second != *value) : old != keyed->end();
        std::erase_if(*keyed, [&](const auto& p) { return p.first == key; });
        if (value) keyed->push_back({key, *value});
        std::stable_sort(keyed->begin(), keyed->end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    } else if (paths) {
        const auto old = std::find_if(paths->begin(), paths->end(), [&](const auto& p) { return p.first == t.path; });
        changed = value ? (old == paths->end() || old->second != *value) : old != paths->end();
        std::erase_if(*paths, [&](const auto& p) { return p.first == t.path; });
        if (value) paths->push_back({t.path, *value});
        std::stable_sort(paths->begin(), paths->end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    }
    if (!changed) return okStatus();
    return h.commit(std::move(nd), "undo.appearance");
}

Status Appearance::replaceAppearance(const Json& oldJson, const Json& newJson) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    auto oldA = appearance::fromJson(oldJson, "/oldAppearance");
    if (!oldA) return oldA.error();
    doc::Document nd = *h.document();
    const std::string oldKey = appearance::canonical(*oldA);
    const bool ownBinding = newJson.is_object() && newJson.contains("projection");
    std::optional<appearance::Appearance> fixedNew;
    if (ownBinding) {
        auto n = appearance::fromJson(newJson, "/newAppearance");
        if (!n) return n.error();
        fixedNew = *n;
    } else {
        Json probe = newJson;
        if (!probe.is_object()) return badArg("newAppearance");
        probe["projection"] = appearance::toJson(*oldA)["projection"];
        if (auto n = appearance::fromJson(probe, "/newAppearance"); !n) return n.error();
    }
    int places = 0;
    Status bad = okStatus();
    forEachSlot(nd, [&](Json& slot) {
        if (!bad) return;
        auto cur = appearance::fromJson(slot);
        if (!cur || appearance::canonical(*cur) != oldKey) return;
        appearance::Appearance next;
        if (fixedNew) {
            next = *fixedNew;
        } else {
            Json probe = newJson;
            probe["projection"] = appearance::toJson(*cur)["projection"];
            next = *appearance::fromJson(probe);
        }
        slot = appearance::toJson(next);
        ++places;
    });
    if (places == 0) return okStatus();
    if (fixedNew) {
        if (auto s = takeImages(nd, pendingOf(*s_), *fixedNew); !s) return s;
    } else {
        Json probe = newJson;
        probe["projection"] = appearance::toJson(*oldA)["projection"];
        if (auto s = takeImages(nd, pendingOf(*s_), *appearance::fromJson(probe)); !s) return s;
    }
    return h.commit(std::move(nd), "undo.appearanceReplace");
}

std::vector<LibraryAppearance> Appearance::appearanceLibrary(const std::string& language) {
    std::vector<LibraryAppearance> out;
    for (const auto& e : appearance::libraryEntries()) {
        LibraryAppearance la;
        la.id = e.id;
        la.version = e.version;
        la.name = language == "ru" ? e.nameRu : e.nameEn;
        la.category = e.category;
        const double R = 25;
        const appearance::Appearance a = appearance::fromLibrary(e, BBox3(Point3(-R, -R, -R), Point3(R, R, R)));
        Json j = appearance::toJson(a);
        j.erase("projection");
        la.appearance = j;
        appearance::Looks looks;
        for (const std::string* r : {&a.baseTexture, &a.normalMap, &a.roughnessMap})
            if (r->rfind("lib:", 0) == 0)
                if (auto im = appearance::libraryImage(r->substr(4))) looks.images[*r] = im;
        const appearance::Textures tx = looks.textures(a);
        const int N = APPEARANCE_PREVIEW_SIDE;
        std::vector<uint8_t> rgba(size_t(N) * size_t(N) * 4, 0);
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                const double sx = (x + 0.5) / N * 2 - 1, sy = 1 - (y + 0.5) / N * 2;
                const double r2 = sx * sx + sy * sy;
                if (r2 > 1) continue;
                const Vec3 n(sx, sy, std::sqrt(1 - r2));
                appearance::ShadeInput in;
                in.appearance = &a;
                in.textures = &tx;
                in.p = R * n;
                in.n = n;
                in.view = Vec3::UnitZ();
                in.mmPerPixel = 2 * R / N;
                const auto c = appearance::shade(in);
                uint8_t* px = &rgba[(size_t(y) * size_t(N) + size_t(x)) * 4];
                for (int ch = 0; ch < 3; ++ch) px[ch] = uint8_t(std::lround(std::clamp(c[size_t(ch)], 0.0, 1.0) * 255));
                px[3] = 255;
            }
        la.preview = exchange::encodePng(N, N, rgba);
        out.push_back(std::move(la));
    }
    return out;
}

std::vector<PaletteEntry> Appearance::documentAppearances() const {
    std::vector<PaletteEntry> out;
    std::map<std::string, size_t> at;
    const auto held = ThemeHost(*s_).document();
    doc::forEachAppearance(*held, [&](const Json& j, const std::string&) {
        auto a = appearance::fromJson(j);
        if (!a) return;
        const std::string key = appearance::canonical(*a);
        auto it = at.find(key);
        if (it == at.end()) {
            at[key] = out.size();
            out.push_back({appearance::toJson(*a), 1});
        } else {
            ++out[it->second].places;
        }
    });
    return out;
}

Result<AppearanceSource> Appearance::appearanceSource(const AppearanceTarget& t) const {
    ThemeHost h(*s_);
    const auto held = h.document();
    const doc::Document& d = *held;
    const auto result = [](const appearance::Resolved& r) {
        return AppearanceSource{appearance::levelName(r.level), appearance::toJson(r.appearance)};
    };
    if (!t.instance.empty() || !t.path.empty()) {
        if (!d.active().isAssembly()) return badTarget("instance");
        const auto a = publishedAssembly(h, d);
        const regen::InstanceEntry* e = a ? a->find(t.path.empty() ? t.instance : joinPath(t.path)) : nullptr;
        if (!e) return badTarget(t.path.empty() ? "instance" : "path");
        const regen::InstanceLook il = regen::instanceLook(d, *a, &h.links(), *e);
        if (il.appearance) return AppearanceSource{"instance", appearance::toJson(*il.appearance)};
        const doc::Document* pd = nullptr;
        const doc::Element* part = regen::entryPart(d, &h.links(), *e, &pd);
        appearance::PartLevels lv;
        const auto pa = part ? parsedOpt(part->appearance()) : std::nullopt;
        std::optional<appearance::Appearance> ma;
        if (part) {
            lv.part = pa ? &*pa : nullptr;
            if (part->color()) lv.partColor = appearance::parseHexColor(*part->color());
            if (part->material() && part->material()->contains("appearance")) ma = parsedOpt((*part->material())["appearance"]);
            if (part->material() && part->material()->contains("color"))
                lv.materialColor = appearance::parseHexColor((*part->material())["color"].get<std::string>());
            lv.material = ma ? &*ma : nullptr;
        }
        return result(appearance::resolve(nullptr, std::nullopt, lv));
    }
    const std::string id = t.element.empty() ? d.active().id() : t.element;
    const int ei = d.elementIndex(id);
    if (ei < 0) return badTarget("element");
    const doc::Element& el = d.elements()[size_t(ei)];
    if (el.kind() != "part" && !el.isBody()) return badTarget("element");
    appearance::PartLevels lv;
    const auto pa = parsedOpt(el.appearance());
    std::optional<appearance::Appearance> ma, ba, fa;
    lv.part = pa ? &*pa : nullptr;
    if (el.color()) lv.partColor = appearance::parseHexColor(*el.color());
    if (el.material() && el.material()->contains("appearance")) ma = parsedOpt((*el.material())["appearance"]);
    if (el.material() && el.material()->contains("color")) lv.materialColor = appearance::parseHexColor((*el.material())["color"].get<std::string>());
    lv.material = ma ? &*ma : nullptr;
    std::string body = t.body;
    if (!t.face.empty()) {
        for (const auto& [f, a] : el.faceAppearances())
            if (f == t.face) fa = parsedOpt(a);
        for (const auto& [f, c] : el.faceColors())
            if (f == t.face) lv.faceColor = appearance::parseHexColor(c);
        lv.face = fa ? &*fa : nullptr;
        if (body.empty())
            if (const regen::StatePtr st = elementState(h, d, el.id())) body = faceBody(*st, t.face);
    }
    if (!body.empty())
        for (const auto& [b, a] : el.bodyAppearances())
            if (b == body) ba = parsedOpt(a);
    lv.body = ba ? &*ba : nullptr;
    return result(appearance::resolve(nullptr, std::nullopt, lv));
}

Result<std::shared_ptr<const appearance::Looks>> Appearance::resolvedAppearances(const StateRef& ref) const {
    ThemeHost h(*s_);
    const auto held = h.document();
    const doc::Document& d = *held;
    if (d.active().isAssembly()) {
        const auto a = publishedAssembly(h, d);
        if (!a) return Error("API_STATE_UNAVAILABLE");
        auto out = std::make_shared<appearance::Looks>();
        for (const auto& e : a->instances) {
            if (!e.state || e.suppressed || e.error) continue;
            regen::appendEntryLooks(*out, d, *a, &h.links(), e, e.world);
        }
        return std::shared_ptr<const appearance::Looks>(out);
    }
    auto st = h.state(ref);
    if (!st) return st.error();
    if (!*st) return Error("API_STATE_UNAVAILABLE");
    return regen::partLooks(d, d.active(), **st);
}

std::vector<Error> Appearance::appearanceWarnings() const {
    std::vector<Error> out;
    std::set<std::string> seen;
    const auto held = ThemeHost(*s_).document();
    const doc::Document& d = *held;
    doc::forEachAppearance(d, [&](const Json& j, const std::string&) {
        auto a = appearance::fromJson(j);
        if (!a) return;
        if (appearance::libraryChanged(*a) && seen.insert("lib:" + a->library->id).second)
            out.push_back(Error("APPEARANCE_LIBRARY_CHANGED").with("id", a->library->id).with("version", double(a->library->version)));
    });
    for (const auto& im : d.images())
        if (auto r = appearance::decodePng(im.data); !r && seen.insert("img:" + im.id).second) {
            Error e("APPEARANCE_IMAGE_FORMAT");
            const std::string* detail = r.error().stringParam("detail");
            e.with("detail", detail ? *detail : im.id);
            out.push_back(e);
        }
    return out;
}

Appearance::Appearance(Session& s) : s_(&s) {}

Appearance of(Session& s) {
    return Appearance(s);
}

const Appearance of(const Session& s) {
    return Appearance(const_cast<Session&>(s));
}

}
