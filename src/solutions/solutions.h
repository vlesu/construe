// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "solutions/solutions_export.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "doc/variants.h"
#include "expr/quantity.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::solutions {

CONSTRUE_SOLUTIONS_API int solFormatVersion();
inline constexpr const char* SOL_DESCRIPTION_FILE = "solution.json";
inline constexpr double SOL_EQ_TOL = 1e-9;
inline constexpr double SOL_PERP_TOL = 1e-6;
inline constexpr double SOL_PROBE_MIN_VOLUME = 1e-6;
inline constexpr double SOL_PACK_GAP = 1e-3;
inline constexpr int SOL_PREVIEW_PRECISION = 6;
inline constexpr double SOL_SYNC_TOL = 1e-9;
inline constexpr double SOL_READY_TOL = 0.01;
inline constexpr double SOL_COAX_TOL = 0.01;
inline constexpr int SOL_SYNC_WAIT_MS = 60000;
inline constexpr int SOL_PATTERN_MAX = 360;
inline constexpr double SOL_TWIST_MAX = 36000;

struct DataTable {
    std::vector<std::string> columns;
    std::vector<doc::VariantRow> rows;
};

struct InputDef {
    std::string id, type, title, face;
    bool optional = false;
};
struct ChoiceDef {
    std::string id, title, type;
    std::vector<std::string> options, labels;
    std::string fromTable, fromColumn, label;
    Json defaultValue;
    std::string variants;
    std::string autoChoice, autoRow;
    struct Query {
        std::vector<std::string> kinds, columns;
        Json when = Json::array();
    };
    std::vector<Query> query;
    std::vector<std::vector<int>> optionQueries;
};
struct TableDef {
    std::string id, title;
    std::string library, file, builtin;
};

struct CONSTRUE_SOLUTIONS_API Definition {
    std::string id, title, description;
    std::vector<std::string> section;
    std::vector<InputDef> inputs;
    std::string frameFace, frameAxis, framePoint;
    std::string framePackEnd;
    std::string frameSplit;
    std::string frameEdge;
    std::string frameAlong;
    std::string frameToward;
    int formatVersion = 1;
    Json framePackEndRequired = true;
    std::optional<std::string> probe;
    std::vector<ChoiceDef> choices;
    std::vector<TableDef> tables;
    Json rules = Json::array(), outputs = Json::array();
    const InputDef* input(const std::string& id) const;
    const ChoiceDef* choice(const std::string& id) const;
    const TableDef* table(const std::string& id) const;
    bool expanded = false;
    mutable std::map<std::string, TableDef> libraryTables;
};

CONSTRUE_SOLUTIONS_API const Json& solutionSchemaJson();

CONSTRUE_SOLUTIONS_API bool isLibraryTableId(const std::string& id);

struct LibraryEntry {
    std::string id, title, standard, kind;
    std::vector<std::string> columns;
};
CONSTRUE_SOLUTIONS_API void expandQueries(Definition& def, const std::vector<LibraryEntry>& entries);
CONSTRUE_SOLUTIONS_API bool optionOffered(const ChoiceDef& c, size_t k, const std::map<std::string, Json>& values,
                                          const std::function<std::optional<std::string>(const std::string& tableId)>& kindOf);
CONSTRUE_SOLUTIONS_API bool optionOffered(const ChoiceDef& c, size_t k, const std::map<std::string, Json>& values);

struct Solution {
    std::string dir;
    Json definition;
    std::map<std::string, DataTable> files;
    std::string fingerprint;
};

CONSTRUE_SOLUTIONS_API bool newerVersion(const Json& description, int supported = solFormatVersion());
CONSTRUE_SOLUTIONS_API Result<Solution> loadSolution(const std::string& dir);
CONSTRUE_SOLUTIONS_API Status checkDefinition(const Json& definition);
CONSTRUE_SOLUTIONS_API Definition parseDefinition(const Json& definition);

struct CatalogItem {
    Solution solution;
    std::string folder, shadowedBy;
};
struct CONSTRUE_SOLUTIONS_API Catalog {
    std::vector<CatalogItem> items;
    std::vector<Error> problems;
    const CatalogItem* find(const std::string& id) const;
};
CONSTRUE_SOLUTIONS_API Catalog scan(const std::vector<std::string>& folders);

CONSTRUE_SOLUTIONS_API doc::SolutionCopy embed(const Solution& s);
CONSTRUE_SOLUTIONS_API std::map<std::string, DataTable> copyTables(const doc::SolutionCopy& c);

struct TableRow {
    std::string name;
    std::vector<std::string> texts;
    std::vector<Result<expr::Quantity>> values;
    std::string designation;
    std::map<std::string, std::string> strings;
};
struct CONSTRUE_SOLUTIONS_API TableData {
    std::string kind;
    std::vector<std::string> columns;
    std::vector<TableRow> rows;
    int column(const std::string& name) const;
};
using TableProvider = std::function<std::optional<TableData>(const std::string& tableId)>;

CONSTRUE_SOLUTIONS_API TableData fileTable(const DataTable& t);
CONSTRUE_SOLUTIONS_API TableData holesTable(const Json& holeTables);
CONSTRUE_SOLUTIONS_API TableData tapDrillsTable(const Json& holeTables,
                                              const std::function<std::optional<double>(double)>& coarsePitch);

struct Value {
    std::string name;
    expr::Quantity q;
};
struct RowPick {
    std::string rule, table, row;
};
struct CutPlan {
    std::string id, title, parts;
    int index = 0;
    int copy = 0;
    bool revolve = true;
    bool prism = false;
    std::vector<std::pair<double, double>> polygon;
    std::map<size_t, std::pair<double, double>> arcs;
    std::array<double, 6> box{};
    double twist = 0;
    double angle = 0;
    char axis = 'z';
    std::array<double, 3> origin{};
    std::string about;
    std::array<double, 2> pivot{};
    std::optional<std::array<double, 3>> thread;
    std::string fit;
    bool add = false;
};
struct PartPlan {
    std::string id, title, table, row, designation;
    double x = 0, y = 0, z = 0;
    bool in = true;
    std::map<std::string, std::string> vars;
    char axis = 'z';
    double angle = 0;
    double tilt = 0;
    std::string trim;
    std::array<double, 3> trimPoint{}, trimNormal{};
    double trimSize = 0;
};
struct FitPlan {
    std::string id, title, input, field;
};
struct Plan {
    std::vector<Value> values;
    std::vector<RowPick> rows;
    std::vector<CutPlan> cuts;
    std::vector<PartPlan> parts;
    std::vector<FitPlan> fits;
    std::optional<Error> error;
    std::vector<Error> warnings;
    std::map<std::string, std::string> autoValues;
    bool packEndRequired = false;
};

CONSTRUE_SOLUTIONS_API std::map<std::string, Json> choiceValues(const Definition& def, const Json& stored);
CONSTRUE_SOLUTIONS_API std::vector<std::pair<std::string, std::string>> choiceOptions(
    const Definition& def, const ChoiceDef& c, const std::map<std::string, Json>& values, const TableProvider& tables);

CONSTRUE_SOLUTIONS_API bool isTypeChoice(const Definition& def, const ChoiceDef& c);
CONSTRUE_SOLUTIONS_API Json resetDependentChoices(const Definition& def, const Json& stored, const std::string& changed,
                                                  const TableProvider& tables);

using PackMeasure = std::function<Result<std::vector<Value>>(double probeRadius)>;

CONSTRUE_SOLUTIONS_API bool nearestFree(const Plan& p);
CONSTRUE_SOLUTIONS_API Plan evaluate(const Definition& def, const Json& storedChoices,
                                     const std::vector<Value>& inputMeasures, const TableProvider& tables,
                                     const PackMeasure& pack);
CONSTRUE_SOLUTIONS_API bool packEndRequired(const Definition& def, const Json& storedChoices, const TableProvider& tables);

struct RecordedWhen {
    std::string choice, op = "=", value;
};
struct RecordedWhere {
    std::string column, op, expr;
};
struct RecordedRule {
    std::string kind;
    std::string name, expr;
    std::string table, column, op, order;
    std::vector<RecordedWhere> where;
    std::string orderColumn;
    std::vector<RecordedWhen> when;
    bool nearest = false;
};
struct RecordedOutput {
    std::string kind;
    std::string title;
    std::string parts, tool, geometry;
    std::string table, row, z, direction = "in";
    std::vector<RecordedWhen> when;
    std::string threadD, threadPitch, threadLength;
    std::string fit;
    std::string x, y;
    std::string axis;
    std::string zFrom, zTo, twist;
    std::string patternCount, patternAngle;
};
struct Recording {
    std::string id, title, description;
    std::vector<std::string> section;
    std::vector<InputDef> inputs;
    std::string packEnd;
    std::optional<std::string> probe;
    std::vector<ChoiceDef> choices;
    std::vector<TableDef> tables;
    std::map<std::string, std::string> csv;
    std::vector<RecordedRule> rules;
    std::vector<RecordedOutput> outputs;
};

CONSTRUE_SOLUTIONS_API Result<Json> recordDefinition(const Recording& r);
CONSTRUE_SOLUTIONS_API Result<std::map<std::string, DataTable>> recordedTables(const Recording& r);
CONSTRUE_SOLUTIONS_API Result<std::string> saveSolution(const std::string& parent, const std::string& folder,
                                                        const Json& definition,
                                                        const std::map<std::string, std::string>& files = {},
                                                        bool replace = false);
CONSTRUE_SOLUTIONS_API Result<Recording> recordingOf(const Solution& s);

}
