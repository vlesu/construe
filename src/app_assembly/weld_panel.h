// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/widgets.h"
#include "app_features/command_panel.h"
#include "app_widgets/panel_section.h"

#include <functional>

#include "base_json/json.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QWidget>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

class PanelModel;

class WeldPanel : public CommandPanel {
    Q_OBJECT
public:
    explicit WeldPanel(PanelModel& model, QWidget* parent = nullptr);
    void start(const std::optional<std::string>& editing, const Json& weld);
    Q_INVOKABLE void beginBlank() { start(std::nullopt, Json::object()); }
    const std::optional<std::string>& editing() const { return editing_; }
    void startFrame(const std::string& frame, int nodes);
    const std::optional<std::string>& frame() const { return frame_; }
    void toggleFrameNode(size_t node);
    const std::vector<size_t>& frameNodes() const { return frameNodes_; }
    void toggleFace(const std::string& ref);
    void toggleEdge(const std::string& ref);
    void togglePoint(const std::string& ref);
    void addFacePoint(const std::string& face, double u, double v);
    void removeFacePoint(size_t i);
    void setFacePointAt(size_t i, double u, double v);
    const std::vector<Json>& facePoints() const { return facePoints_; }
    const std::vector<std::string>& faces() const { return faces_; }
    const std::vector<std::string>& edges() const { return edges_; }
    const std::vector<std::string>& points() const { return points_; }
    bool spot() const;
    bool spotType() const;
    bool seamType() const;
    bool ready() const { return frame_ || (spot() ? !points_.empty() || !facePoints_.empty() : faces_.size() >= 2 || !edges_.empty()); }
    std::vector<PickTarget::Kind> fieldKinds() const override {
        if (frame_) return {PickTarget::Kind::SketchEntity};
        if (spot()) return {PickTarget::Kind::Vertex, PickTarget::Kind::Face};
        return {PickTarget::Kind::Face, PickTarget::Kind::Edge};
    }
    bool takesEdgeChains() const override { return !frame_ && !spot(); }
    std::optional<bool> edgeTaken(const std::string& name) const override {
        return std::find(edges_.begin(), edges_.end(), name) != edges_.end();
    }
    QString prompt() const override;
    QString needed() const override;
    bool canAccept() const override { return ready(); }
    QString whyNotAccept() const override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    std::vector<std::string> selectedRefs() const override;
    Json definition() const;
    QString labelText() const;
    void setRefLabeler(std::function<QString(const std::string&)> f) { labeler_ = std::move(f); }

    void retranslate();

signals:
    void accepted();
    void cancelled();
    void changed();

private:
    void fillStandards();
    void fillTypes();
    QString tableText(const Json& text) const;
    void sync();
    const Json* currentType() const;
    PanelModel& model_;
    std::optional<std::string> editing_;
    std::optional<std::string> frame_;
    std::vector<size_t> frameNodes_;
    int frameNodeCount_ = 0;
    QLabel *nodesLabel_ = nullptr, *nodesCaption_ = nullptr;
    std::vector<std::string> faces_, edges_, points_;
    std::vector<Json> facePoints_;
    PanelForm* form_ = nullptr;
    QLineEdit *faceU_ = nullptr, *faceV_ = nullptr;
    QLabel *faceULabel_ = nullptr, *faceVLabel_ = nullptr;
    SelectionFieldWidget *facesLabel_, *edgesLabel_, *pointsLabel_;
    SelectionItems *faceItems_, *edgeItems_, *pointItems_;
    ExprField* diameter_ = nullptr;
    QLabel* diameterLabel_ = nullptr;
    QComboBox *spotMode_ = nullptr, *spotPattern_ = nullptr, *group_ = nullptr;
    ExprField* spotPitch_ = nullptr;
    QLabel *spotModeLabel_ = nullptr, *spotPitchLabel_ = nullptr, *spotPatternLabel_ = nullptr, *groupLabel_ = nullptr;
    std::function<QString(const std::string&)> labeler_;
    QComboBox *standard_, *type_, *process_, *side_, *pattern_;
    QLabel *processLabel_, *legLabel_, *lengthLabel_, *pitchLabel_, *patternLabel_, *label_;
    ExprField *leg_, *length_, *pitch_;
    QCheckBox *allAround_, *field_, *removeReinforcement_, *smooth_, *intermittent_;
    QCheckBox* openLine_;
    QCheckBox *reverse_, *reverseRemoveReinforcement_, *reverseSmooth_;
    QLabel* reverseLegLabel_;
    ExprField* reverseLeg_;
    QComboBox* roughness_ = nullptr;
    QLineEdit* roughnessValue_ = nullptr;
    QLineEdit* requirement_ = nullptr;
    QLabel* requirementLabel_ = nullptr;
};

}
