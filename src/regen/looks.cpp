// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/looks.h"

#include "appearance/library.h"
#include "regen/naming.h"

#include <algorithm>

namespace construe::regen {

namespace {

std::optional<appearance::Appearance> parsed(const Json& j) {
    auto r = appearance::fromJson(j);
    if (!r) return std::nullopt;
    return *r;
}

std::optional<appearance::Appearance> parsed(const std::optional<Json>& j) {
    if (!j) return std::nullopt;
    return parsed(*j);
}

std::optional<appearance::Rgb> parsedColor(const std::optional<std::string>& c) {
    if (!c) return std::nullopt;
    return appearance::parseHexColor(*c);
}

const doc::Document* entryDocument(const doc::Document& d, const LinkMap* links, const InstanceEntry& e) {
    if (e.file.empty()) return &d;
    if (links)
        if (auto it = links->find(e.file); it != links->end() && it->second.doc) return static_cast<const doc::Document*>(it->second.doc);
    if (doc::isLibraryRef(e.file))
        if (const doc::LibraryPart* lp = d.libraryPart(doc::libraryRefId(e.file))) return lp->document.get();
    return nullptr;
}

const doc::Instance* instanceIn(const doc::Element& el, const std::string& id) {
    for (const auto& in : el.instances())
        if (in.id() == id) return &in;
    return nullptr;
}

}

const doc::Element* entryPart(const doc::Document& d, const LinkMap* links, const InstanceEntry& e, const doc::Document** partDoc) {
    const doc::Document* ed = entryDocument(d, links, e);
    if (partDoc) *partDoc = ed;
    if (!ed) return nullptr;
    const int i = ed->elementIndex(e.element);
    return i < 0 ? nullptr : &ed->elements()[size_t(i)];
}

InstanceLook instanceLook(const doc::Document& d, const AssemblyState& a, const LinkMap* links, const InstanceEntry& e0) {
    const InstanceEntry* e = &e0;
    for (int guard = 0; guard < 64 && !e->copyOf.empty(); ++guard) {
        const InstanceEntry* src = a.find(e->copyOf);
        if (!src) break;
        e = src;
    }
    struct Step {
        const InstanceEntry* entry;
        const doc::Element* assembly;
        const doc::Document* doc;
    };
    std::vector<Step> chain;
    const doc::Element* holder = &d.active();
    const doc::Document* holderDoc = &d;
    for (size_t p = 0;;) {
        const size_t q = e->path.find('/', p);
        const InstanceEntry* x = a.find(e->path.substr(0, q));
        if (!x) break;
        chain.push_back({x, holder, holderDoc});
        if (q == std::string::npos) break;
        const doc::Document* nd = nullptr;
        holder = entryPart(d, links, *x, &nd);
        if (!holder || !nd) break;
        holderDoc = nd;
        p = q + 1;
    }
    if (chain.empty() || chain.back().entry != e) return {};
    for (size_t j = 0; j < chain.size(); ++j) {
        if (!chain[j].assembly) continue;
        for (size_t len = 2; j + len <= chain.size(); ++len) {
            std::vector<std::string> path;
            for (size_t i = j; i < j + len; ++i) path.push_back(chain[i].entry->instance);
            for (const auto& [p, ap] : chain[j].assembly->instanceAppearances())
                if (p == path)
                    if (auto r = appearance::fromJson(ap)) return {*r, chain[j].doc};
        }
    }
    for (const auto& s : chain) {
        if (!s.assembly) continue;
        const doc::Instance* in = instanceIn(*s.assembly, s.entry->instance);
        if (!in) continue;
        if (auto ap = parsed(in->appearance())) return {*ap, s.doc};
        if (auto c = parsedColor(in->color())) return {appearance::colorAppearance(*c), s.doc};
    }
    return {};
}

appearance::BodyLook bodyLook(const doc::Element& el, const PartState& st, size_t bi, const appearance::Appearance* instance) {
    appearance::BodyLook out;
    if (bi >= st.bodies.size()) return out;
    out.bodyId = st.bodies[bi].id;
    const auto part = parsed(el.appearance());
    std::optional<appearance::Appearance> material, body;
    std::optional<appearance::Rgb> materialColor;
    if (el.material()) {
        if (el.material()->contains("appearance")) material = parsed((*el.material())["appearance"]);
        if (el.material()->contains("color")) materialColor = parsedColor((*el.material())["color"].get<std::string>());
    }
    for (const auto& [name, ap] : el.bodyAppearances())
        if (name == out.bodyId) body = parsed(ap);
    appearance::PartLevels lv;
    lv.body = body ? &*body : nullptr;
    lv.part = part ? &*part : nullptr;
    lv.partColor = parsedColor(el.color());
    lv.material = material ? &*material : nullptr;
    lv.materialColor = materialColor;
    const auto base = appearance::resolve(instance, std::nullopt, lv);
    out.body = base.appearance;
    out.level = base.level;
    std::map<int, std::pair<std::optional<appearance::Appearance>, std::optional<appearance::Rgb>>> faces;
    const auto collect = [&](const std::string& face, auto&& set) {
        const auto rr = naming::resolve(face, naming::EntityKind::Face, st.names);
        if (naming::refFate(rr, true) != naming::RefFate::Resolved) return;
        for (const auto& en : rr.entities) {
            const auto& fe = st.names.faces.at(en.index);
            if (size_t(fe.body) == bi) set(faces[fe.face], fe.full);
        }
    };
    std::map<int, std::string> full;
    for (const auto& [face, c] : el.faceColors())
        collect(face, [&](auto& slot, const std::string& f) {
            slot.second = parsedColor(c);
            (void)f;
        });
    for (const auto& [face, ap] : el.faceAppearances())
        collect(face, [&](auto& slot, const std::string&) { slot.first = parsed(ap); });
    for (const auto& fe : st.names.faces)
        if (size_t(fe.body) == bi && faces.count(fe.face)) full[fe.face] = fe.full;
    for (const auto& [idx, lvls] : faces) {
        appearance::PartLevels fl = lv;
        fl.face = lvls.first ? &*lvls.first : nullptr;
        fl.faceColor = lvls.second;
        const auto r = appearance::resolve(instance, std::nullopt, fl);
        if (appearance::sameAppearance(r.appearance, out.body)) continue;
        const std::string& name = full[idx];
        out.faces[name] = r.appearance;
        out.faceNames[idx] = name;
    }
    return out;
}

void addLookImages(appearance::Looks& out, const doc::Document& d, const appearance::Appearance& a) {
    for (const std::string* ref : {&a.baseTexture, &a.normalMap, &a.roughnessMap}) {
        if (ref->empty() || out.images.count(*ref)) continue;
        if (ref->rfind("lib:", 0) == 0) {
            if (auto im = appearance::libraryImage(ref->substr(4))) out.images[*ref] = im;
            continue;
        }
        for (const auto& im : d.images())
            if (im.id == *ref) {
                if (auto dec = appearance::decodePng(im.data)) out.images[*ref] = std::make_shared<const appearance::Image>(std::move(*dec));
                break;
            }
    }
}

namespace {

void addBodyImages(appearance::Looks& out, const doc::Document& d, const appearance::BodyLook& b) {
    addLookImages(out, d, b.body);
    for (const auto& [_, a] : b.faces) addLookImages(out, d, a);
}

}

std::shared_ptr<const appearance::Looks> partLooks(const doc::Document& d, const doc::Element& el, const PartState& st) {
    auto out = std::make_shared<appearance::Looks>();
    for (size_t bi = 0; bi < st.bodies.size(); ++bi) {
        out->bodies.push_back(bodyLook(el, st, bi, nullptr));
        addBodyImages(*out, d, out->bodies.back());
    }
    return out;
}

void appendEntryLooks(appearance::Looks& out, const doc::Document& d, const AssemblyState& a, const LinkMap* links,
                      const InstanceEntry& e, const Motion3& world) {
    if (!e.state) return;
    const InstanceLook il = instanceLook(d, a, links, e);
    const doc::Document* pd = nullptr;
    const doc::Element* part = entryPart(d, links, e, &pd);
    const doc::Element empty;
    for (size_t bi = 0; bi < e.state->bodies.size(); ++bi) {
        appearance::BodyLook b = bodyLook(part ? *part : empty, *e.state, bi, il.appearance ? &*il.appearance : nullptr);
        b.bodyId = e.path + "/" + b.bodyId;
        b.linear = world.R.transpose();
        b.shift = -(world.R.transpose() * world.t);
        if (pd) addBodyImages(out, *pd, b);
        if (il.doc && il.appearance) addLookImages(out, *il.doc, *il.appearance);
        out.bodies.push_back(std::move(b));
    }
}

std::string looksKey(const appearance::Looks& l) {
    std::string k;
    for (const auto& b : l.bodies) {
        k += b.bodyId + "=" + appearance::canonical(b.body);
        for (const auto& [i, n] : b.faceNames) k += "|" + std::to_string(i) + ":" + appearance::canonical(b.faceAppearance(i));
        k += ";";
    }
    for (const auto& [id, im] : l.images) k += id + (im ? "+" : "-");
    return k;
}

}
