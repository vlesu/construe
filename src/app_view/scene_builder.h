// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/scene.h"
#include "app_view/viewport.h"
#include "api_sections/sections_types.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

class SceneBuilder {
public:
    explicit SceneBuilder(api::Session& session) : s_(session) {}

    static double chordFor(double mmPerPx, double diag);
    static double acceptChordFor(double mmPerPx, double diag);
    static bool needsRetessellation(const std::vector<DrawBody>& bodies, double mmPerPx);
    static std::vector<size_t> cutFaces(const exchange::BodyMesh& m);
    static double threadRingRadius(double r, bool internal);
    static std::vector<api::Json> viewSections(const std::vector<api_sections::SectionInfo>& all, const std::optional<std::string>& editing,
                                               const api::Json* panelDef);
    SceneContent build(const SceneRequest& r) const;
    std::vector<DrawRegion> regions(const SceneRequest& r) const;
    static std::vector<DrawWeld> weldLines(const doc::Element& asmEl, const std::vector<DrawBody>& bodies);
    void addWelds(const SceneRequest& r, SceneContent& out) const;
    static QColor instanceColor(const doc::Document& d, const regen::InstanceEntry& e);
    static std::vector<DrawForceLabel> forceLabels(const regen::AssemblyState& a);

private:
    std::vector<DrawBody> assemblyBodies(const SceneRequest& r) const;
    std::vector<DrawBody> bodiesOf(const api::StateRef& ref, const QColor& color, float alpha, bool pickable,
                                   const std::string& keyPrefix, double mmPerPx, const std::vector<api::Json>* sections = nullptr) const;
    api::Session& s_;
    mutable bool sectionsPending_ = false;
};

}
