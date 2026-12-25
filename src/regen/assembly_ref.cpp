// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/assembly_ref.h"
#include "regen/ref_path.h"

#include <algorithm>
#include <cctype>

namespace construe::regen {

bool isConstructionName(const std::string& name) {
    if (name == "origin" || name.rfind("plane:", 0) == 0 || name.rfind("axis:", 0) == 0) return true;
    if (name.empty() || name.find_first_of(".({}|~") != std::string::npos) return false;
    const size_t colon = name.find(':');
    if (colon != std::string::npos && (colon == 0 || colon + 1 == name.size() || name.find(':', colon + 1) != std::string::npos)) return false;
    return std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == ':'; });
}

DerivedName parseDerivedName(const std::string& leaf) {
    DerivedName d;
    for (const auto& [prefix, kind] : {std::pair<const char*, DerivedName::Kind>{"axis(", DerivedName::Kind::Axis},
                                       {"center(", DerivedName::Kind::Center},
                                       {"apex(", DerivedName::Kind::Apex}}) {
        const std::string pre = prefix;
        if (leaf.size() <= pre.size() + 1 || leaf.rfind(pre, 0) != 0 || leaf.back() != ')') continue;
        std::string base = leaf.substr(pre.size(), leaf.size() - pre.size() - 1);
        if (parseDerivedName(base).kind != DerivedName::Kind::None) return d;
        d.kind = kind;
        d.base = std::move(base);
        return d;
    }
    return d;
}

AssemblyRef parseAssemblyRef(const AssemblyState& st, const std::string& ref) {
    AssemblyRef r;
    if (ref.find('/') == std::string::npos) {
        r.kind = ref.empty() ? AssemblyRef::Kind::Invalid : AssemblyRef::Kind::Own;
        r.leaf = r.kind == AssemblyRef::Kind::Own ? ref : std::string();
        return r;
    }
    const InstanceEntry* part = nullptr;
    const InstanceEntry* deepest = nullptr;
    size_t partEnd = 0;
    for (size_t pos = ref.find('/'); pos != std::string::npos; pos = ref.find('/', pos + 1)) {
        const InstanceEntry* e = st.find(ref.substr(0, pos));
        if (!e) continue;
        deepest = e;
        if (e->state && e->kind != "assembly") part = e, partEnd = pos;
    }
    if (part && partEnd + 1 < ref.size()) {
        r.kind = AssemblyRef::Kind::Part;
        r.entry = part;
        r.path = part->path;
        r.leaf = ref.substr(partEnd + 1);
        r.construction = isConstructionName(r.leaf);
        r.derived = parseDerivedName(r.leaf);
        return r;
    }
    const size_t sl = ref.rfind('/');
    if (const InstanceEntry* ne = st.find(ref.substr(0, sl)); ne && ne->kind == "assembly" && isConstructionName(ref.substr(sl + 1))) {
        r.kind = AssemblyRef::Kind::Nested;
        r.entry = ne;
        r.path = ne->path;
        r.leaf = ref.substr(sl + 1);
        return r;
    }
    r.entry = deepest;
    if (deepest) r.path = deepest->path;
    return r;
}

std::optional<FrameMemberRef> parseFrameMemberRef(const std::string& ref) {
    const size_t a = ref.find('/');
    if (a == std::string::npos || a < 2 || ref[0] != 'f' || ref[1] == '0') return std::nullopt;
    for (size_t i = 1; i < a; ++i)
        if (!std::isdigit(static_cast<unsigned char>(ref[i]))) return std::nullopt;
    const size_t b = ref.find('/', a + 1);
    if (b == std::string::npos || b == a + 1 || b + 1 >= ref.size()) return std::nullopt;
    return FrameMemberRef{ref.substr(0, a), ref.substr(0, b), ref.substr(b + 1)};
}

std::string refTopInstance(const std::string& ref) {
    const size_t sl = ref.find('/');
    return sl == std::string::npos ? std::string() : ref.substr(0, sl);
}

std::string topInstanceOf(const std::string& path) { return path.substr(0, path.find('/')); }

std::string refParent(const std::string& path) {
    const size_t sl = path.rfind('/');
    return sl == std::string::npos ? std::string() : path.substr(0, sl);
}

std::vector<std::string> refSelfAndAncestors(const std::string& path) {
    std::vector<std::string> out;
    for (std::string p = path; !p.empty(); p = refParent(p)) out.push_back(p);
    return out;
}

const PatternStatus* AssemblyState::patternStatus(const std::string& id) const {
    for (const auto& p : patterns)
        if (p.id == id) return &p;
    return nullptr;
}

const MateStatus* AssemblyState::mate(const std::string& id) const {
    for (const auto& m : mates)
        if (m.id == id) return &m;
    return nullptr;
}

const InstanceEntry* AssemblyState::find(const std::string& path) const {
    for (const auto& e : instances)
        if (e.path == path) return &e;
    return nullptr;
}

Motion3 AssemblyState::explodedMoveOf(const std::string& path) const {
    if (explodedMove.empty()) return {};
    for (const std::string& p : refSelfAndAncestors(path))
        if (const auto it = explodedMove.find(p); it != explodedMove.end()) return it->second;
    return {};
}

}
