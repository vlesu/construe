// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "library/package.h"

#include <array>
#include <string>
#include <vector>

namespace construe::api {

struct LibraryUpdate {
    std::vector<std::string> updated;
    std::vector<std::string> missing;
};

struct LibraryVersionUpdate {
    std::string package;
    int from = 0, to = 0;
};

struct LibraryUpdateVersions {
    std::vector<std::string> updated;
    std::vector<std::string> missing;
    std::vector<LibraryVersionUpdate> versions;
    std::vector<std::string> sameVersion;
    std::vector<std::string> newerCopy;
    std::vector<std::string> unavailable;
};

struct LibrarySaveDef {
    std::string parent;
    std::string folder;
    library::Description description;
    std::string sizesText;
};

struct PartPictureAttachment {
    std::string kind;
    std::array<double, 3> origin{}, dir{};
};
struct PartPicture {
    std::vector<std::array<float, 9>> triangles;
    std::vector<PartPictureAttachment> attachments;
    std::string error;
};

}
