// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "doc/model.h"
#include "regen/assembly_model.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace construe::api {

inline const regen::LinkedDoc* loadedLink(const regen::LinkMap* links, const std::string& key) {
    if (!links) return nullptr;
    const auto it = links->find(key);
    if (it == links->end() || it->second.error || !it->second.doc) return nullptr;
    return &it->second;
}

inline const doc::Document* linkedDocument(const regen::LinkMap* links, const std::string& key) {
    const regen::LinkedDoc* ld = loadedLink(links, key);
    return ld ? static_cast<const doc::Document*>(ld->doc) : nullptr;
}

inline constexpr std::string_view FOLDER_LINK_PREFIX = "folder:";
inline bool isFolderLink(const std::string& key) { return key.rfind(FOLDER_LINK_PREFIX, 0) == 0; }
CONSTRUE_API_API std::vector<std::pair<std::string, const doc::Document*>> folderDocuments(const regen::LinkMap* links, const std::string& selfPath);

inline const doc::Element* modelElement(const doc::Document& d, const regen::LinkMap* links, const std::string& file,
                                        const std::string& element, const doc::Document** in = nullptr) {
    const doc::Document* D = file.empty() ? &d : linkedDocument(links, file);
    if (!D && doc::isLibraryRef(file))
        if (const doc::LibraryPart* lp = d.libraryPart(doc::libraryRefId(file)); lp && lp->document) D = lp->document.get();
    if (!D) return nullptr;
    if (in) *in = D;
    const int i = D->elementIndex(element);
    return i < 0 ? nullptr : &D->elements()[size_t(i)];
}

inline const doc::Element* entryElement(const doc::Document& d, const regen::LinkMap* links, const regen::InstanceEntry& e,
                                       const doc::Document** in = nullptr) {
    return modelElement(d, links, e.file, e.element, in);
}

template <typename El>
auto findInstance(El& el, const std::string& id) -> decltype(&el.instances().front()) {
    for (auto& in : el.instances())
        if (in.id() == id) return &in;
    return nullptr;
}
template <typename El>
auto findMate(El& el, const std::string& id) -> decltype(&el.mates().front()) {
    for (auto& m : el.mates())
        if (m.id() == id) return &m;
    return nullptr;
}

}
