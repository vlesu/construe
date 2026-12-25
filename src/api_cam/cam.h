// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_cam/api_cam_export.h"
#include "api_cam/cam_types.h"
#include "io_mesh/body_mesh.h"

#include <string>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_cam {

using namespace construe::api;

class CONSTRUE_API_CAM_API Cam {
public:
    explicit Cam(Session& s);

    Result<std::string> addMachining(const std::string& part, const std::string& machine = {});
    Result<Json> machining(const std::string& id) const;
    Status setMachining(const std::string& id, const Json& record);
    Status setMachine(const std::string& id, const std::string& machine);
    Result<std::string> addTool(const std::string& id, const std::string& tool);
    Result<CamCheck> check(const std::string& id, const std::vector<std::string>& directions = {});
    Status suggest(const std::string& id);
    Result<CamPaths> paths(const std::string& id);
    Result<CamPaths> requestPaths(const std::string& id);
    void cancelPaths();
    Result<CamSimulation> simulate(const std::string& id, int limit = 0, double step = 0.5, double tolerance = 0.05);
    Result<std::string> program(const std::string& id, int setup, const std::string& post = {}, const Json& params = Json());
    Result<std::vector<std::string>> exportPrograms(const std::string& id, const std::string& dir, const std::string& post = {});
    Status exportSetupSheet(const std::string& id, const std::string& path, const std::string& language = "ru", const std::string& png = {});
    Result<exchange::BodyMesh> partMesh(const std::string& id, double chordTol = 0.1);
    std::vector<CamLibraryItem> machines() const;
    std::vector<CamLibraryItem> tools() const;
    std::vector<CamLibraryItem> posts() const;
    Status setUserLibrary(const std::string& dir);
    Status saveToUserLibrary(const Json& item);

private:
    Session* s_;
};

CONSTRUE_API_CAM_API Cam of(Session& s);

}
