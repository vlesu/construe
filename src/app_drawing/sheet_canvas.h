// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_drawing/drawings.h"
#include "api_drawing/drawing_types.h"
#include "app_drawing/app_drawing_export.h"
#include "base_geom/math.h"

#include <QPointF>

#include <functional>
#include <optional>
#include <string>
#include <vector>

class QWidget;

namespace construe::app_drawing {

class SheetObjects;

struct SheetPress {
    Point2 at{0, 0};
    int x = 0, y = 0;
    unsigned modifiers = 0;
};

struct SheetCanvasEvents {
    std::function<void(const Point2& at)> clicked;
    std::function<void(const std::string& view, const Point2& delta)> viewDragged;
    std::function<void()> viewsSelected;
    std::function<void(const std::string& view, const std::string& key, const Point2& delta)> cutItemDragged;
    std::function<void(const Point2& at, int globalX, int globalY)> contextRequested;
    std::function<void()> escapePressed;
    std::function<void(const Point2& at)> hovered;
};

struct SheetErrorPlace {
    std::vector<std::string> roles, frames;
    std::vector<Point2> crosses;
    bool empty() const { return roles.empty() && frames.empty() && crosses.empty(); }
};

struct SheetDeleteActions {
    std::function<bool()> can;
    std::function<void()> remove;
    std::function<std::string()> refusal;
};

struct SheetGroupDragHooks {
    std::function<bool(const Point2&)> grabs;
    std::function<void(const Point2&)> moved;
    std::function<void(const Point2&)> clicked;
};

class CONSTRUE_APP_DRAWING_API SheetCanvas {
public:
    virtual ~SheetCanvas();

    virtual QWidget* widget() const = 0;
    virtual void setEvents(SheetCanvasEvents events) = 0;

    virtual void setGraphics(drawing::SheetGraphics g) = 0;
    virtual const drawing::SheetGraphics& graphics() const = 0;
    virtual void fitSheet() = 0;
    virtual double zoom() const = 0;
    virtual void setInvertWheel(bool on) = 0;
    virtual Point2 sheetToWidget(const Point2& p) const = 0;
    virtual Point2 widgetToSheet(const Point2& px) const = 0;

    virtual BBox2 viewRect(const std::string& viewId) const = 0;
    virtual std::string viewAt(const Point2& p) const = 0;
    virtual std::vector<std::string> viewsAt(const Point2& p) const = 0;

    virtual void setSelectedView(const std::string& viewId) = 0;
    virtual std::string selectedView() const = 0;
    virtual void toggleSelectedView(const std::string& viewId) = 0;
    virtual void setSelectedViews(const std::vector<std::string>& ids) = 0;
    virtual std::vector<std::string> selectedViews() const = 0;
    virtual void selectAllViews() = 0;
    virtual std::optional<BBox2> lastBand() const = 0;
    virtual bool lastBandAdds() const = 0;
    virtual unsigned clickModifiers() const = 0;
    virtual void setGroupRoles(std::vector<std::string> roles) = 0;

    virtual bool angleSnapHeld() const = 0;
    virtual bool noSnapHeld() const = 0;
    virtual void setSnapHint(const std::string& text, const Point2& at) = 0;
    virtual void setDragConstraint(std::function<Point2(const std::string&, const Point2&)> f) = 0;
    virtual void setDragGroup(std::function<std::vector<std::string>(const std::string&)> f) = 0;
    virtual void setOverlay(std::vector<drawing::Primitive> prims) = 0;
    virtual void setListHover(std::vector<std::string> roles, std::string viewId) = 0;
    virtual void setErrorPlace(SheetErrorPlace place) = 0;
    virtual void setDoubleClickHandler(std::function<bool(const Point2&)> f) = 0;
    virtual void setPressFilter(std::function<bool(const SheetPress&)> f) = 0;
    virtual void setToolActive(bool on) = 0;
    virtual bool toolActive() const = 0;
    virtual void setDeleteActions(SheetDeleteActions actions) = 0;
    virtual void setTools(const std::vector<SheetObjects*>& tools, SheetGroupDragHooks hooks) = 0;
};

CONSTRUE_APP_DRAWING_API SheetCanvas* createSheetCanvas(QWidget* parent = nullptr);

CONSTRUE_APP_DRAWING_API BBox2 sheetRolesBox(const SheetCanvas& canvas, const std::vector<std::string>& roles);

CONSTRUE_APP_DRAWING_API QPointF sheetCanvasToWidget(const SheetCanvas& canvas, const Point2& p);
CONSTRUE_APP_DRAWING_API std::string sheetCanvasCutItemAt(const SheetCanvas& canvas, const Point2& p);

CONSTRUE_APP_DRAWING_API double sheetWheelZoomFactor(int deltaY, bool invert);

CONSTRUE_APP_DRAWING_API const std::vector<drawing::Primitive>& sheetCanvasOverlay(const SheetCanvas& canvas);
CONSTRUE_APP_DRAWING_API const SheetErrorPlace& sheetCanvasErrorPlace(const SheetCanvas& canvas);
CONSTRUE_APP_DRAWING_API std::string sheetCanvasSnapHint(const SheetCanvas& canvas);
CONSTRUE_APP_DRAWING_API const std::vector<std::string>& sheetCanvasListHoverRoles(const SheetCanvas& canvas);
CONSTRUE_APP_DRAWING_API const std::string& sheetCanvasListHoverView(const SheetCanvas& canvas);
CONSTRUE_APP_DRAWING_API const std::vector<std::string>& sheetCanvasGroupRoles(const SheetCanvas& canvas);

}
