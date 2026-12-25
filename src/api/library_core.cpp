// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/session_state.h"

namespace construe::api {

void SessionState::setLibraryDirectories(std::vector<std::string> dirs) {
    libraryDirs_ = std::move(dirs);
    refreshLibrary();
}

std::vector<std::string> SessionState::defaultLibraryDirectories() { return library::defaultLibraryDirectories(); }

void SessionState::refreshLibrary() {
    catalog_ = std::make_shared<const library::Catalog>(library::scan(libraryDirs_));
    solutionCatalog_ = std::make_shared<const solutions::Catalog>(solutions::scan(libraryDirs_));
    libraryTranslations_ = library::loadTranslations(libraryDirs_, libraryTranslations_.language, library::packageDirs(*catalog_));
}

void SessionState::setLibraryLanguage(const std::string& language) {
    libraryTranslations_ =
        library::loadTranslations(libraryDirs_, language.empty() ? std::string("ru") : language, library::packageDirs(*libraryCatalog()));
}

std::shared_ptr<const library::Catalog> SessionState::libraryCatalog() const {
    if (!catalog_) catalog_ = std::make_shared<const library::Catalog>(library::scan(libraryDirs_));
    return catalog_;
}

void SessionState::fillLibraryTitles(doc::LibraryPart& lp) const {
    bool named = lp.designation.find("{title}") != std::string::npos;
    for (const auto& d : lp.designations) named = named || d.designation.find("{title}") != std::string::npos;
    if (!named) return;
    const std::vector<std::string> pkgs = library::packageDirs(*libraryCatalog());
    for (const auto& lang : library::libraryLanguages(libraryDirs_, pkgs)) {
        const library::Translations tr = library::loadTranslations(libraryDirs_, lang, pkgs);
        if (const std::string& x = library::translate(tr, lp.title); x != lp.title) lp.titles[lang] = x;
    }
}

const doc::LibraryPart* SessionState::instanceLibraryPart(const std::string& id) const {
    if (!doc().active().isAssembly()) return nullptr;
    for (const auto& in : doc().active().instances())
        if (in.id() == id && doc::isLibraryRef(in.refFile()))
            return doc().libraryPart(in.refFile().substr(std::char_traits<char>::length(doc::LIBRARY_REF_PREFIX)));
    return nullptr;
}

}
