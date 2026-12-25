// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_links/links.h"

#include "api/core.h"
#include "api/model_lookup.h"
#include "api/theme_host.h"
#include "base_util/files.h"
#include "doc/document_io.h"
#include "doc/traverse.h"
#include "doc/types.h"
#include "regen/assembly_model.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <utility>

namespace construe::api_links {

Links::Links(Session& s) : s_(&s) {}

Links of(Session& s) {
    return Links(s);
}

const Links of(const Session& s) {
    return Links(const_cast<Session&>(s));
}

std::vector<std::string> Links::linkChanges() const {
    return ThemeHost(*s_).linkChanges();
}

std::vector<std::pair<std::string, std::optional<Error>>> Links::linkedFiles() const {
    std::vector<std::pair<std::string, std::optional<Error>>> out;
    for (const auto& [key, ld] : ThemeHost(*s_).links())
        if (!doc::isLibraryRef(key) && !isFolderLink(key)) out.push_back({key, ld.error});
    return out;
}

Result<std::vector<std::string>> Links::refreshLinks() {
    return ThemeHost(*s_).refreshLinks();
}

Result<std::vector<ElementSummary>> Links::fileElements(const std::string& path) {
    auto d = doc::readDocumentFile(path);
    if (!d) return d.error();
    std::vector<ElementSummary> out;
    for (const auto& e : d->elements()) out.push_back({e.id(), e.name(), e.kind()});
    return out;
}

std::vector<std::string> Links::referencedFiles(const std::string& text, const std::string& path, int room,
                                                std::uintmax_t maxBytes) {
    namespace fs = std::filesystem;
    std::vector<std::string> out;
    std::set<std::string> seen;
    const std::string self = path.empty() ? std::string() : absoluteU8(path);
    if (!self.empty()) seen.insert(regen::linkPath(regen::parentDir(self), self));
    const std::string selfDir = self.empty() ? std::string() : regen::parentDir(self);
    std::vector<std::pair<std::string, std::string>> queue{{text, selfDir}};
    for (size_t qi = 0; qi < queue.size() && static_cast<int>(out.size()) < room; ++qi) {
        const auto parsed = doc::parse(queue[qi].first);
        if (!parsed) continue;
        std::vector<std::string> refs;
        doc::forEachFileRef(*parsed, [&](const std::string& f) { refs.push_back(f); });
        for (const auto& ref : refs) {
            if (static_cast<int>(out.size()) >= room) break;
            if (doc::isLibraryRef(ref)) continue;
            const std::string abs = regen::linkPath(queue[qi].second, ref);
            if (!seen.insert(abs).second) continue;
            std::error_code ec;
            const fs::path p = u8path(abs);
            if (!fs::is_regular_file(p, ec) || fs::file_size(p, ec) > maxBytes || ec) continue;
            std::ifstream in(p, std::ios::binary);
            if (!in) continue;
            std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            out.push_back(abs);
            queue.push_back({std::move(data), regen::parentDir(abs)});
        }
    }
    return out;
}

}
