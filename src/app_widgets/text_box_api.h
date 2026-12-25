// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "base_geom/math.h"
#include "font/font.h"
#include "sketch/data.h"
#include "sketch/result.h"
#include "app_widgets/expr_field_api.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/rich_text_field_api.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTextEdit>
#include <QToolButton>

#include <functional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

CONSTRUE_APP_WIDGETS_API std::vector<std::vector<Point2>> textPolylines(const sketch::Entity& e, const Point2& anchor);
CONSTRUE_APP_WIDGETS_API std::vector<std::vector<Point2>> sketchTextPolylines(const sketch::SketchData& s, const sketch::Entity& e,
                                                                              const sketch::SolvedState& state);
CONSTRUE_APP_WIDGETS_API std::vector<Point2> contourPolyline(const std::vector<font::Curve2>& contour);

struct TextBoxValues {
    std::string text, font;
    double heightMm = 5, angleRad = 0;
    std::vector<font::StyleSpan> styles = {};
    std::string align = {};
    bool kerning = false;
    bool styleFiles = false;
    bool exactCurves = false;
    int fallbackFonts = font::textFallbackVersion();
};

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API TextBox {
public:
    using Values = app::TextBoxValues;
    virtual ~TextBox();
    virtual QFrame* widget() = 0;
    virtual void open(const QPoint& at, const Values& v) = 0;
    virtual QTextEdit* textField() const = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void(const TextBox::Values&)> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API TextBox* createTextBox(api::Session& session, QWidget* parent);

}
