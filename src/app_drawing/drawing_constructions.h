// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "app_widgets/expr_field_api.h"
#include "app_drawing/sheet_object_tool.h"
#include "app_drawing/sheet_snap.h"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QWidget>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

class ConstructionTool : public SheetObjectTool {
    Q_OBJECT
public:
    ConstructionTool(DrawingView* view, SheetHost host, std::function<void(bool)> placingChanged, std::function<bool()> busy,
                     QObject* parent = nullptr);

    QWidget* bar() const { return bar_; }
    void setPlacing(const std::string& kind);
    const std::string& placingKind() const { return kind_; }
    const std::string& selectedConstruction() const { return selected(); }
    void refresh() override;
    bool escape() override;

    const char* kind() const override { return "construction"; }
    std::vector<std::string> objectsAt(const Point2& at) const override;
    bool placing() const override { return !kind_.empty(); }
    QString caption(const std::string& id) const override;
    std::vector<std::string> rolesOf(const std::string& id) const override;
    std::vector<std::string> objectIds() const override;
    Status moveBy(const std::string& id, const Point2& d) override;
    QString menuName() const override { return "consContextMenu"; }
    std::string constructionAt(const Point2& at) const;
    size_t pickedCount() const { return points_.size(); }
    const std::vector<drawing::Primitive>& previewPrimitives() const { return preview_; }
    std::optional<Point2> hoverMid() const { return hover_ ? hover_->mid : std::nullopt; }
    std::string snapKindAt(const Point2& at) const;

    bool press(const Point2& at) override;
    void move(const Point2& at, bool leftDown) override;
    void release(const Point2& at) override;
    bool key(int key) override;
    void paint(QPainter& p) override;
    std::string hiddenRole() const override { return dragging_ ? "cons:" + selected_ : std::string(); }

protected:
    bool exists(const SheetRef& s, const std::string& id) const override;
    Status deleteObject(const std::string& id) override;
    void selectionChanged() override;

private:
    struct Snap {
        std::string view;
        doc::ConstructionPoint point;
        Point2 sheet{0, 0};
        std::vector<drawing::Primitive> highlight;
        std::vector<std::string> hints;
        std::vector<drawing::Primitive> guides;
        bool isPoint = false;
        int segment = -1;
        std::optional<Point2> mid;
    };
    std::function<void(bool)> placingChanged_;
    std::function<bool()> busy_;
    QWidget* bar_ = nullptr;
    QComboBox* line_ = nullptr;
    app_widgets::ExprField* radius_ = nullptr;
    QLabel* info_ = nullptr;
    std::string kind_;
    std::vector<Snap> points_;
    std::optional<Snap> hover_;
    Point2 hoverAt_{0, 0};
    std::vector<drawing::Primitive> preview_;
    std::vector<Point2> selPoints_;
    bool pressed_ = false, dragging_ = false;
    int dragPoint_ = -1;
    Point2 pressAt_{0, 0};

    static const doc::SheetConstruction* byIdIn(const SheetRef& sh, const std::string& id);
    const drawing::ViewPlacement* placementOf(const std::string& viewId) const;
    std::optional<Snap> snapAt(const Point2& at, bool onCircle = false) const;
    std::optional<Snap> pointAt(const Point2& at, bool shift) const;
    bool directionInput() const;
    std::optional<Snap> freeAt(const Point2& at) const;
    std::optional<Snap> specialAt(const Point2& at) const;
    std::optional<Snap> inferenceAt(const Point2& at) const;
    void refineOnLine(Snap& s) const;
    void guideSources(const std::string& viewId, std::vector<sheetsnap::Source>& src, std::vector<sheetsnap::Segment>& segs) const;
    void showHint();
    doc::SheetConstruction candidate(const std::optional<Snap>& extra) const;
    size_t requiredPoints() const;
    void updatePreview();
    void finish();
    void resetPoints();
    void refreshBar();
    void prompt();
};

}
