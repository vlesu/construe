// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "appearance/appearance.h"
#include "appearance/appearance_export.h"
#include "appearance/png.h"

#include <memory>
#include <string>
#include <vector>

namespace construe::appearance {

struct LibraryTexture {
    std::string name, generator, origin, license;
    Json params;
    int size = 256;
    bool srgb = true;
};

struct LibraryEntry {
    std::string id;
    int version = 1;
    std::string nameRu, nameEn, category;
    Appearance appearance;
    double scale = TEXTURE_DEFAULT_SCALE_MM;
    Projection::Kind kind = Projection::Kind::Box;
};

CONSTRUE_APPEARANCE_API const std::vector<LibraryEntry>& libraryEntries();
CONSTRUE_APPEARANCE_API const std::vector<LibraryTexture>& libraryTextures();
CONSTRUE_APPEARANCE_API const LibraryEntry* libraryEntry(const std::string& id);
CONSTRUE_APPEARANCE_API std::shared_ptr<const Image> libraryImage(const std::string& name);
CONSTRUE_APPEARANCE_API Appearance fromLibrary(const LibraryEntry& e, const BBox3& box);
CONSTRUE_APPEARANCE_API bool libraryChanged(const Appearance& a);

}
