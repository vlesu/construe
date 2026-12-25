// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_tree_api.h"
#include "app_features/feature_tree.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class FeatureTreeAdapter final : public detail::FeatureTreeFwd<FeatureTree, app::FeatureTree> {
public:
    using detail::FeatureTreeFwd<FeatureTree, app::FeatureTree>::FeatureTreeFwd;
    const app::FeatureTree& impl() const { return *this->impl_; }
};

const app::FeatureTree* implOf(const FeatureTree& t) {
    const auto* a = dynamic_cast<const FeatureTreeAdapter*>(&t);
    return a ? &a->impl() : nullptr;
}

}

FeatureTree::~FeatureTree() = default;
FeatureTree* createFeatureTree(app::PanelModel& model, QWidget* parent) { return detail::adapt<FeatureTreeAdapter>(new app::FeatureTree(model, parent)); }

QMetaObject::Connection onSolidFromSurfaceOpRequested(FeatureTree& tree, QObject* receiver,
                                                      std::function<void(const QString&, const QString&)> slot) {
    auto* impl = qobject_cast<app::FeatureTree*>(tree.treeWidget());
    return impl ? QObject::connect(impl, &app::FeatureTree::solidFromSurfaceOpRequested, receiver, std::move(slot)) : QMetaObject::Connection();
}

std::string featureTreeHoverFeature(const FeatureTree& t) {
    const auto* f = implOf(t);
    return f ? f->hoverFeature() : std::string();
}
QRect featureTreeRollbackBarRect(const FeatureTree& t) {
    const auto* f = implOf(t);
    return f ? f->rollbackBarRect() : QRect();
}
int featureTreeGapYStart(const FeatureTree& t) {
    const auto* f = implOf(t);
    return f ? f->gapYStart() : 0;
}
int featureTreeGapYEnd(const FeatureTree& t) {
    const auto* f = implOf(t);
    return f ? f->gapYEnd() : 0;
}
std::optional<int> featureTreeGapYAfter(const FeatureTree& t, const QString& featureName) {
    const auto* f = implOf(t);
    return f ? f->gapYAfter(featureName) : std::nullopt;
}
std::optional<int> featureTreeGapYBefore(const FeatureTree& t, const QString& featureName) {
    const auto* f = implOf(t);
    return f ? f->gapYBefore(featureName) : std::nullopt;
}
std::string featureTreeFaceFeature(const FeatureTree& t) {
    const auto* f = implOf(t);
    return f ? f->faceFeature() : std::string();
}
bool featureTreeSketchShown(const FeatureTree& t, const std::string& id) {
    const auto* f = implOf(t);
    return f && f->sketchShown(id);
}
void featureTreeHideReference(FeatureTree& t) {
    if (auto* f = const_cast<app::FeatureTree*>(implOf(t))) f->hideReferenceGeometry();
}
void setFeatureTreeTestMode(FeatureTree& t, bool on) {
    if (auto* f = const_cast<app::FeatureTree*>(implOf(t))) f->testMode = on;
}
bool featureTreeRollbackBarShown(const FeatureTree& t) {
    const auto* f = implOf(t);
    return f && f->rollbackBarShown();
}
QColor featureTreeRollbackBarColor(const FeatureTree& t) {
    const auto* f = implOf(t);
    return f ? f->rollbackBarColor() : QColor();
}
std::set<QString> featureTreeSelectionKeys(const FeatureTree& t) {
    const auto* f = implOf(t);
    return f ? f->selectionKeys() : std::set<QString>();
}

}
