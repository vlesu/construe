// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sketch/sketch_types.h"

#include <QFrame>

#include <optional>
#include <string>

namespace construe::api {
class Session;
}

namespace construe::app {

class ConflictPanel : public QFrame {
    Q_OBJECT
public:
    ConflictPanel(api::Session& session, QWidget* view);
    void refresh(const std::optional<api::SketchState>& state, const std::string& sketchFeature);
    void openFromIndicator(const std::optional<api::SketchState>& state, const std::string& sketchFeature);

signals:
    void undoRequested();
    void commandFailed(const construe::Error& e, const QString& text = QString());
    void constraintHovered(const std::string& constraintId);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    api::Session& session_;
    std::string signature_;
    bool redundantShown_ = false;
    bool collapsed_ = false;
    std::optional<api::SketchState> state_;
    std::string feature_;
    std::string hovered_;
    void setHovered(const std::string& id);
};

}
