// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "drawing_annotate/drawing_annotate_export.h"
#include "drawing_views/graphics.h"
#include "kernel/kernel_fwd.h"
#include "regen/part_model.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::drawing {
namespace contract {

struct CutList;

struct SpecItem {
    std::string section;
    std::string key;
    int extra = -1;
    bool positionSet = false;
    std::vector<std::string> instances;
    std::string format, zone, position, designation, name, quantity, note;
    std::optional<double> mass;
};

struct SpecContent {
    std::vector<SpecItem> items;
    std::vector<Error> errors;
    int firstRows = 29;
    int changeLogPages = 0;
};

using LinkedDocs = std::function<const doc::Document*(const std::string& file)>;

struct SpecDrawingFiles {
    std::string self;
    std::vector<std::pair<std::string, const doc::Document*>> files;
};

CONSTRUE_DRAWING_ANNOTATE_API const std::vector<std::string>& specSections();
CONSTRUE_DRAWING_ANNOTATE_API std::string specSectionTitle(const std::string& section);
CONSTRUE_DRAWING_ANNOTATE_API bool naturalLess(const std::string& a, const std::string& b);

using SpecConnections = std::map<std::string, Json>;

using SpecVolumes = std::function<std::optional<double>(const std::string& instance)>;
CONSTRUE_DRAWING_ANNOTATE_API SpecVolumes instanceVolumes(const kernel::Kernel& k, regen::StatePtr assemblyState);
CONSTRUE_DRAWING_ANNOTATE_API SpecVolumes instanceSheetThickness(regen::StatePtr assemblyState);

CONSTRUE_DRAWING_ANNOTATE_API SpecContent specificationContent(const doc::Document& d, const doc::Element& spec, const LinkedDocs& linked,
                                                      const SpecConnections* connections = nullptr, const CutList* frames = nullptr,
                                                      const SpecVolumes* volumes = nullptr, const SpecDrawingFiles* drawings = nullptr,
                                                      const SpecVolumes* thicknesses = nullptr);
using SpecDrives = std::map<std::string, regen::DriveEntry>;
CONSTRUE_DRAWING_ANNOTATE_API SpecContent specificationContentWithDrives(const doc::Document& d, const doc::Element& spec, const LinkedDocs& linked,
                                                      const SpecConnections* connections, const CutList* frames,
                                                      const SpecVolumes* volumes, const SpecDrawingFiles* drawings,
                                                      const SpecVolumes* thicknesses, const SpecDrives* drives);

struct SpecLine {
    enum class Kind { Blank, Heading, Item };
    Kind kind = Kind::Blank;
    std::string section;
    int item = -1;
    bool first = false;
    std::string name, note;
};
using SpecPages = std::vector<std::vector<SpecLine>>;
CONSTRUE_DRAWING_ANNOTATE_API SpecPages specificationPages(const SpecContent& c);
CONSTRUE_DRAWING_ANNOTATE_API SpecPages specificationPagesOf(const SpecContent& c, const doc::Element& spec);

CONSTRUE_DRAWING_ANNOTATE_API std::map<std::string, std::string> specificationTitleDefaults(const doc::Document& d, const doc::Element& spec,
                                                                                   int page, int pages);
CONSTRUE_DRAWING_ANNOTATE_API SheetGraphics composeSpecificationPage(const doc::Document& d, const doc::Element& spec, const SpecContent& c,
                                                            const SpecPages& pages, int page);

CONSTRUE_DRAWING_ANNOTATE_API std::string specPageId(int page);
CONSTRUE_DRAWING_ANNOTATE_API int specPageIndex(const std::string& id);

CONSTRUE_DRAWING_ANNOTATE_API const doc::Element* zoneDrawing(const doc::Document& d, const doc::Element& spec);
CONSTRUE_DRAWING_ANNOTATE_API std::vector<const doc::Sheet*> zoneSheetsNeeded(const doc::Element& drawing);
using ComposeSheet = std::function<std::optional<SheetGraphics>(const doc::Sheet& sheet)>;
CONSTRUE_DRAWING_ANNOTATE_API void fillDrawingZones(SpecContent& c, const doc::Document& d, const doc::Element& spec, const ComposeSheet& compose);

CONSTRUE_DRAWING_ANNOTATE_API bool instancePathShown(const doc::Document& d, const doc::Element& assembly, const std::string& ref,
                                            const std::function<const doc::Document*(const std::string& file)>& linked = {});

CONSTRUE_DRAWING_ANNOTATE_API std::optional<std::string> balloonNumber(const doc::Element& assembly, const SpecContent& c,
                                                                       const std::string& face);

inline constexpr int SPEC_CSV_MASS_DECIMALS = 3;

CONSTRUE_DRAWING_ANNOTATE_API std::string specificationCsv(const std::vector<SpecItem>& items);

struct PartsListAssembly {
    std::string file;
    std::string element;
    bool operator==(const PartsListAssembly&) const = default;
};
CONSTRUE_DRAWING_ANNOTATE_API std::optional<PartsListAssembly> partsListAssembly(
    const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
    const std::function<const doc::Document*(const std::string& file)>& linked);

CONSTRUE_DRAWING_ANNOTATE_API std::string exportFileStem(const doc::Document& d, const doc::Element& el);

}
using namespace contract;
}
