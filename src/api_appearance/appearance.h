// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_appearance/api_appearance_export.h"

#include "api/session_types.h"
#include "appearance/look.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <memory>
#include <string>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_appearance {

using api::Session;
using api::StateRef;

struct CONSTRUE_API_APPEARANCE_API AppearanceTarget {
    std::string element;
    std::string body, face;
    std::string instance;
    std::vector<std::string> path;
    static Result<AppearanceTarget> fromJson(const Json& j);
};

struct LibraryAppearance {
    std::string id;
    int version = 1;
    std::string name;
    std::string category;
    Json appearance;
    std::string preview;
};

struct PaletteEntry {
    Json appearance;
    int places = 0;
};

struct AppearanceSource {
    std::string level;
    Json appearance;
};

inline constexpr int APPEARANCE_PREVIEW_SIDE = 64;

class CONSTRUE_API_APPEARANCE_API Appearance {
public:
    explicit Appearance(Session& s);

    Result<std::string> addImage(const std::string& bytes, const std::string& mime, const std::string& name, const std::string& source,
                                 const std::string& license, const std::string& role);
    Status setAppearance(const AppearanceTarget& target, const Json& appearance);
    Status replaceAppearance(const Json& oldAppearance, const Json& newAppearance);
    static std::vector<LibraryAppearance> appearanceLibrary(const std::string& language);
    std::vector<PaletteEntry> documentAppearances() const;
    Result<AppearanceSource> appearanceSource(const AppearanceTarget& target) const;
    Result<std::shared_ptr<const appearance::Looks>> resolvedAppearances(const StateRef& ref) const;
    std::vector<Error> appearanceWarnings() const;

private:
    Session* s_;
};

CONSTRUE_API_APPEARANCE_API Appearance of(Session& s);
CONSTRUE_API_APPEARANCE_API const Appearance of(const Session& s);

}
