// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "app_widgets/expr_field_api.h"
#include "app_widgets/rich_text_field_api.h"
#include "app_drawing/sheet_object_tool.h"
#include "font/font.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QWidget>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

QString sheetNumberText(double v);

class SheetTextTool : public SheetObjectTool {
    Q_OBJECT
public:
    SheetTextTool(DrawingView* view, SheetHost host, std::function<void(bool)> placingChanged, QObject* parent = nullptr);

    QWidget* bar() const { return bar_; }
    void setPlacing(bool on);
    bool placing() const override { return placing_; }
    const std::string& selectedText() const { return selected(); }
    std::string textAt(const Point2& at) const;
    bool doubleClick(const Point2& at);
    QTextEdit* editor() const { return editor_ ? editor_->edit() : nullptr; }
    app_widgets::RichTextField* editorField() const { return editor_; }
    std::optional<std::array<Point2, 4>> frameOf(const std::string& id) const;
    void fillFonts();
    bool escape() override;

    const char* kind() const override { return "text"; }
    std::vector<std::string> objectsAt(const Point2& at) const override;
    QString caption(const std::string& id) const override;
    std::vector<std::string> rolesOf(const std::string& id) const override;
    std::vector<std::string> objectIds() const override;
    Status moveBy(const std::string& id, const Point2& d) override;
    bool hasEditing() const override { return true; }
    bool canEdit(const std::string& id, QString* why = nullptr) const override;
    bool edit(const std::string& id) override;
    int editVariant() const override;

    bool press(const Point2& at) override;
    void move(const Point2& at, bool leftDown) override;
    void release(const Point2& at) override;
    bool key(int key) override;
    void paint(QPainter& p) override;
    std::string hiddenRole() const override { return dragging_ || corner_ >= 0 ? "text:" + selected_ : std::string(); }

protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    bool exists(const SheetRef& s, const std::string& id) const override;
    Status deleteObject(const std::string& id) override;
    void selectionChanged() override;

private:
    std::function<void(bool)> placingChanged_;
    QWidget* bar_ = nullptr;
    app_widgets::RichTextField* contentField_ = nullptr;
    QTextEdit* content_ = nullptr;
    QComboBox* font_ = nullptr;
    QComboBox* height_ = nullptr;
    app_widgets::ExprField* angle_ = nullptr;
    QCheckBox* kerning_ = nullptr;
    QCheckBox* styleFiles_ = nullptr;
    QComboBox* anchor_ = nullptr;
    QCheckBox* boxFrame_ = nullptr;
    QPushButton* leader_ = nullptr;
    QPushButton* noLeader_ = nullptr;
    bool pickingLeader_ = false;
    bool leaderDrag_ = false;
    Point2 leaderTo_{0, 0};
    bool placing_ = false;
    app_widgets::RichTextField* editor_ = nullptr;
    std::string editId_;
    Point2 editAt_{0, 0}, editBox_{0, 0};
    bool pressed_ = false, dragging_ = false;
    Point2 pressAt_{0, 0}, dragDelta_{0, 0};
    bool placePressed_ = false;
    Point2 placeFrom_{0, 0}, placeTo_{0, 0};
    int corner_ = -1;
    std::array<Point2, 4> cornerFrame_{};
    Point2 cornerTo_{0, 0};

    static const doc::SheetText* textIn(const SheetRef& sh, const std::string& id);
    void openEditor(const Point2& at, const std::string& id, const std::string& text, const std::vector<font::StyleSpan>& styles,
                    const Point2& box = Point2(0, 0));
    int cornerAt(const Point2& at) const;
    std::optional<Point2> leaderEndOf(const std::string& id) const;
    std::optional<std::pair<std::string, Point2>> viewPointAt(const Point2& at) const;
    void setPickingLeader(bool on);
    std::array<Point2, 4> draggedFrame() const;
    void commitEditor();
    void closeEditor();
    void refreshBar();
    void applyField(const api::Json& def);
};

}
