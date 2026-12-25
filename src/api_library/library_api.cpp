// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_library/library.h"

#include "api/session.h"
#include "api_library/parts.h"

#include <utility>

namespace construe::api {

using api_library::partsOf;

std::vector<size_t> LibraryApi::librarySearch(const std::string& query) const {
    return partsOf(std::as_const(session_)).librarySearch(query);
}

Result<Json> LibraryApi::librarySections(const std::string& section, size_t offset, size_t limit) const {
    return partsOf(std::as_const(session_)).librarySections(section, offset, limit);
}

Json LibraryApi::libraryFind(const std::string& query, const std::string& section, size_t offset, size_t limit) const {
    return partsOf(std::as_const(session_)).libraryFind(query, section, offset, limit);
}

Result<Json> LibraryApi::libraryElement(const std::string& id, size_t offset, size_t limit) const {
    return partsOf(std::as_const(session_)).libraryElement(id, offset, limit);
}

std::optional<std::string> LibraryApi::librarySearchRow(size_t item, const std::string& query) const {
    return partsOf(std::as_const(session_)).librarySearchRow(item, query);
}

std::map<std::string, std::vector<bool>> LibraryApi::libraryOptionAvailability(const std::string& packageId, const std::string& size,
                                                                              const std::string& standard) const {
    return partsOf(std::as_const(session_)).libraryOptionAvailability(packageId, size, standard);
}

std::optional<std::string> LibraryApi::libraryKeptSize(const std::string& fromPackage, const std::string& size, const std::string& toPackage,
                                                      const std::vector<size_t>& rows) const {
    return partsOf(std::as_const(session_)).libraryKeptSize(fromPackage, size, toPackage, rows);
}

Result<std::string> LibraryApi::embedLibraryProfile(const std::string& packageId) {
    return partsOf(session_).embedLibraryProfile(packageId);
}

Result<std::string> LibraryApi::insertLibraryPart(const std::string& packageId, const std::string& size,
                                                  const std::optional<std::array<double, 3>>& position, const std::string& standard,
                                                  const std::map<std::string, std::string>& options) {
    return partsOf(session_).insertLibraryPart(packageId, size, position, standard, options);
}

Status LibraryApi::setLibraryStandard(const std::string& instance, const std::string& standard) {
    return partsOf(session_).setLibraryStandard(instance, standard);
}

Status LibraryApi::setLibraryNoSection(const std::string& instance, bool on) {
    return partsOf(session_).setLibraryNoSection(instance, on);
}

std::optional<bool> LibraryApi::libraryNoSection(const std::string& instance) const {
    return partsOf(std::as_const(session_)).libraryNoSection(instance);
}

Result<std::function<PartPicture()>> LibraryApi::libraryPartPictureJob(const std::string& packageId, const std::string& row) const {
    return partsOf(std::as_const(session_)).libraryPartPictureJob(packageId, row);
}

Result<PartPicture> LibraryApi::libraryPartPicture(const std::string& packageId, const std::string& row) const {
    return partsOf(std::as_const(session_)).libraryPartPicture(packageId, row);
}

Result<LibraryUpdate> LibraryApi::updateFromLibrary() {
    return partsOf(session_).updateFromLibrary();
}

Result<std::string> LibraryApi::saveLibraryPart(const LibrarySaveDef& def) {
    return partsOf(session_).saveLibraryPart(def);
}

LibraryApi Session::libraryApi() {
    return LibraryApi(*this);
}

const LibraryApi Session::libraryApi() const {
    return LibraryApi(const_cast<Session&>(*this));
}

}
