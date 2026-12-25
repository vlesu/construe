// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/annotations.h"
#include "app_view/camera.h"
#include "api_annotations/annotations_types.h"

#include <QPainter>
#include <QRectF>

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

class AnnotationOverlay : public AnnotationLayer {
public:
    void setAnnotations(std::vector<api::AnnotationInfo> a) override { items_ = std::move(a); }
    const std::vector<api::AnnotationInfo>& annotations() const override { return items_; }
    void clear() override { items_.clear(), rects_.clear(), drawn_.clear(), rest_.reset(), restRect_.reset(); }
    void setRestRoughness(std::optional<api::Json> def, bool brackets) override { rest_ = std::move(def), restBrackets_ = brackets; }
    std::optional<QRectF> restRect() const override { return restRect_; }
    QString restText() const override;
    QString restMethod() const override;
    QString restLay() const override;
    bool restBrackets() const override { return rest_ && restBrackets_; }
    void setHidden(std::set<std::string> ids) override { hidden_ = std::move(ids); }
    void paint(QPainter& p, const Camera& cam, const std::string& selected, const VisibleFn& visible = {}) override;
    static QVector3D depthProbe(const api::AnnotationInfo& a, const Camera& cam);
    std::optional<std::string> hit(const QPointF& at) const override;
    std::optional<QRectF> labelRect(const std::string& id) const override;
    std::optional<QPointF> anchorScreen(const std::string& id) const override;
    std::optional<QPointF> labelScreen(const std::string& id) const override;
    std::optional<std::string> anchorHit(const QPointF& at) const override;
    void setDragPreview(const std::string& id, const QPointF& label, std::optional<QPointF> anchor) override;
    void clearDragPreview() override { preview_.reset(); }
    static std::optional<QVector3D> labelWorld(const api::AnnotationInfo& a);

private:
    std::vector<api::AnnotationInfo> items_;
    std::vector<std::pair<std::string, QRectF>> rects_;
    std::set<std::string> hidden_;
    struct Drawn {
        QPointF anchor, label;
    };
    std::vector<std::pair<std::string, Drawn>> drawn_;
    struct Preview {
        std::string id;
        QPointF label;
        std::optional<QPointF> anchor;
    };
    std::optional<Preview> preview_;
    std::optional<api::Json> rest_;
    bool restBrackets_ = false;
    std::optional<QRectF> restRect_;
    void paintRest(QPainter& p, const QColor& c);
};

}
