// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "library/library_export.h"
#include "library/package.h"

#include <array>
#include <set>
#include <string>
#include <vector>

namespace construe::library {

struct Catalog;

enum class StandardFamily { None, Gost, Iso, Din, Ansi, Jis, Gb, Bs };
inline constexpr std::array<StandardFamily, 7> STANDARD_SYSTEMS{StandardFamily::Gost, StandardFamily::Iso,
                                                               StandardFamily::Din,  StandardFamily::Ansi,
                                                               StandardFamily::Jis,  StandardFamily::Gb,
                                                               StandardFamily::Bs};
CONSTRUE_LIBRARY_API const char* familyKey(StandardFamily f);
CONSTRUE_LIBRARY_API StandardFamily standardFamily(const std::string& code);

struct CONSTRUE_LIBRARY_API StandardFilter {
    bool gost = true, iso = true, din = false, ansi = false, jis = false, gb = false, bs = false;
    bool enabled(StandardFamily f) const;
    void set(StandardFamily f, bool on);
    bool all() const;
    bool isoNames() const;
    bool operator==(const StandardFilter&) const = default;
};

struct CONSTRUE_LIBRARY_API PackageFamilies {
    std::set<StandardFamily> systems;
    bool has(StandardFamily f) const;
    bool gost() const;
    bool iso() const;
};
CONSTRUE_LIBRARY_API PackageFamilies packageFamilies(const Package& p);

CONSTRUE_LIBRARY_API bool visibleUnder(const Package& p, StandardFilter f);
CONSTRUE_LIBRARY_API std::vector<StandardRef> shownStandards(const Description& d, StandardFilter f);
CONSTRUE_LIBRARY_API std::vector<size_t> shownRows(const Package& p, StandardFilter f);
CONSTRUE_LIBRARY_API std::string shownRowName(const Package& p, size_t row, StandardFilter f);

inline constexpr int LIB_SYSTEM_MIN_PARTS = 1;
enum class SystemStatus {
    Full,
    Incomplete,
    DrawingOnly,
    Unavailable,
};
struct CONSTRUE_LIBRARY_API SystemAvailability {
    StandardFamily system = StandardFamily::None;
    int parts = 0;
    bool drawing = false;
    SystemStatus status = SystemStatus::Unavailable;
    bool available() const;
};
CONSTRUE_LIBRARY_API std::vector<SystemAvailability> systemAvailability(const Catalog& catalog,
                                                                        const std::set<StandardFamily>& drawingSystems);

}
