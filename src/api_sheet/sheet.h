// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sheet/host.h"
#include "api_sheet/sheet_metal.h"
#include "kernel/tessellation.h"
#include "sheet/layouts.h"
#include "sheet/model.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {

using api_sheet::FormToolBody;
using api_sheet::FrameNode;
using api_sheet::RoundAllReport;
using api_sheet::WeldDisplay;
using api_sheet::WeldInfo;
using api_sheet::WELD_TYPES_PAGE;

class SheetApi {
public:
    explicit SheetApi(Session& s) : s_(s) {}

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
    Status updateWeld(const std::string& id, const Json& def);
    Status renameWeld(const std::string& id, const std::string& name);
    Result<std::vector<WeldInfo>> welds() const;
    Result<std::vector<WeldDisplay>> weldDisplay(const kernel::TessParams& params, const std::vector<Json>& sections = {}) const;
    Result<std::array<double, 2>> weldFacePoint(const std::string& face, const std::array<double, 3>& point) const;
    static const Json& weldTypes();
    static Result<Json> weldTypeTable(const std::string& standard = "", const std::string& joint = "", int offset = 0);

private:
    struct GeneratedPart {
        std::string key;
        const sheet::Model* model = nullptr;
    };
    static std::string generatedSourceKey(const doc::Document& d, const std::string& source, const regen::LinkMap* links = nullptr,
                                          const std::string& selfPath = {});
    Result<Json> writeGeneratedParts(doc::Document& nd, const std::string& asmId, const std::string& srcName, double thickness,
                                     const std::vector<GeneratedPart>& parts, std::map<std::string, std::string>* featureOf,
                                     int* removed = nullptr) const;
    Result<std::string> developInto(doc::Document& nd, const std::string& source, const Json& params, const std::string& assembly) const;
    Result<Json> writeTabSlots(doc::Document& nd, const std::string& asmId, const sheet::ShellLayout& l, const sheet::ShellParams& sp,
                               const Json& params, const std::map<std::string, std::string>& instOfWall) const;

    SheetHost& self() { return s_; }
    const SheetHost& self() const { return s_; }

    SheetHost s_;
};

}
