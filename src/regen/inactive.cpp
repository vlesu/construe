// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/inactive.h"

#include "doc/model.h"
#include "doc/traverse.h"
#include "regen/assembly_model.h"
#include "regen/names.h"

#include <map>

namespace construe::regen {

namespace {

bool offPath(const doc::Element& asmEl, const AssemblyState& a, const std::string& path, int depth) {
    if (path.empty() || depth > 64) return false;
    for (size_t end = path.find('/');; end = path.find('/', end + 1)) {
        const std::string prefix = path.substr(0, end);
        if (const auto* e = a.find(prefix)) {
            if (e->suppressed) return true;
        } else if (const int pi = asmEl.patternIndex(prefix); pi >= 0) {
            const auto& p = asmEl.patterns()[size_t(pi)];
            if (!p.suppressed() && offPath(asmEl, a, p.source(), depth + 1)) return true;
        }
        if (end == std::string::npos) return false;
    }
}

}

bool refersToSuppressedInstance(const doc::Element& asmEl, const AssemblyState& a, const std::string& value) {
    const auto slash = value.find('/');
    if (slash == std::string::npos) return offPath(asmEl, a, value, 0);
    std::string path = naming::splitPath(value).path;
    if (path.empty()) path = value.substr(0, slash);
    return offPath(asmEl, a, path, 0);
}

std::set<std::string> inactiveObjects(const doc::Element& asmEl, const AssemblyState& a) {
    using S = doc::InstanceRefSite;
    std::set<std::string> out;
    std::map<std::string, std::pair<int, int>> features;
    doc::forEachInstanceReference(asmEl, [&](const doc::InstanceRefAt& at) {
        if (at.site == S::SectionExclude || at.site == S::ExplodedPlacement || at.owner.empty()) return;
        const bool off = refersToSuppressedInstance(asmEl, a, at.value);
        if (at.site == S::AssemblyFeature) {
            auto& n = features[at.owner];
            n.first += off ? 1 : 0;
            ++n.second;
            return;
        }
        if (off) out.insert(at.owner);
    });
    for (const auto& [id, n] : features)
        if (n.second > 0 && n.first == n.second) out.insert(id);
    return out;
}

}
