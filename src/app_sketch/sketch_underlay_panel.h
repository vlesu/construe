// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/underlay_panel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "sketch/data.h"

#include <QDialog>

#include <optional>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;

namespace construe::api {
class Session;
}

namespace construe::sketch {
struct Underlay;
}

namespace construe::app {

class SketchEditor;

inline constexpr int UNDERLAY_OPACITY_MIN_PERCENT = 10;
inline constexpr int UNDERLAY_OPACITY_STEP_PERCENT = 5;

class UnderlayPanel : public QDialog {
    Q_OBJECT
public:
    UnderlayPanel(api::Session& session, SketchEditor& editor, bool testMode, QWidget* parent = nullptr);
    void refresh();
    void insertFile(const QString& path);
    void startScale();
    bool scalePending() const { return points_.has_value(); }
    void applyScale();

protected:
    void hideEvent(QHideEvent* e) override;

signals:
    void notice(const QString& text);
    void failed(const construe::Error& e);

private:
    api::Session& session_;
    SketchEditor& editor_;
    bool testMode_;
    QLabel* info_;
    QPushButton *open_, *scale_, *apply_, *remove_, *close_;
    QCheckBox* visible_;
    QSlider* opacity_;
    QLabel* opacityText_;
    QLineEdit *width_, *distance_;
    QLabel* scaleHint_;
    std::optional<std::pair<Point2, Point2>> points_;
    bool updating_ = false;
    std::optional<sketch::Underlay> current() const;
    void set(const std::optional<sketch::Underlay>& u);
    void chooseFile();
    void applyWidth();
    void applyOpacity();
    void cancelScale();
};

}
