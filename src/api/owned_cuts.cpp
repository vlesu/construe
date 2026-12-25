// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/owned_cuts.h"

#include "api/feature_commands.h"
#include "solutions/solutions.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

namespace construe::api {

bool ownedCutAlive(const doc::Document& d, const doc::Feature& f) {
    if (f.type() != doc::FeatureType::ConnectionCut || !f.pattern()) return false;
    const Json& o = f.pattern()->def()["owner"];
    if (!o.is_object() || o.contains("detached")) return false;
    if (o.contains("file")) return true;
    const int ai = d.elementIndex(o.value("assembly", std::string()));
    if (ai < 0) return false;
    const doc::Element& a = d.elements()[size_t(ai)];
    const std::string owner = o.value("connection", std::string());
    if (o.contains("library"))
        return std::any_of(a.instances().begin(), a.instances().end(), [&](const doc::Instance& x) { return x.id() == owner; });
    const doc::FeaturePtr c = a.find(owner);
    return c && (c->type() == doc::FeatureType::Connection || c->type() == doc::FeatureType::Hole || c->type() == doc::FeatureType::TabSlot);
}

void insertAtRollback(doc::Element& el, std::shared_ptr<const doc::Feature> f) {
    const int pos = insertionIndex(el);
    const std::string id = f->id();
    el.features().insert(el.features().begin() + pos, std::move(f));
    if (el.rollback().kind != doc::Rollback::Kind::End) el.rollback() = {doc::Rollback::Kind::After, id};
}

bool jsonNear(const Json& a, const Json& b, double tol) {
    if (a.is_number() && b.is_number()) return std::abs(a.get<double>() - b.get<double>()) <= tol;
    if (a.type() != b.type()) return false;
    if (a.is_array()) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (!jsonNear(a[i], b[i], tol)) return false;
        return true;
    }
    if (a.is_object()) {
        if (a.size() != b.size()) return false;
        auto ia = a.begin();
        auto ib = b.begin();
        for (; ia != a.end(); ++ia, ++ib)
            if (ia.key() != ib.key() || !jsonNear(ia.value(), ib.value(), tol)) return false;
        return true;
    }
    return a == b;
}

namespace {

using Key = std::tuple<std::string, std::string, std::string>;

struct Want {
    Key key;
    std::vector<std::string> sources;
    std::string element;
    Json feature;
    bool used = false;
};

Json ownedFeature(const OwnedScope& scope, const std::string& connection, const std::string& connectionName,
                       const Json& cut, const Json& entry) {
    Json f = Json::object();
    f["type"] = "connectionCut";
    const std::string t = cut["title"].get<std::string>();
    f["name"] = (scope.title ? scope.title(t) : t) + " (" + connectionName + ")";
    f["suppressed"] = false;
    Json owner = Json::object();
    owner["assembly"] = scope.assembly;
    owner["connection"] = connection;
    if (!scope.ownerFile.empty()) owner["file"] = scope.ownerFile;
    owner["name"] = connectionName;
    f["owner"] = owner;
    f["source"] = entry["source"];
    f["output"] = cut["output"];
    f["title"] = cut["title"];
    f["frame"] = entry["frame"];
    for (const char* k : {"revolve", "box", "prism", "arcs", "sheetOps"})
        if (cut["tool"].contains(k)) f[k] = cut["tool"][k];
    if (cut.contains("operation")) f["operation"] = cut["operation"];
    if (cut.contains("thread")) f["thread"] = cut["thread"];
    if (cut.contains("fit")) f["fit"] = cut["fit"];
    if (cut.contains("diameter") && cut["diameter"].get<double>() > 0) f["diameter"] = cut["diameter"];
    if (cut.contains("pattern")) f["pattern"] = cut["pattern"];
    return f;
}

}

bool syncOwnedCuts(doc::Document& pd, const OwnedScope& scope) {
    std::vector<Want> wants;
    std::map<std::string, const OwnedConnection*> conns;
    for (const auto& [id, oc] : scope.connections) {
        conns[id] = &oc;
        if (oc.kind != OwnedConnection::Kind::Report) continue;
        for (const auto& cut : oc.report["cuts"]) {
            if (!cut.contains("owned")) continue;
            for (const auto& e : cut["owned"])
                if (e["file"].get<std::string>() == scope.partKey) {
                    std::vector<std::string> sources;
                    if (e.contains("sources"))
                        for (const auto& x : e["sources"]) sources.push_back(x.get<std::string>());
                    else
                        sources.push_back(e["source"].get<std::string>());
                    wants.push_back({{id, cut["output"].get<std::string>(), e["source"].get<std::string>()}, std::move(sources),
                                     e["element"].get<std::string>(), ownedFeature(scope, id, oc.name, cut, e)});
                }
        }
    }
    bool changed = false;
    for (auto& el : pd.elements()) {
        if (el.isAssembly()) continue;
        std::vector<doc::FeaturePtr> out;
        bool elChanged = false;
        for (const auto& f : el.features()) {
            if (!scope.owned(*f)) {
                out.push_back(f);
                continue;
            }
            const Json& def = f->pattern()->def();
            const std::string cid = def["owner"]["connection"].get<std::string>();
            auto ci = conns.find(cid);
            if (ci == conns.end() && !scope.all) {
                out.push_back(f);
                continue;
            }
            const OwnedConnection::Kind kind = ci == conns.end() ? OwnedConnection::Kind::Remove : ci->second->kind;
            if (kind == OwnedConnection::Kind::Keep) {
                out.push_back(f);
                continue;
            }
            if (kind == OwnedConnection::Kind::Suppress) {
                if (!f->suppressed()) {
                    auto nf = std::make_shared<doc::Feature>(*f);
                    nf->suppressed() = true;
                    out.push_back(nf);
                    elChanged = true;
                } else {
                    out.push_back(f);
                }
                continue;
            }
            Want* w = nullptr;
            if (kind == OwnedConnection::Kind::Report) {
                const std::string output = def["output"].get<std::string>(), source = def["source"].get<std::string>();
                for (auto& x : wants)
                    if (!x.used && std::get<0>(x.key) == cid && std::get<1>(x.key) == output && x.element == el.id() &&
                        std::find(x.sources.begin(), x.sources.end(), source) != x.sources.end())
                        w = &x;
            }
            if (!w) {
                if (el.rollback().kind == doc::Rollback::Kind::After && el.rollback().feature == f->id())
                    el.rollback() = out.empty() ? doc::Rollback{doc::Rollback::Kind::Start, {}} : doc::Rollback{doc::Rollback::Kind::After, out.back()->id()};
                elChanged = true;
                continue;
            }
            w->used = true;
            Json want = w->feature;
            if (def["owner"].contains("name") && def["owner"]["name"].is_string()) {
                const std::string suffix = " (" + def["owner"]["name"].get<std::string>() + ")";
                const std::string& n = f->name();
                if (n.size() > suffix.size() && n.compare(n.size() - suffix.size(), suffix.size(), suffix) == 0)
                    want["name"] = n.substr(0, n.size() - suffix.size()) + " (" + want["owner"]["name"].get<std::string>() + ")";
            }
            want["id"] = f->id();
            Json have = doc::featureToJsonValue(*f);
            Json wantOrdered = Json::object();
            wantOrdered["id"] = f->id();
            for (auto it = want.begin(); it != want.end(); ++it)
                if (it.key() != "id") wantOrdered[it.key()] = it.value();
            if (jsonNear(have, wantOrdered, solutions::SOL_SYNC_TOL)) {
                out.push_back(f);
                continue;
            }
            auto nf = std::make_shared<doc::Feature>(*f);
            nf->name() = wantOrdered["name"].get<std::string>();
            nf->suppressed() = false;
            doc::PatternData p;
            p.def() = Json::object();
            for (auto it = wantOrdered.begin(); it != wantOrdered.end(); ++it)
                if (it.key() != "id" && it.key() != "type" && it.key() != "name" && it.key() != "suppressed") p.def()[it.key()] = it.value();
            nf->data() = std::move(p);
            out.push_back(nf);
            elChanged = true;
        }
        if (elChanged) {
            el.features() = std::move(out);
            changed = true;
        }
    }
    for (auto& w : wants) {
        if (w.used) continue;
        const int ei = pd.elementIndex(w.element);
        if (ei < 0 || pd.elements()[size_t(ei)].isAssembly()) continue;
        auto nf = std::make_shared<doc::Feature>();
        nf->id() = doc::allocate(pd, doc::IdKind::Feature);
        nf->type() = doc::FeatureType::ConnectionCut;
        nf->name() = w.feature["name"].get<std::string>();
        nf->suppressed() = false;
        doc::PatternData p;
        p.def() = Json::object();
        for (auto it = w.feature.begin(); it != w.feature.end(); ++it)
            if (it.key() != "type" && it.key() != "name" && it.key() != "suppressed") p.def()[it.key()] = it.value();
        nf->data() = std::move(p);
        insertAtRollback(pd.elements()[size_t(ei)], nf);
        changed = true;
    }
    return changed;
}

}
