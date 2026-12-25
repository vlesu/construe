// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/feature_panel.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::app {

class ChoiceBox;

class SheetOpPanel : public FeaturePanel {
    Q_OBJECT
public:
    enum class Mode { Thicken, Trim };
    SheetOpPanel(PanelModel& model, Mode mode, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override { return surface_.has_value() || !faces_.empty(); }
    bool pick(const PickTarget& t) override;
    PickOutcome pickTree(const TreePick& p) override;
    bool picksSurfaces() const override { return true; }
    QString needed() const override { return text("ui.feature.requiredSheet"); }
    QString prompt() const override { return text(mode_ == Mode::Thicken ? "ui.wait.thicken" : "ui.wait.surfaceTrim"); }
    bool showsPicks() const override { return true; }
    std::vector<PickTarget::Kind> fieldKinds() const override { return {PickTarget::Kind::Face, PickTarget::Kind::Plane}; }
    std::vector<PickTarget> selectedTargets() const override;
    void setSurface(const std::string& id);
    void toggleFace(const std::string& name);
    const std::optional<std::string>& surface() const { return surface_; }
    const std::vector<std::string>& faces() const { return faces_; }

protected:
    void updateLabels() override;

private:
    Mode mode_;
    std::optional<std::string> surface_;
    std::vector<std::string> faces_;
    SelectionFieldWidget* sheetField_ = nullptr;
    ExprField* thickness_ = nullptr;
    ChoiceBox* side_ = nullptr;
    ChoiceBox* keep_ = nullptr;
};

}
