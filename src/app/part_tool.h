// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/feature_dims_api.h"
#include "app_view/view.h"
#include "api/geometry_types.h"

#include <QPoint>
#include <QPointF>
#include <QRectF>

#include <map>
#include <memory>
#include <optional>

namespace construe::api {
class Session;
}

namespace construe::app {

std::vector<std::vector<QVector3D>> sketchWorldPolylines(const api::Session& session, const std::string& id);
std::vector<std::vector<Point2>> sketchEntityPolylines(const sketch::Entity& e, const sketch::SolvedState& st, const sketch::SketchData* s = nullptr);

class MainWindow;

class PartTool : public ViewportTool {
public:
    explicit PartTool(MainWindow& w) : w_(w) {}

    bool mousePress(QMouseEvent* e) override;
    bool mouseMove(QMouseEvent* e) override;
    bool mouseRelease(QMouseEvent* e) override;
    bool mouseDoubleClick(QMouseEvent* e) override;
    void paint(QPainter& p) override;
    bool keyPress(QKeyEvent* e) override;
    bool manipulating() const { return manip_; }
    bool dragging() const;
    bool cancelDrag();
    void closeFeatureDimensionField();
    std::optional<std::pair<QString, QPointF>> manipLabel() const;
    std::optional<QRectF> selectionBox() const;
    void dispatch(const PickTarget& t, const QPoint& at, Qt::KeyboardModifiers mods);
    struct ShownFeatureDim {
        FeatureLengthDim dim;
        FeatureDimScreen screen;
    };
    std::vector<ShownFeatureDim> featureDims() const;
    std::optional<size_t> featureDimAt(const QPointF& p) const;
    std::optional<size_t> featureDimLineAt(const QPointF& p) const;
    std::optional<FeatureDimPlacement> featureDimPlacement(const std::string& feature, const std::string& param) const {
        const auto it = dimPlace_.find(feature + "|" + param);
        return it == dimPlace_.end() ? std::nullopt : std::optional<FeatureDimPlacement>(it->second);
    }
    app_features::FeatureDimensionEdit* featureDimensionEdit() const { return dimEdit_.get(); }
    std::vector<std::pair<PickTarget, QPointF>> mateHandlesScreen() const;
    int hoveredMateHandle() const { return hoverHandle_; }

private:
    bool overManipulator(const QPointF& p) const;
    void paintSelection(QPainter& p);
    void paintCandidate(QPainter& p, const api::SelectionPreview& pr, const QColor& col);
    void paintSketchCurves(QPainter& p, const std::string& id, const QColor& color);
    void paintFeatureDims(QPainter& p);
    void updateMateHandles(const PickTarget& hovered, const QPoint& pos);
    int mateHandleAt(const QPointF& p) const;
    void paintMateHandles(QPainter& p);
    struct Handle {
        PickTarget target;
        int kind = 0;
        QVector3D at, point, dir;
    };
    std::vector<Handle> handles_;
    PickTarget handleFace_;
    int hoverHandle_ = -1;

    MainWindow& w_;
    QPoint press_;
    std::string dragInstance_;
    bool dragging_ = false;
    bool overFreeManip(const QPointF& p) const;
    void paintFreeManip(QPainter& p);
    bool pulling_ = false, hoverFree_ = false;
    bool boxArmed_ = false, boxing_ = false;
    QPoint boxCur_;
    std::string pmiDrag_;
    bool pmiByAnchor_ = false, pmiMoving_ = false;
    QPointF pmiL0_, pmiA0_;
    bool manip_ = false, hoverManip_ = false, rev0_ = false;
    double d0_ = 0, mmPerAxisPx_ = 1;
    QPointF axis_;
    QString text0_;
    QPointF manipCur_;
    bool dragCancelled_ = false;
    bool manipCancelled_ = false;
    bool chainRelease_ = false;
    std::optional<size_t> hoverDim_;
    std::optional<FeatureLengthDim> dimDrag_;
    FeatureDimDrag dimFrame_;
    bool dimDragging_ = false;
    double dimValue_ = 0;
    struct DimEditDeleter {
        void operator()(app_features::FeatureDimensionEdit* e) const { delete e->edit(); }
    };
    std::unique_ptr<app_features::FeatureDimensionEdit, DimEditDeleter> dimEdit_;
    std::map<std::string, FeatureDimPlacement> dimPlace_;
    std::string placeKey_;
    FeatureDimPlaceDrag placeFrame_;
    bool placing_ = false;
    void armPlacement(const FeatureLengthDim& d);
};

}
