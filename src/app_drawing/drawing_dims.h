// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "app_widgets/choice_box.h"
#include "app_widgets/pick_cycle.h"
#include "app_drawing/sheet_object_tool.h"
#include "app_widgets/tolerance_edit_api.h"
#include "app_widgets/pick_target.h"

#include "drawing_annotate/dimensioning.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QWidget>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

class DimensionTool : public SheetObjectTool {
    Q_OBJECT
public:
    DimensionTool(DrawingView* view, SheetHost host, std::function<void(bool)> activeChanged, QObject* parent = nullptr);

    QWidget* bar() const { return bar_; }
    bool active() const { return active_; }
    void setActive(bool on);
    void setGroupMode(const std::string& kind);
    const std::string& groupMode() const { return group_; }
    void armGroupEdit(const std::string& action);
    const std::string& groupEdit() const { return groupEdit_; }
    void setMeasuring(bool on);
    bool measuring() const { return active_ && measuring_; }
    void setMeasureChanged(std::function<void()> f) { measureChanged_ = std::move(f); }
    using MeasurePick = app_drawing::DimensionObjects::MeasurePick;
    std::vector<MeasurePick> measurePicks() const;
    const std::string& selectedDimension() const { return selected(); }
    void refresh() override;
    bool escape() override;

    const char* kind() const override { return "dimension"; }
    std::vector<std::string> objectsAt(const Point2& at) const override;
    bool placing() const override { return active_; }
    QString caption(const std::string& id) const override;
    std::vector<std::string> rolesOf(const std::string& id) const override;
    std::vector<std::string> objectIds() const override;
    Status moveBy(const std::string& id, const Point2& d) override;
    QString menuName() const override { return "dimContextMenu"; }
    void addMenuItems(const std::string& id, QMenu& menu) override;
    std::string dimensionAt(const Point2& at) const;
    std::vector<std::string> dimensionsAt(const Point2& at) const;
    std::string lastPickName() const { return picks_.empty() ? std::string() : picks_.back().e.name; }
    std::vector<std::array<std::string, 3>> linesAt(const Point2& at) const;
    void setShowUndimensioned(bool on);
    bool showUndimensioned() const { return showUndimensioned_; }
    const std::vector<drawing::DimensionPreview>& undimensioned() const { return undimensioned_; }
    bool prefetchPending() const { return prefetchArmed_; }
    const std::vector<drawing::MarkPreview>& unplacedMarks() const { return unplacedMarks_; }
    int unplacedMarkAt(const Point2& at) const;
    int undimensionedAt(const Point2& at) const;
    bool adoptUndimensioned(const Point2& at);
    std::string hoverName() const { return hover_ ? hover_->e.name : std::string(); }
    std::string hoverRef() const { return hover_ ? hover_->e.ref : std::string(); }
    std::optional<std::pair<std::string, std::string>> faceAt(const Point2& at) const;
    std::vector<std::pair<std::string, std::string>> facesAt(const Point2& at) const;
    std::vector<drawing::Primitive> partLines(const std::string& view, const std::string& instance, const std::string& face) const;

    bool press(const Point2& at) override;
    void move(const Point2& at, bool leftDown) override;
    void release(const Point2& at) override;
    void paint(QPainter& p) override;
    std::string hiddenRole() const override { return dragging_ ? "dim:" + dragId_ : std::string(); }

protected:
    bool exists(const SheetRef& s, const std::string& id) const override;
    Status deleteObject(const std::string& id) override;
    void selectionChanged() override;

private:
    std::optional<drawing::ViewEntity> arcEntityOf(const doc::SheetDimension& a) const;
    struct Pick {
        std::string view;
        drawing::ViewEntity e;
        Point2 at{0, 0};
    };
    std::function<void(bool)> activeChanged_;
    std::function<void()> measureChanged_;
    bool measuring_ = false;
    void setMode(bool on, bool measure);
    void clickMeasure(const std::optional<Pick>& ent);
    QWidget* bar_ = nullptr;
    QComboBox* type_ = nullptr;
    QFormLayout* form_ = nullptr;
    ChoiceBox* arc_[2] = {nullptr, nullptr};
    QComboBox* tolerance_ = nullptr;
    QCheckBox* break_ = nullptr;
    QCheckBox* bisector_ = nullptr;
    QCheckBox* shelf_ = nullptr;
    QCheckBox* exact_ = nullptr;
    QCheckBox* reference_ = nullptr;
    QCheckBox* notToScale_ = nullptr;
    ChoiceBox* limit_ = nullptr;
    QComboBox* sign_ = nullptr;
    QCheckBox* local_ = nullptr;
    app_widgets::ToleranceField* fit_ = nullptr;
    QLineEdit *prefix_ = nullptr, *text_ = nullptr, *suffix_ = nullptr;
    bool active_ = false;
    std::string group_;
    std::string groupEdit_;
    QPushButton *grpAdd_ = nullptr, *grpRemove_ = nullptr, *grpBase_ = nullptr;
    void groupEditClick(const Point2& at);
    std::vector<Pick> picks_;
    std::optional<Pick> hover_;
    std::vector<drawing::Primitive> preview_;
    std::optional<doc::SheetDimension> previewDim_;
    bool pressed_ = false, dragging_ = false;
    Point2 pressAt_{0, 0};
    std::string dragId_;
    std::optional<doc::SheetDimension> dragDim_;
    bool dragText_ = false;
    bool onNumber(const std::string& id, const Point2& at) const;
    bool showUndimensioned_ = false;
    std::vector<drawing::DimensionPreview> undimensioned_;
    std::vector<drawing::MarkPreview> unplacedMarks_;
    void recomputeUndimensioned();
    void schedulePrefetch();
    void prefetchStep();
    std::vector<std::string> prefetch_;
    uint64_t prefetchRevision_ = 0;
    std::string prefetchSheet_;
    bool prefetchArmed_ = false;
    static const doc::SheetDimension* dimensionIn(const SheetRef& sh, const std::string& id);
    std::optional<Pick> entityAt(const Point2& at) const;
    std::vector<Pick> entitiesAt(const Point2& at) const;
    static std::string pickKey(const Pick& p);
    PickCycle<std::string> lineCycle_;
    bool lastPickCycled_ = false;
    std::optional<doc::SheetDimension> fromPicks() const;
    void updatePreview(const Point2& at);
    void clickPlace(const Point2& at);
    void resetPicks();
    void refreshBar();
    void applyText(QLineEdit* e, const char* field);
};

}
