// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"
#include "app_view/camera.h"
#include "api/session_types.h"
#include "api_annotations/annotations_types.h"

#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector3D>

#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

class QPainter;

namespace construe::app {

CONSTRUE_APP_VIEW_API QString annotationTitle(const api::AnnotationInfo& a);
CONSTRUE_APP_VIEW_API QString fitLabelText(const api::AnnotationInfo& a);
CONSTRUE_APP_VIEW_API QVector3D annotationDepthProbe(const api::AnnotationInfo& a, const Camera& cam);
CONSTRUE_APP_VIEW_API std::optional<QVector3D> annotationLabelWorld(const api::AnnotationInfo& a);
CONSTRUE_APP_VIEW_API std::vector<api::AnnotationInfo> shownAnnotations(std::vector<api::AnnotationInfo> own,
                                                                        const std::vector<api_annotations::NestedAnnotation>& nested,
                                                                        bool partAnnotations = false);

class CONSTRUE_APP_VIEW_API AnnotationLayer {
public:
    virtual ~AnnotationLayer();
    virtual void setAnnotations(std::vector<api::AnnotationInfo> a) = 0;
    virtual const std::vector<api::AnnotationInfo>& annotations() const = 0;
    virtual void clear() = 0;
    virtual void setRestRoughness(std::optional<api::Json> def, bool brackets) = 0;
    virtual std::optional<QRectF> restRect() const = 0;
    virtual QString restText() const = 0;
    virtual QString restMethod() const = 0;
    virtual QString restLay() const = 0;
    virtual bool restBrackets() const = 0;
    virtual void setHidden(std::set<std::string> ids) = 0;
    using VisibleFn = std::function<bool(const QVector3D&)>;
    virtual void paint(QPainter& p, const Camera& cam, const std::string& selected, const VisibleFn& visible = {}) = 0;
    virtual std::optional<std::string> hit(const QPointF& at) const = 0;
    virtual std::optional<QRectF> labelRect(const std::string& id) const = 0;
    virtual std::optional<QPointF> anchorScreen(const std::string& id) const = 0;
    virtual std::optional<QPointF> labelScreen(const std::string& id) const = 0;
    virtual std::optional<std::string> anchorHit(const QPointF& at) const = 0;
    virtual void setDragPreview(const std::string& id, const QPointF& label, std::optional<QPointF> anchor) = 0;
    virtual void clearDragPreview() = 0;
};

CONSTRUE_APP_VIEW_API std::unique_ptr<AnnotationLayer> createAnnotationLayer();

}
