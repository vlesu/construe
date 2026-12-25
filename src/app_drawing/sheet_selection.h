// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_drawing/sheet_object_tool.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

struct SheetObjectPick {
    SheetObjectTool* tool = nullptr;
    std::string id;
    bool operator==(const SheetObjectPick&) const = default;
};

std::vector<SheetObjectPick> selectedSheetObjects(const std::vector<SheetObjectTool*>& tools);
size_t sheetSelectionSize(const std::vector<SheetObjectTool*>& tools, const DrawingView& view);
std::vector<SheetObjectPick> sheetObjectsInside(const std::vector<SheetObjectTool*>& tools, const DrawingView& view,
                                                const std::optional<Eigen::AlignedBox2d>& box);
void selectSheetObjects(const std::vector<SheetObjectTool*>& tools, const std::vector<SheetObjectPick>& picks, bool add);
std::vector<std::string> sheetGroupRoles(const std::vector<SheetObjectTool*>& tools, const DrawingView& view);

using SheetGroupResult = app_drawing::SheetGroupResult;
SheetGroupResult deleteSheetSelection(api::Session& s, const std::vector<SheetObjectTool*>& tools, const std::vector<std::string>& views);
SheetGroupResult moveSheetSelection(api::Session& s, const std::vector<SheetObjectTool*>& tools, const std::string& sheetId,
                                    const std::vector<std::string>& views, const Point2& delta);

class SheetGroupDrag : public DrawingView::Tool {
public:
    using Hooks = app_drawing::SheetGroupDragHooks;
    SheetGroupDrag(DrawingView* view, Hooks hooks) : view_(view), h_(std::move(hooks)) {}
    bool press(const Point2& at) override;
    void move(const Point2& at, bool leftDown) override;
    void release(const Point2& at) override;
    bool key(int) override { return false; }
    void paint(QPainter&) override {}
    std::string hiddenRole() const override { return {}; }
    bool dragging() const { return dragging_; }

private:
    DrawingView* view_;
    Hooks h_;
    bool pressed_ = false, dragging_ = false;
    Point2 from_{0, 0};
};

}
