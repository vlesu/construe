// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet_metal.h"

#include "api_sheet/sheet.h"

namespace construe::api_sheet {

SheetMetal::SheetMetal(api::Session& s) : s_(&s) {}

SheetMetal of(api::Session& s) {
    return SheetMetal(s);
}

const SheetMetal of(const api::Session& s) {
    return SheetMetal(const_cast<api::Session&>(s));
}

Result<RoundAllReport> SheetMetal::sheetRoundAll(const std::string& radius) {
    return api::SheetApi(*s_).sheetRoundAll(radius);
}

Result<Json> SheetMetal::shellSheetsLayout(const std::string& source, const Json& params, const std::string& assembly) const {
    return api::SheetApi(*s_).shellSheetsLayout(source, params, assembly);
}

Result<std::string> SheetMetal::shellSheets(const std::string& source, const Json& params, const std::string& assembly) {
    return api::SheetApi(*s_).shellSheets(source, params, assembly);
}

Result<Json> SheetMetal::platesLayout(const std::string& source, const Json& params) const {
    return api::SheetApi(*s_).platesLayout(source, params);
}

Result<std::string> SheetMetal::platesByPlane(const std::string& source, const Json& params, const std::string& assembly) {
    return api::SheetApi(*s_).platesByPlane(source, params, assembly);
}

Result<Json> SheetMetal::developLayout(const std::string& source, const Json& params) const {
    return api::SheetApi(*s_).developLayout(source, params);
}

Result<std::string> SheetMetal::developSheets(const std::string& source, const Json& params, const std::string& assembly) {
    return api::SheetApi(*s_).developSheets(source, params, assembly);
}

Result<Json> SheetMetal::developInstancesLayout(const std::vector<std::string>& instances, const Json& params) const {
    return api::SheetApi(*s_).developInstancesLayout(instances, params);
}

Result<std::vector<std::string>> SheetMetal::developInstances(const std::vector<std::string>& instances, const Json& params) {
    return api::SheetApi(*s_).developInstances(instances, params);
}

Status SheetMetal::setSketchSheetState(const std::string& sketch, const std::string& state) {
    return api::SheetApi(*s_).setSketchSheetState(sketch, state);
}

bool SheetMetal::generatedOutdated(const std::string& assembly) const {
    return api::SheetApi(*s_).generatedOutdated(assembly);
}

Result<FormToolBody> SheetMetal::formTool(const std::string& element) {
    return api::SheetApi(*s_).formTool(element);
}

Status SheetMetal::updateGenerated(const std::string& assembly) {
    return api::SheetApi(*s_).updateGenerated(assembly);
}

Result<std::string> SheetMetal::addWeld(const Json& def, const std::optional<std::string>& name) {
    return api::SheetApi(*s_).addWeld(def, name);
}

Result<std::vector<std::string>> SheetMetal::addFrameWelds(const std::string& frame, const Json& def) {
    return api::SheetApi(*s_).addFrameWelds(frame, def);
}

Result<std::vector<FrameNode>> SheetMetal::frameNodes(const std::string& frame) const {
    return api::SheetApi(*s_).frameNodes(frame);
}

Status SheetMetal::deleteWeld(const std::string& id) {
    return api::SheetApi(*s_).deleteWeld(id);
}

Status SheetMetal::renameWeld(const std::string& id, const std::string& name) {
    return api::SheetApi(*s_).renameWeld(id, name);
}

Result<std::vector<WeldInfo>> SheetMetal::welds() const {
    return api::SheetApi(*s_).welds();
}

Result<std::vector<WeldDisplay>> SheetMetal::weldDisplay(const kernel::TessParams& params, const std::vector<Json>& sections) const {
    return api::SheetApi(*s_).weldDisplay(params, sections);
}

Result<std::array<double, 2>> SheetMetal::weldFacePoint(const std::string& face, const std::array<double, 3>& point) const {
    return api::SheetApi(*s_).weldFacePoint(face, point);
}

const Json& SheetMetal::weldTypes() {
    return api::SheetApi::weldTypes();
}

Result<Json> SheetMetal::weldTypeTable(const std::string& standard, const std::string& joint, int offset) {
    return api::SheetApi::weldTypeTable(standard, joint, offset);
}

}
