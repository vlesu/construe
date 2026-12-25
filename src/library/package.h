// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/document_box.h"
#include "doc/variants.h"
#include "expr/variables.h"
#include "library/library_export.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::library {

CONSTRUE_LIBRARY_API int libFormatVersion();
inline constexpr size_t LIB_ID_MAX = 128;
inline constexpr const char* LIB_SIZES_TABLE_NAME = "Типоразмеры";
inline constexpr const char* LIB_DESCRIPTION_FILE = "library-part.json";
inline constexpr const char* LIB_TEMPLATE_DEFAULT = "template.construe";
inline constexpr const char* LIB_SIZES_DEFAULT = "sizes.csv";
inline constexpr const char* LIB_ISO_COLUMN = "iso";

struct CONSTRUE_LIBRARY_API StandardRef {
    std::string code;
    std::optional<int> year;
    std::string designation;
    std::string degree = {};
    std::string sizes = {};
    std::string full() const;
};

struct Source {
    std::string standard, table, note;
};

struct CONSTRUE_LIBRARY_API Attachment {
    std::string name;
    std::string kind;
    std::string ref;
    bool flip = false;
    std::string label;
    std::string mate;
    bool optional = false;
    std::string autoRule;
    bool matchDiameter = false;
    std::string diameterKey;
    std::string diameter;
    std::string rangeMin, rangeMax;
    std::string offset;
    std::string mateType() const;
    bool cutOnly() const;
    bool v4() const;
};

struct CONSTRUE_LIBRARY_API Cut {
    using Range = std::pair<std::string, std::string>;
    std::string name, title, attachment;
    std::vector<Range> revolve;
    std::vector<std::optional<Range>> through;
    std::optional<std::array<Range, 3>> box;
    struct Disc {
        std::array<std::string, 3> center;
        std::string radius, width, axis = "x";
    };
    std::optional<Disc> disc;
    struct Prism {
        std::vector<Range> profile;
        Range z;
    };
    std::optional<Prism> prism;
    std::string patternCount, patternAngle;
    bool atPlace = false;
    bool v2() const;
    bool v3() const;
    bool v4() const;
};

struct Option {
    struct Value {
        std::string value;
        std::string label;
        std::string when;
    };
    std::string variable, title;
    std::vector<Value> values;
};

struct Description {
    std::string id, title, description;
    std::vector<std::string> section;
    std::vector<StandardRef> standards, equivalents;
    std::string icon, templateFile = LIB_TEMPLATE_DEFAULT, element, sizesFile = LIB_SIZES_DEFAULT;
    std::vector<std::string> keyVariables;
    std::string defaultSize, designation;
    bool isoAnalog = false;
    std::string kind;
    std::vector<Source> source;
    std::vector<Attachment> attachments;
    std::vector<Cut> cuts;
    Json profile;
    std::vector<Option> options;
    bool kit = false;
    int version = 0;
};

struct SizeRow {
    std::string name;
    std::vector<std::string> values;
};
struct CONSTRUE_LIBRARY_API Sizes {
    std::vector<std::string> columns;
    std::vector<SizeRow> rows;
    int column(const std::string& name) const;
};

struct Package {
    std::string dir;
    Description description;
    doc::DocumentBox templateDoc;
    std::string element;
    Sizes sizes;
    struct StandardTable {
        size_t standard = 0;
        Sizes sizes;
    };
    std::vector<StandardTable> standardTables;
    std::string fingerprint;
    std::string iconPath;
};

CONSTRUE_LIBRARY_API Result<Package> loadPackage(const std::string& dir);
CONSTRUE_LIBRARY_API std::string writeDescription(const Description& d);

CONSTRUE_LIBRARY_API const SizeRow* findRow(const Package& p, const std::string& copyRow);
CONSTRUE_LIBRARY_API std::optional<std::string> copyRowOf(const Package& p, const std::string& size,
                                                          const std::string& standard);
CONSTRUE_LIBRARY_API const Package::StandardTable* standardTable(const Package& p, const std::string& standard);
CONSTRUE_LIBRARY_API expr::VariableTable rowVariables(const Package& p, const std::string& row,
                                                      const std::map<std::string, std::string>& formulas = {});
CONSTRUE_LIBRARY_API std::string rowDesignation(const Package& p, const std::string& row);
CONSTRUE_LIBRARY_API std::string rowIso(const Package& p, const std::string& row);
CONSTRUE_LIBRARY_API std::string expandTitle(const std::string& rule, const std::string& title);

CONSTRUE_LIBRARY_API std::vector<std::string> keyValues(const Package& p, size_t k, const std::vector<std::string>& chosen);
CONSTRUE_LIBRARY_API std::optional<std::string> rowOfKeys(const Package& p, const std::vector<std::string>& keys);

CONSTRUE_LIBRARY_API std::optional<size_t> keptSize(const Package& from, const std::string& size, const Package& to,
                                                    const std::vector<size_t>& rows);
CONSTRUE_LIBRARY_API std::optional<std::string> sizeForDiameter(const Package& p, const Attachment& a,
                                                                const std::string& row, double d);

CONSTRUE_LIBRARY_API bool optionAvailable(const Package& p, const std::string& row, const Option::Value& v);
CONSTRUE_LIBRARY_API Result<std::vector<doc::InstanceOverride>> optionOverrides(
    const Package& p, const std::string& row, const std::map<std::string, std::string>& chosen);
struct DiameterOption {
    std::string value;
    std::string label;
    double diameter = 0;
    bool nearest = false;
};
CONSTRUE_LIBRARY_API std::optional<DiameterOption> optionForDiameter(const Package& p, const std::string& row,
                                                                     const std::string& variable, double d, double tol);

struct CutTool {
    std::vector<std::array<double, 2>> revolve;
    std::vector<std::optional<std::array<double, 2>>> through;
    std::optional<std::array<std::array<double, 2>, 3>> box;
    struct Disc {
        std::array<double, 3> center{};
        double radius = 0, width = 0;
        char axis = 'x';
    };
    std::optional<Disc> disc;
    struct Prism {
        std::vector<std::array<double, 2>> profile;
        std::array<double, 2> z{};
    };
    std::optional<Prism> prism;
    int count = 1;
    double angle = 360;
};
CONSTRUE_LIBRARY_API Result<CutTool> cutTool(const Package& p, const Cut& c, const std::string& row,
                                             const std::map<std::string, std::string>& formulas = {});

CONSTRUE_LIBRARY_API doc::LibraryPart embed(const Package& p);
CONSTRUE_LIBRARY_API doc::Document templateForSave(const doc::Document& d, const std::string& element,
                                                   const std::vector<std::string>& sizeColumns);
CONSTRUE_LIBRARY_API Result<std::string> savePackage(const std::string& parent, const std::string& folder,
                                                     const Description& def, const doc::Document& templateDoc,
                                                     const std::string& sizesCsv);

}
