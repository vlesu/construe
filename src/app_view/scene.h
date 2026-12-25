// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"
#include "app_view/view_types.h"
#include "api/session_types.h"
#include "api_sections/sections_types.h"
#include "doc/types.h"
#include "regen/assembly_model.h"

#include <QColor>

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

struct SceneRequest {
    enum class Mode { Part, Sketch, FeatureEdit };
    Mode mode = Mode::Part;
    std::string sketch;
    std::optional<std::string> editing;
    std::string operation;
    std::optional<std::string> preview;
    bool previewPickable = false;
    bool profilesPanel = false;
    std::string panelSketch;
    double mmPerPx = 1;
    uint64_t revision = 0;
    std::vector<api::Json> sections;
    std::map<std::string, regen::Motion3> dragMotions;
    std::map<std::string, double> stretch;
    std::set<std::string> highlight;
    bool partPlanes = false;
    std::vector<std::string> derivedRefs;
    std::vector<std::string> shownBases;
    bool unfolded = false;
    bool textured = false;
    std::optional<std::vector<std::string>> shownSketches;
};

struct SceneContent {
    std::vector<DrawBody> bodies;
    double planeHalf = 0;
    std::vector<DrawPlane> refPlanes;
    std::vector<DrawAxis> refAxes;
    std::vector<DrawCsys> csys;
    std::vector<DrawRefPoint> refPoints;
    std::vector<DrawCurve> curves;
    size_t failedFaces = 0;
    std::vector<DrawWeld> weldLines;
    DrawNestedReference nested;
    std::vector<DrawOverlap> overlaps;
    bool sectionsPending = false;
};

inline constexpr int SCENE_SECTIONS_POLL_MS = 100;

CONSTRUE_APP_VIEW_API SceneContent buildScene(api::Session& s, const SceneRequest& r);
CONSTRUE_APP_VIEW_API std::vector<DrawRegion> sceneRegions(api::Session& s, const SceneRequest& r);
CONSTRUE_APP_VIEW_API double sceneChordFor(double mmPerPx, double diag);
CONSTRUE_APP_VIEW_API double sceneAcceptChordFor(double mmPerPx, double diag);
CONSTRUE_APP_VIEW_API bool sceneNeedsRetessellation(const std::vector<DrawBody>& bodies, double mmPerPx);
CONSTRUE_APP_VIEW_API double threadRingRadius(double r, bool internal);
CONSTRUE_APP_VIEW_API std::vector<api::Json> viewSections(const std::vector<api_sections::SectionInfo>& all,
                                                          const std::optional<std::string>& editing, const api::Json* panelDef);
CONSTRUE_APP_VIEW_API std::vector<DrawWeld> weldLines(const doc::Element& asmEl, const std::vector<DrawBody>& bodies);
CONSTRUE_APP_VIEW_API QColor instanceColor(const doc::Document& d, const regen::InstanceEntry& e);
CONSTRUE_APP_VIEW_API std::vector<DrawForceLabel> forceLabels(const regen::AssemblyState& a);
CONSTRUE_APP_VIEW_API bool isolatedBody(const std::string& bodyId, const std::set<std::string>& isolated);
CONSTRUE_APP_VIEW_API void isolateScene(SceneContent& scene, const std::set<std::string>& isolated);
CONSTRUE_APP_VIEW_API void overlayFaceColors(SceneContent& scene, const std::map<std::string, QColor>& faces);

}
