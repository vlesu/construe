// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/traverse.h"
#include "doc/document.h"
#include "sketch/data.h"
#include "font/font.h"

#include <cctype>
#include <type_traits>

namespace construe::doc {

namespace {

template <class J, class Fn>
void walkImpl(J& j, const KeyFilter& skip, const Fn& fn, const std::string& key) {
    if (j.is_string()) {
        if (skip && skip(key)) return;
        fn(j.template get_ref<std::conditional_t<std::is_const_v<J>, const std::string&, std::string&>>(), key);
    } else if (j.is_object()) {
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (skip && skip(it.key()) && !it.value().is_string()) continue;
            walkImpl(it.value(), skip, fn, it.key());
        }
    } else if (j.is_array()) {
        for (auto& x : j) walkImpl(x, skip, fn, key);
    }
}

template <class E, class Ref, class Fn>
void objectRefsImpl(E& e, const Fn& fn) {
    for (auto& in : e.instances()) fn(Ref{in.refFile(), in.refElement(), true});
    for (auto& sh : e.sheets())
        for (auto& v : sh.views())
            if (v.kind() == "base") fn(Ref{v.refFile(), v.refElement(), false});
}

}

void walkStrings(Json& j, const KeyFilter& skip, const std::function<void(std::string&, const std::string&)>& fn,
                 const std::string& rootKey) {
    walkImpl(j, skip, fn, rootKey);
}

void forEachString(const Json& j, const KeyFilter& skip, const std::function<void(const std::string&, const std::string&)>& fn,
                   const std::string& rootKey) {
    walkImpl(j, skip, fn, rootKey);
}

bool isIdentifierChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

void identifierWords(const std::string& text, const std::function<void(const std::string&, size_t)>& fn) {
    size_t i = 0;
    while (i < text.size()) {
        if (!isIdentifierChar(text[i])) {
            ++i;
            continue;
        }
        size_t k = i;
        while (k < text.size() && isIdentifierChar(text[k])) ++k;
        fn(text.substr(i, k - i), i);
        i = k;
    }
}

void forEachObjectRef(Element& e, const std::function<void(const ObjectRef&)>& fn) { objectRefsImpl<Element, ObjectRef>(e, fn); }

void forEachObjectRef(const Element& e, const std::function<void(const ConstObjectRef&)>& fn) {
    objectRefsImpl<const Element, ConstObjectRef>(e, fn);
}

void forEachFileRef(Document& d, const std::function<void(std::string&)>& fn) {
    for (auto& e : d.elements())
        forEachObjectRef(e, [&](const ObjectRef& r) {
            if (!r.file.empty()) fn(r.file);
        });
}

void forEachFileRef(const Document& d, const std::function<void(const std::string&)>& fn) {
    for (const auto& e : d.elements())
        forEachObjectRef(e, [&](const ConstObjectRef& r) {
            if (!r.file.empty()) fn(r.file);
        });
}

bool hasFileRefs(const Document& d) {
    bool any = false;
    forEachFileRef(d, [&](const std::string&) { any = true; });
    return any;
}

void forEachSketchMut(Document& d, const std::function<std::optional<sketch::SketchData>(const sketch::SketchData&, size_t)>& fn) {
    for (size_t ei = 0; ei < d.elements().size(); ++ei)
        for (size_t fi = 0; fi < d.elements()[ei].features().size(); ++fi) {
            const FeaturePtr f = d.elements()[ei].features()[fi];
            const sketch::SketchData* sd0 = f ? f->sketchData() : nullptr;
            if (!sd0) continue;
            auto sd = fn(*sd0, ei);
            if (!sd) continue;
            auto nf = std::make_shared<Feature>(*f);
            nf->data() = std::move(*sd);
            d.elements()[ei].features()[fi] = nf;
        }
}

Status forEachSketchEntity(const Document& d, const std::function<Status(const SketchEntityAt&)>& fn) {
    return forEachSketchEntity(d, 0, d.elements().size(), fn);
}

Status forEachSketchEntity(const Document& d, size_t e0, size_t e1, const std::function<Status(const SketchEntityAt&)>& fn) {
    for (size_t ei = e0; ei < e1 && ei < d.elements().size(); ++ei)
        for (size_t fi = 0; fi < d.elements()[ei].features().size(); ++fi) {
            const FeaturePtr& f = d.elements()[ei].features()[fi];
            const sketch::SketchData* s = f ? f->sketchData() : nullptr;
            if (!s) continue;
            for (size_t k = 0; k < s->entities.size(); ++k)
                if (auto st = fn(SketchEntityAt{ei, fi, k, s->entities[k]}); !st) return st;
        }
    return okStatus();
}

Json styleSpansToJson(const std::vector<font::StyleSpan>& spans) {
    Json st = Json::array();
    for (const auto& sp : spans) {
        Json o{{"from", sp.from}, {"to", sp.to}};
        if (sp.bold) o["bold"] = true;
        if (sp.italic) o["italic"] = true;
        if (sp.underline) o["underline"] = true;
        st.push_back(o);
    }
    return st;
}

std::vector<font::StyleSpan> styleSpansFromJson(const Json& j) {
    std::vector<font::StyleSpan> out;
    for (const auto& o : j) {
        font::StyleSpan sp;
        sp.from = static_cast<int>(o["from"].get<double>()), sp.to = static_cast<int>(o["to"].get<double>());
        sp.bold = o.value("bold", false), sp.italic = o.value("italic", false), sp.underline = o.value("underline", false);
        out.push_back(sp);
    }
    return out;
}

int invalidStyleSpan(const std::vector<font::StyleSpan>& spans, const std::string& text) {
    const int n = sketch::codePointCount(text);
    for (size_t i = 0; i < spans.size(); ++i) {
        const auto& sp = spans[i];
        if (!(sp.from < sp.to && sp.to <= n) || !(sp.bold || sp.italic || sp.underline)) return static_cast<int>(i);
    }
    return -1;
}

bool refersToInstance(const std::string& v, const std::string& root) {
    return !root.empty() && v.compare(0, root.size(), root) == 0 && (v.size() == root.size() || v[root.size()] == '/');
}

void forEachInstanceReference(const Element& e, const std::function<void(const InstanceRefAt&)>& fn) {
    using S = InstanceRefSite;
    static const std::string none;
    auto strings = [&](S site, const std::string& owner, const Json& j, bool path) {
        if (j.is_string()) fn({site, owner, j.get_ref<const std::string&>(), path});
        else if (j.is_array())
            for (const auto& x : j)
                if (x.is_string()) fn({site, owner, x.get_ref<const std::string&>(), path});
    };
    for (const auto& m : e.mates())
        for (const auto& r : m.refs()) fn({S::Mate, m.id(), r, true});
    for (const auto& w : e.welds()) {
        const std::string& id = w.contains("id") && w["id"].is_string() ? w["id"].get_ref<const std::string&>() : none;
        for (const char* key : {"edges", "faces", "points"})
            if (w.contains(key)) strings(S::Weld, id, w[key], true);
        if (w.contains("facePoints") && w["facePoints"].is_array())
            for (const auto& p : w["facePoints"])
                if (p.is_object() && p.contains("face")) strings(S::Weld, id, p["face"], true);
    }
    for (const auto& a : e.annotations()) {
        const std::string& id = a.contains("id") && a["id"].is_string() ? a["id"].get_ref<const std::string&>() : none;
        if (a.contains("face")) strings(S::Annotation, id, a["face"], true);
        if (a.contains("faces")) strings(S::Annotation, id, a["faces"], true);
    }
    for (const auto& f : e.features()) {
        if (const auto* x = f->extrude())
            for (const auto& t : x->targets()) fn({S::AssemblyFeature, f->id(), t, false});
        if (const auto* r = f->revolve())
            for (const auto& t : r->targets()) fn({S::AssemblyFeature, f->id(), t, false});
        const auto* g = f->pattern();
        if (!g || !g->def().is_object()) continue;
        if (f->type() == FeatureType::Connection && g->def().contains("inputs") && g->def()["inputs"].is_object())
            for (auto it = g->def()["inputs"].begin(); it != g->def()["inputs"].end(); ++it) strings(S::Connection, f->id(), it.value(), true);
        if (f->type() == FeatureType::Hole && g->def().contains("targets")) strings(S::AssemblyFeature, f->id(), g->def()["targets"], false);
        if (f->type() == FeatureType::Drive && g->def().contains("wheels") && g->def()["wheels"].is_array())
            for (const auto& w : g->def()["wheels"])
                if (w.is_object() && w.contains("ref")) strings(S::AssemblyFeature, f->id(), w["ref"], true);
    }
    for (const auto& p : e.patterns()) {
        if (p.def().contains("source")) strings(S::PatternSource, p.id(), p.def()["source"], false);
        if (p.def().contains("directions") && p.def()["directions"].is_array())
            for (const auto& d : p.def()["directions"])
                if (d.is_object() && d.contains("ref")) strings(S::PatternRef, p.id(), d["ref"], true);
        if (p.def().contains("axis")) strings(S::PatternRef, p.id(), p.def()["axis"], true);
        if (p.def().contains("feature") && p.def()["feature"].is_object() && p.def()["feature"].contains("instance"))
            strings(S::PatternRef, p.id(), p.def()["feature"]["instance"], false);
    }
    for (const auto& sec : e.sections())
        for (const auto& x : sec.exclude) fn({S::SectionExclude, sec.id, x, false});
    for (const auto& x : e.explodedViews()) {
        if (x.placements())
            for (const auto& p : *x.placements()) fn({S::ExplodedPlacement, none, p.instance, false});
        for (const auto& l : x.linePoints()) fn({S::ExplodedPlacement, none, l.instance, false});
    }
}

void rewriteInstanceReferences(Element& e, const std::function<std::optional<std::string>(const InstanceRefAt&)>& fn) {
    using S = InstanceRefSite;
    static const std::string none;
    auto one = [&](S site, const std::string& owner, std::string& v, bool path) {
        if (auto n = fn({site, owner, v, path})) {
            v = *n;
            return true;
        }
        return false;
    };
    auto strings = [&](S site, const std::string& owner, Json& j, bool path) {
        bool changed = false;
        if (j.is_string()) changed = one(site, owner, j.get_ref<std::string&>(), path);
        else if (j.is_array())
            for (auto& x : j)
                if (x.is_string()) changed = one(site, owner, x.get_ref<std::string&>(), path) || changed;
        return changed;
    };
    for (auto& m : e.mates()) {
        const std::string id = m.id();
        for (auto& r : m.refs()) one(S::Mate, id, r, true);
    }
    for (auto& w : e.welds()) {
        const std::string id = w.contains("id") && w["id"].is_string() ? w["id"].get<std::string>() : none;
        for (const char* key : {"edges", "faces", "points"})
            if (w.contains(key)) strings(S::Weld, id, w[key], true);
        if (w.contains("facePoints") && w["facePoints"].is_array())
            for (auto& p : w["facePoints"])
                if (p.is_object() && p.contains("face")) strings(S::Weld, id, p["face"], true);
    }
    for (auto& a : e.annotations()) {
        const std::string id = a.contains("id") && a["id"].is_string() ? a["id"].get<std::string>() : none;
        if (a.contains("face")) strings(S::Annotation, id, a["face"], true);
        if (a.contains("faces")) strings(S::Annotation, id, a["faces"], true);
    }
    for (auto& fp : e.features()) {
        Feature f = *fp;
        bool changed = false;
        if (auto* x = std::get_if<ExtrudeData>(&f.data()))
            for (auto& t : x->targets()) changed = one(S::AssemblyFeature, f.id(), t, false) || changed;
        if (auto* r = std::get_if<RevolveData>(&f.data()))
            for (auto& t : r->targets()) changed = one(S::AssemblyFeature, f.id(), t, false) || changed;
        if (auto* g = std::get_if<PatternData>(&f.data()); g && g->def().is_object()) {
            if (f.type() == FeatureType::Connection && g->def().contains("inputs") && g->def()["inputs"].is_object())
                for (auto it = g->def()["inputs"].begin(); it != g->def()["inputs"].end(); ++it)
                    changed = strings(S::Connection, f.id(), it.value(), true) || changed;
            if (f.type() == FeatureType::Hole && g->def().contains("targets")) changed = strings(S::AssemblyFeature, f.id(), g->def()["targets"], false) || changed;
            if (f.type() == FeatureType::Drive && g->def().contains("wheels") && g->def()["wheels"].is_array())
                for (auto& w : g->def()["wheels"])
                    if (w.is_object() && w.contains("ref")) changed = strings(S::AssemblyFeature, f.id(), w["ref"], true) || changed;
        }
        if (changed) fp = std::make_shared<const Feature>(std::move(f));
    }
    for (auto& p : e.patterns()) {
        const std::string id = p.id();
        if (p.def().contains("source")) strings(S::PatternSource, id, p.def()["source"], false);
        if (p.def().contains("directions") && p.def()["directions"].is_array())
            for (auto& d : p.def()["directions"])
                if (d.is_object() && d.contains("ref")) strings(S::PatternRef, id, d["ref"], true);
        if (p.def().contains("axis")) strings(S::PatternRef, id, p.def()["axis"], true);
        if (p.def().contains("feature") && p.def()["feature"].is_object() && p.def()["feature"].contains("instance"))
            strings(S::PatternRef, id, p.def()["feature"]["instance"], false);
    }
    for (auto& sec : e.sections()) {
        const std::string id = sec.id;
        for (auto& x : sec.exclude) one(S::SectionExclude, id, x, false);
    }
    for (auto& x : e.explodedViews()) {
        if (x.placements())
            for (auto& p : *x.placements()) one(S::ExplodedPlacement, none, p.instance, false);
        for (auto& l : x.linePoints()) one(S::ExplodedPlacement, none, l.instance, false);
    }
}

}
