// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_library/api_library_export.h"

#include "api/session_types.h"
#include "api_library/library_types.h"

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_library {

using namespace construe::api;

class CONSTRUE_API_LIBRARY_API Parts {
public:
    explicit Parts(Session& s);

    std::vector<size_t> librarySearch(const std::string& query) const;
    Result<Json> librarySections(const std::string& section = {}, size_t offset = 0, size_t limit = 0) const;
    Json libraryFind(const std::string& query, const std::string& section = {}, size_t offset = 0, size_t limit = 0) const;
    Result<Json> libraryElement(const std::string& id, size_t offset = 0, size_t limit = 0) const;
    std::optional<std::string> librarySearchRow(size_t item, const std::string& query) const;
    std::map<std::string, std::vector<bool>> libraryOptionAvailability(const std::string& packageId, const std::string& size,
                                                                       const std::string& standard = {}) const;
    std::optional<std::string> libraryKeptSize(const std::string& fromPackage, const std::string& size, const std::string& toPackage,
                                               const std::vector<size_t>& rows) const;
    Result<std::string> embedLibraryProfile(const std::string& packageId);
    Result<std::string> insertLibraryPart(const std::string& packageId, const std::string& size,
                                          const std::optional<std::array<double, 3>>& position = std::nullopt,
                                          const std::string& standard = {}, const std::map<std::string, std::string>& options = {});
    Status setLibraryStandard(const std::string& instance, const std::string& standard);
    Status setLibraryNoSection(const std::string& instance, bool on);
    std::optional<bool> libraryNoSection(const std::string& instance) const;
    Result<std::function<PartPicture()>> libraryPartPictureJob(const std::string& packageId, const std::string& row) const;
    Result<PartPicture> libraryPartPicture(const std::string& packageId, const std::string& row) const;
    Result<LibraryUpdate> updateFromLibrary();
    Result<LibraryUpdateVersions> updateFromLibraryVersions();
    Result<std::string> saveLibraryPart(const LibrarySaveDef& def);

    Result<Json> selectSpring(const Json& requirement) const;
    Result<Json> insertSpring(const Json& variant, const std::optional<std::array<double, 3>>& position = std::nullopt);

private:
    Session* s_;
};

CONSTRUE_API_LIBRARY_API Parts partsOf(Session& s);
CONSTRUE_API_LIBRARY_API const Parts partsOf(const Session& s);

}
