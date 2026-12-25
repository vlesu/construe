// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_drawing/sheet_canvas.h"
#include "app_widgets/delete_source_api.h"
#include "drawing_views/graphics.h"

#include <QImage>
#include <QPainterPath>
#include <QTransform>
#include <QWidget>

#include <Eigen/Geometry>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::app {

class DrawingView : public QWidget {
    Q_OBJECT
public:
    class Tool {
    public:
        virtual ~Tool() = default;
        virtual bool press(const Point2& at) = 0;
        virtual void move(const Point2& at, bool leftDown) = 0;
        virtual void release(const Point2& at) = 0;
        virtual bool key(int key) = 0;
        virtual void paint(QPainter& p) = 0;
        virtual std::string hiddenRole() const = 0;
    };

    class ToolGroup : public Tool {
    public:
        explicit ToolGroup(std::vector<Tool*> tools) : tools_(std::move(tools)) {}
        bool press(const Point2& at) override {
            for (Tool* t : tools_)
                if (t->press(at)) {
                    owner_ = t;
                    return true;
                }
            return false;
        }
        void move(const Point2& at, bool leftDown) override {
            if (leftDown) {
                if (owner_) owner_->move(at, true);
                return;
            }
            for (Tool* t : tools_) t->move(at, false);
        }
        void release(const Point2& at) override {
            if (Tool* t = std::exchange(owner_, nullptr)) t->release(at);
        }
        bool key(int k) override {
            for (Tool* t : tools_)
                if (t->key(k)) return true;
            return false;
        }
        void paint(QPainter& p) override {
            for (Tool* t : tools_) t->paint(p);
        }
        std::string hiddenRole() const override {
            for (Tool* t : tools_)
                if (auto r = t->hiddenRole(); !r.empty()) return r;
            return {};
        }

    private:
        std::vector<Tool*> tools_;
        Tool* owner_ = nullptr;
    };

    explicit DrawingView(QWidget* parent = nullptr);
    void setTool(Tool* t) { tool_ = t; }
    void setDeleteSource(DeleteSource* s) { deleteSource_ = s; }

    void setGraphics(drawing::SheetGraphics g);
    const drawing::SheetGraphics& graphics() const { return g_; }
    void fitSheet();
    double zoom() const { return zoom_; }
    static double wheelZoomFactor(int deltaY, bool invert);
    void setInvertWheel(bool on) { invertWheel_ = on; }
    bool invertWheel() const { return invertWheel_; }
    QPointF sheetToWidget(const Point2& p) const;
    QTransform sheetTransform() const;
    Point2 widgetToSheet(const QPointF& p) const;

    Eigen::AlignedBox2d viewRect(const std::string& viewId) const;
    std::string viewAt(const Point2& p) const;
    std::vector<std::string> viewsAt(const Point2& p) const;
    std::string cutItemAt(const Point2& p) const;
    void setPressFilter(std::function<bool(const Point2&, const QPoint&, Qt::KeyboardModifiers)> f) { pressFilter_ = std::move(f); }
    void setSelectedView(const std::string& viewId);
    const std::string& selectedView() const { return selected_; }
    void toggleSelectedView(const std::string& viewId);
    void setSelectedViews(const std::vector<std::string>& ids);
    std::vector<std::string> viewsInside(const Point2& a, const Point2& b) const;
    void selectAllViews();
    const std::optional<Eigen::AlignedBox2d>& lastBand() const { return lastBand_; }
    bool lastBandAdds() const { return lastBandAdds_; }
    Eigen::AlignedBox2d rolesBox(const std::vector<std::string>& roles) const;
    void setGroupRoles(std::vector<std::string> roles);
    const std::vector<std::string>& groupRoles() const { return groupRoles_; }
    void setGroupShift(const Point2& shift);
    const std::vector<std::string>& selectedViews() const { return selection_; }
    Qt::KeyboardModifiers clickModifiers() const { return clickModifiers_; }
    bool angleSnapHeld() const { return inputModifiers_.testFlag(Qt::ShiftModifier); }
    bool noSnapHeld() const { return inputModifiers_.testFlag(Qt::ControlModifier); }
    void setSnapHint(const QString& text, const Point2& at);
    const QString& snapHint() const { return snapHint_; }
    void setDragConstraint(std::function<Point2(const std::string&, const Point2&)> f) { constrain_ = std::move(f); }
    void setDragGroup(std::function<std::vector<std::string>(const std::string&)> f) { dragGroup_ = std::move(f); }
    void setOverlay(std::vector<drawing::Primitive> prims);
    const std::vector<drawing::Primitive>& overlay() const { return overlay_; }
    void setListHover(std::vector<std::string> roles, std::string viewId = {});
    using ErrorPlace = app_drawing::SheetErrorPlace;
    void setErrorPlace(ErrorPlace place);
    const ErrorPlace& errorPlace() const { return errorPlace_; }
    const std::vector<std::string>& listHoverRoles() const { return hoverRoles_; }
    const std::string& listHoverView() const { return hoverView_; }
    void setDoubleClickHandler(std::function<bool(const Point2&)> f) { doubleClick_ = std::move(f); }
    void setToolActive(bool on) { toolActive_ = on; }
    bool toolActive() const { return toolActive_; }

signals:
    void sheetClicked(const construe::Point2& at);
    void viewDragged(const QString& viewId, const construe::Point2& delta);
    void viewsSelected();
    void cutItemDragged(const QString& viewId, const QString& key, const construe::Point2& delta);
    void contextRequested(const construe::Point2& at, const QPoint& globalPos);
    void escapePressed();
    void sheetHovered(const construe::Point2& at);

protected:
    void paintEvent(QPaintEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;

private:
    void modifiersChanged(Qt::KeyboardModifiers m);
    drawing::SheetGraphics g_;
    std::vector<QPainterPath> textPaths_;
    std::vector<QImage> images_;
    double zoom_ = 1.0;
    bool invertWheel_ = false;
    QPointF origin_;
    QPoint panFrom_;
    bool panning_ = false, fitted_ = false;
    std::vector<std::pair<std::string, Eigen::AlignedBox2d>> viewBoxes_;
    std::string selected_;
    std::vector<std::string> selection_;
    Qt::KeyboardModifiers clickModifiers_;
    Qt::KeyboardModifiers inputModifiers_;
    std::optional<Point2> lastHover_;
    std::function<Point2(const std::string&, const Point2&)> constrain_;
    std::vector<drawing::Primitive> overlay_;
    QString snapHint_;
    Point2 snapHintAt_{0, 0};
    std::optional<Eigen::AlignedBox2d> lastBand_;
    bool lastBandAdds_ = false;
    std::vector<std::string> groupRoles_;
    Point2 groupShift_{0, 0};
    std::vector<std::string> hoverRoles_;
    ErrorPlace errorPlace_;
    std::string hoverView_;
    bool toolActive_ = false;
    bool leftDown_ = false, dragging_ = false;
    bool banding_ = false;
    QPoint bandTo_;
    QPoint pressAt_;
    std::string pressView_;
    std::string pressItem_;
    std::vector<std::pair<std::string, Eigen::AlignedBox2d>> itemBoxes_;
    std::vector<std::string> dragGroupNow_;
    std::function<std::vector<std::string>(const std::string&)> dragGroup_;
    Point2 dragDelta_{0, 0};
    Tool* tool_ = nullptr;
    DeleteSource* deleteSource_ = nullptr;
    bool toolGesture_ = false;
    std::function<bool(const Point2&)> doubleClick_;
    std::function<bool(const Point2&, const QPoint&, Qt::KeyboardModifiers)> pressFilter_;
    bool doublePress_ = false;
};

}
