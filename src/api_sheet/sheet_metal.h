// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sheet/api_sheet_export.h"

#include "api/session_types.h"

#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "io_mesh/body_mesh.h"
#include "kernel/tessellation.h"
#include "sheet/model.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_sheet {

inline constexpr int WELD_TYPES_PAGE = 20;

using sheet::SHEET_BOLT_CORNER_GAP;
using sheet::SHEET_BOLT_D;
using sheet::SHEET_BOLT_FLANGE_WIDTH;
using sheet::SHEET_BOLT_PITCH;
using sheet::SHEET_DEFAULT_K;
using sheet::SHEET_TAB_CLEARANCE;
using sheet::SHEET_TAB_LENGTH;
using sheet::SHEET_TAB_PITCH;

struct RoundAllReport {
    std::string feature;
    bool created = false;
    bool changed = false;
    bool radiusChanged = false;
    std::vector<std::string> added;
    std::vector<std::string> dropped;
    struct Restored {
        std::string feature, ref, to;
    };
    struct Broken {
        std::string feature, ref;
        std::vector<std::string> paths;
    };
    std::vector<Restored> restored;
    std::vector<Broken> broken;
};

struct FormToolBody {
    std::string brep;
    int base = 0;
};

struct WeldInfo {
    std::string id, name, label;
    std::optional<Error> error;
    std::optional<Error> warning;
    double length = 0;
    double volume = 0;
};

struct FrameNode {
    int index = 0;
    std::array<double, 3> at{};
    std::vector<std::string> members;
    std::string corner;
};

struct WeldDisplay {
    std::string id;
    std::string host;
    std::vector<std::vector<Point3>> polylines;
    std::optional<exchange::BodyMesh> body;
};

struct FlatExportOptions {
    std::string element;
    std::vector<std::string> items;
    bool bendLines = true;
    bool perPart = false;
    bool segments = false;
    bool labels = false;
};
struct FlatPartInfo {
    std::string key, name;
    int loops = 0;
    double area = 0;
    std::optional<Error> warning;
};

class CONSTRUE_API_SHEET_API SheetMetal {
public:
    explicit SheetMetal(api::Session& s);

    Result<RoundAllReport> sheetRoundAll(const std::string& radius = {});
    Result<Json> shellSheetsLayout(const std::string& source, const Json& params, const std::string& assembly = {}) const;
    Result<std::string> shellSheets(const std::string& source, const Json& params, const std::string& assembly = {});
    Result<Json> platesLayout(const std::string& source, const Json& params) const;
    Result<std::string> platesByPlane(const std::string& source, const Json& params, const std::string& assembly = {});
    Result<Json> developLayout(const std::string& source, const Json& params) const;
    Result<std::string> developSheets(const std::string& source, const Json& params, const std::string& assembly = {});
    Result<Json> developInstancesLayout(const std::vector<std::string>& instances, const Json& params) const;
    Result<std::vector<std::string>> developInstances(const std::vector<std::string>& instances, const Json& params);
    Status setSketchSheetState(const std::string& sketch, const std::string& state);
    bool generatedOutdated(const std::string& assembly) const;
    Result<FormToolBody> formTool(const std::string& element);
    Status updateGenerated(const std::string& assembly);
    Result<std::string> addWeld(const Json& def, const std::optional<std::string>& name = std::nullopt);
    Result<std::vector<std::string>> addFrameWelds(const std::string& frame, const Json& def);
    Result<std::vector<FrameNode>> frameNodes(const std::string& frame) const;
    Status deleteWeld(const std::string& id);
    Status renameWeld(const std::string& id, const std::string& name);
    Result<std::vector<WeldInfo>> welds() const;
    Result<std::vector<WeldDisplay>> weldDisplay(const kernel::TessParams& params,
                                                 const std::vector<Json>& sections = {}) const;
    Result<std::array<double, 2>> weldFacePoint(const std::string& face, const std::array<double, 3>& point) const;
    static const Json& weldTypes();
    static Result<Json> weldTypeTable(const std::string& standard = "", const std::string& joint = "", int offset = 0);
    Result<std::vector<FlatPartInfo>> flatParts(const FlatExportOptions& options);
    Result<api::ExportId> exportFlatDxf(const std::string& path, const FlatExportOptions& options);
    void setFlatLabelFormat(const std::string& count, const std::string& up, const std::string& down);

private:
    api::Session* s_;
};

CONSTRUE_API_SHEET_API SheetMetal of(api::Session& s);
CONSTRUE_API_SHEET_API const SheetMetal of(const api::Session& s);

}
