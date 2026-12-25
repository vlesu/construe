// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_annotate/tables.h"
#include "app_widgets/rich_text_field_api.h"
#include "app_drawing/sheet_object_tool.h"

#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QWidget>

#include <functional>
#include <optional>
#include <string>

namespace construe::app {

class SheetTableTool : public SheetObjectTool {
    Q_OBJECT
public:
    SheetTableTool(DrawingView* view, SheetHost host, std::function<void(bool)> placingChanged, QObject* parent = nullptr);

    QWidget* bar() const { return bar_; }
    void setPlacing(bool on);
    bool placing() const override { return placing_ || !holePickView_.empty(); }
    const std::string& selectedTable() const { return selected(); }
    std::string tableAt(const Point2& at) const;
    struct CellRange {
        int row = 0, col = 0, rowSpan = 1, colSpan = 1;
    };
    std::optional<CellRange> cellRange() const;
    app_widgets::RichTextField* editorField() const { return editor_; }
    bool escape() override;
    void addBendTable(const std::string& viewId);
    void addCutTable(const std::string& viewId, const std::string& assembly);
    void addWeldTable(const std::string& viewId, const std::string& assembly);
    void addHoleTable(const std::string& viewId);
    const std::string& holePickView() const { return holePickView_; }
    void setExportCsv(std::function<void(const std::string&)> f) { exportCsv_ = std::move(f); }

    const char* kind() const override { return "table"; }
    std::vector<std::string> objectsAt(const Point2& at) const override;
    QString caption(const std::string& id) const override;
    std::vector<std::string> rolesOf(const std::string& id) const override;
    std::vector<std::string> objectIds() const override;
    Status moveBy(const std::string& id, const Point2& d) override;
    bool hasEditing() const override { return true; }
    bool canEdit(const std::string& id, QString* why = nullptr) const override;
    bool swallowsDoubleClick(const std::string& id) const override;
    bool edit(const std::string& id) override;
    int editVariant() const override;
    void addMenuItems(const std::string& id, QMenu& menu) override;

    bool press(const Point2& at) override;
    void move(const Point2& at, bool leftDown) override;
    void release(const Point2& at) override;
    bool key(int key) override;
    void paint(QPainter& p) override;
    std::string hiddenRole() const override { return dragging_ ? "table:" + selected_ : std::string(); }

protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    bool exists(const SheetRef& s, const std::string& id) const override;
    Status deleteObject(const std::string& id) override;
    void selectionChanged() override;

private:
    void addModelTable(const std::string& viewId, const std::string& assembly, bool welds = false,
                       const api::Json& holes = {});
    void finishHoleTable(const Point2& at);
    std::string holePickView_;
    std::function<void(const std::string&)> exportCsv_;
    static const doc::SheetTable* tableIn(const SheetRef& sh, const std::string& id);
    drawing::SheetTableGrid gridOf(const doc::Sheet& sh, const doc::SheetTable& t) const;
    void openEditor(int row, int col);
    void closeEditor();
    void commitEditor();
    void refreshBar();
    void apply(const api::Json& def);
    void editOp(const api::Json& op);
    void pasteClipboard();
    void bindToView(bool on);

    std::function<void(bool)> placingChanged_;
    QWidget* bar_ = nullptr;
    QLineEdit* columns_ = nullptr;
    QLineEdit* rows_ = nullptr;
    QLineEdit* height_ = nullptr;
    QCheckBox* thinBorder_ = nullptr;
    QCheckBox* mainGrid_ = nullptr;
    QWidget* nest_ = nullptr;
    QLineEdit* nestStock_ = nullptr;
    QLineEdit* nestKerf_ = nullptr;
    QLabel* nestResult_ = nullptr;
    void runNesting();
    app_widgets::RichTextField* editor_ = nullptr;
    int editRow_ = -1, editCol_ = -1;
    bool placing_ = false, placePressed_ = false;
    Point2 placeFrom_{0, 0}, placeTo_{0, 0};
    bool pressed_ = false, dragging_ = false;
    Point2 pressAt_{0, 0}, dragDelta_{0, 0};
    int anchorRow_ = -1, anchorCol_ = -1, endRow_ = -1, endCol_ = -1;
    mutable Point2 lastAt_{0, 0};
    void selectCellAt(const Point2& at, bool extend);
};

}
