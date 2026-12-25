// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_features/api_features_export.h"

#include "api/features_types.h"
#include "doc/document_fwd.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_features {

using namespace construe::api;

struct DraftFace {
    std::string name, cls;
    double minAngle = 0, maxAngle = 0;
    bool undercut = false;
};
struct DraftReport {
    std::vector<DraftFace> faces;
    std::map<std::string, int> counts;
    std::vector<std::string> undercuts;
};

class CONSTRUE_API_FEATURES_API Features {
public:
    explicit Features(Session& s);

    Result<std::string> addFeature(const Json& definition, const std::vector<Json>& aux = {});
    Status updateFeature(const std::string& id, const Json& definition, const std::vector<Json>& aux = {});
    Result<AddedFeature> addFeatureIds(const Json& definition, const std::vector<Json>& aux = {});
    Result<std::map<std::string, std::string>> updateFeatureIds(const std::string& id, const Json& definition, const std::vector<Json>& aux = {});
    Status deleteFeature(const std::string& id);
    Status rebindReferences(const std::string& id, const std::vector<Rebind>& replacements);
    Result<int> updateReferences(const std::vector<std::string>& ids);
    Status renameFeature(const std::string& id, const std::string& name);
    Status detachOwnedFeature(const std::string& id);
    Status setSuppressed(const std::string& id, bool value);
    Status moveFeature(const std::string& id, int newIndex);
    Status moveFeatures(const std::vector<std::string>& ids, int newIndex);
    Status setRollback(const doc::Rollback& r);
    Status setVisible(const std::vector<std::string>& ids, bool shown);
    Status hideReferenceGeometry();
    Result<std::string> createFolder(const std::vector<std::string>& ids, const std::string& name);
    Status renameFolder(const std::string& id, const std::string& name);
    Status setFolderMembers(const std::string& id, const std::vector<std::string>& ids);
    Status setFolderCollapsed(const std::string& id, bool collapsed);
    Status setFolderSuppressed(const std::string& id, bool value);
    Result<std::vector<std::string>> setSuppressedWithDependents(const std::vector<std::string>& ids, bool value);
    std::vector<std::string> suppressionDependents(const std::vector<std::string>& ids, bool value) const;
    Status dissolveFolder(const std::string& id);
    Result<PreviewId> previewFeature(const Json& definition, const std::optional<std::string>& editing = std::nullopt,
                                     const std::vector<Json>& aux = {});
    void cancelPreview();
    Result<Sketch3dPreview> sketch3dPreview(const PreviewId& id) const;
    Result<FeatureStatusInfo> featureStatus(const std::string& id) const;
    Result<std::vector<std::string>> draftAdjacentFaces(const Json& neutral, const std::vector<std::string>& faces, const StateRef& ref) const;
    Result<DraftReport> draftAnalysis(const Vec3& direction, double minAngle, const StateRef& ref) const;
    std::vector<std::vector<Point3>> errorPlace(const Error& e, const ErrorPlace& place) const;
    ErrorPlace errorPlaceOf(const std::string& featureId) const;
    bool featureReferenced(const std::string& featureId) const;
    Result<Json> featureDefinition(const std::string& featureId) const;
    Result<std::vector<LostReference>> lostReferences(const kernel::TessParams& params) const;
    std::vector<RemappedReference> remappedReferences(const std::string& id = {}) const;
    std::vector<std::string> visibleSketches() const;
    Result<std::vector<std::string>> holePoints(const std::string& sketchFeatureId) const;
    Result<SideMaterial> extrudeSideMaterial(const std::string& sketchFeatureId, const Json& profiles, bool reverse,
                                             const StateRef& ref) const;
    Result<ThreadFit> threadFit(const std::string& face, const StateRef& ref, const std::string& system = {}) const;

    Status setElastic(const Json& elastic);
    Result<Json> makeElastic();
    Result<Json> createSpringPart(const Json& variant, const std::optional<std::array<double, 3>>& position = std::nullopt);
    Result<Json> elasticResult() const;

    static bool isToolFeature(doc::FeatureType t);
    static bool isPatternSource(doc::FeatureType t);

private:
    Session* s_;
};

CONSTRUE_API_FEATURES_API Features of(Session& s);
CONSTRUE_API_FEATURES_API const Features of(const Session& s);

}
