// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/deletion_dependents.h"

#include "doc/traverse.h"

#include <algorithm>
#include <set>

namespace construe::api {

namespace {

bool owned(const doc::Feature& f) {
    if (const auto* g = f.refGeom(); g && g->def().contains("owner") && g->def()["owner"].is_string()) return true;
    if (f.type() == doc::FeatureType::ConnectionCut)
        if (const auto* p = f.pattern(); p && p->def().contains("owner") && !p->def()["owner"].contains("detached")) return true;
    return false;
}

bool mentions(const Json& j, const std::set<std::string>& ids) {
    if (j.is_string()) {
        const std::string& s = j.get_ref<const std::string&>();
        if (ids.count(s)) return true;
        std::set<std::string, IdLess> found;
        doc::featureIdsInName(s, found);
        for (const auto& x : found)
            if (ids.count(x)) return true;
        return false;
    }
    if (j.is_array() || j.is_object())
        for (const auto& v : j)
            if (mentions(v, ids)) return true;
    return false;
}

}

std::vector<ElementObject> deletionDependents(const doc::Element& e, const std::vector<ElementObject>& removed) {
    std::set<std::string> features, instances, patterns;
    for (const auto& n : removed) {
        if (n.kind == "feature") features.insert(n.id);
        else if (n.kind == "instance") instances.insert(n.id);
        else if (n.kind == "instancePattern") patterns.insert(n.id);
    }
    std::set<std::string> roots = instances;
    roots.insert(patterns.begin(), patterns.end());
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& p : e.patterns())
            if (roots.count(p.source()) && roots.insert(p.id()).second) grew = true;
    }
    auto refersToRemoved = [&](const std::string& v) {
        for (const auto& r : roots)
            if (doc::refersToInstance(v, r)) return true;
        return false;
    };
    std::set<std::string> gone = features;
    std::set<std::string> depPatterns;
    using S = doc::InstanceRefSite;
    doc::forEachInstanceReference(e, [&](const doc::InstanceRefAt& r) {
        if (!refersToRemoved(r.value)) return;
        if (r.site == S::AssemblyFeature && !features.count(r.owner)) gone.insert(r.owner);
        else if (r.site == S::PatternRef && !roots.count(r.owner)) depPatterns.insert(r.owner);
    });
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& f : e.features()) {
            if (gone.count(f->id())) continue;
            for (const auto& d : doc::featureDependencies(*f))
                if (gone.count(d)) {
                    gone.insert(f->id());
                    grew = true;
                    break;
                }
        }
    }
    std::vector<ElementObject> out;
    for (const auto& f : e.features())
        if (gone.count(f->id()) && !features.count(f->id()) && !owned(*f))
            out.push_back({"feature", f->id(), f->name()});
    for (const auto& s : e.sections()) {
        const bool dep = (s.plane && mentions(*s.plane, gone)) || (!s.sketch.empty() && gone.count(s.sketch));
        if (dep && std::none_of(removed.begin(), removed.end(), [&](const ElementObject& n) { return n.kind == "section" && n.id == s.id; }))
            out.push_back({"section", s.id, s.name});
    }
    for (const auto& p : e.patterns())
        if (depPatterns.count(p.id())) out.push_back({"instancePattern", p.id(), p.name()});
    return out;
}

}
