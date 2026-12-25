// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "app_drawing/sheet_object_tool.h"

#include <functional>
#include <string>

namespace construe::app {

class SheetMarkTool : public SheetObjectTool {
    Q_OBJECT
public:
    SheetMarkTool(DrawingView* view, SheetHost host, QObject* parent = nullptr);

    const std::string& selectedMark() const { return selected(); }
    std::string markAt(const Point2& at) const;
    std::string leaderEndAt(const Point2& at) const;
    void setEditing(std::function<bool(const std::string&, QString*)> can, std::function<bool(const std::string&)> open) {
        canEdit_ = std::move(can);
        edit_ = std::move(open);
    }

    const char* kind() const override { return "mark"; }
    std::vector<std::string> objectsAt(const Point2& at) const override;
    QString caption(const std::string& id) const override;
    std::vector<std::string> rolesOf(const std::string& id) const override;
    std::vector<std::string> objectIds() const override;
    Status moveBy(const std::string& id, const Point2& d) override;
    bool hasEditing() const override { return true; }
    bool canEdit(const std::string& id, QString* why = nullptr) const override;
    bool edit(const std::string& id) override;

    bool press(const Point2& at) override;
    void move(const Point2& at, bool leftDown) override;
    void release(const Point2& at) override;
    void paint(QPainter& p) override;
    std::string hiddenRole() const override;

protected:
    bool exists(const SheetRef& s, const std::string& id) const override;
    Status deleteObject(const std::string& id) override;

private:
    std::function<bool(const std::string&, QString*)> canEdit_;
    std::function<bool(const std::string&)> edit_;
    bool pressed_ = false, dragging_ = false;
    bool endDrag_ = false;
    Point2 pressAt_{0, 0}, dragDelta_{0, 0};
    const drawing::MarkPlacement* placement(const std::string& id) const;
};

}
