// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/widgets.h"
#include "app_features/feature_panel.h"
#include "app_features/length_manipulator.h"
#include "app_widgets/messages.h"

class QSpinBox;
class QVBoxLayout;

namespace construe::app {

class SheetPanel : public FeaturePanel {
    Q_OBJECT
public:
    bool picksSketchCurves() const override { return picksRegions(); }
    using FeaturePanel::FeaturePanel;
    bool pick(const PickTarget& t) override;
    QString needed() const override { return txt("ui.feature.requiredSketchInTheTree"); }
    QString prompt() const override { return needed(); }

protected:
    ExprField* exprRow(const QString& label, const char* name, const char* param, QWidget* extra = nullptr);
    QToolButton* flip(const char* name, const QString& tip);
    std::string lengthUnit() const;
    std::string angleUnit() const;
    void addSettingsSection(const std::string& prefix, bool part, bool withRelief, const QString& title);
    void resetBlocks();
    void loadBlocks(const Json& def);
    void writeBlocks(Json& def) const;
    void showBlocksState();
    void addBendRows(const std::string& prefix, ExprField* radius);
    void showBendRows(bool on);
    void resetBendRows();
    void loadBendRows(const Json& def);
    void writeBendRows(Json& def) const;
    void showBendRowsState();
    void addBendSettings(const std::string& prefix, QFormLayout* form, bool featureBlock);
    void resetBendSettings();
    void loadBendSettings(const Json& def);
    void writeBendSettings(Json& def) const;
    void showBendSettingsState();
    void dropBendSetting(int bend);

public:
    QWidget* bendSettingsGroup() const { return bendGroup_; }
    int bendSettingCount() const { return int(bendCount_); }
    ExprField* stepsField() const { return steps_; }
    ExprField* pitchField() const { return pitch_; }
    QLabel* largeRadiusHint() const { return largeRadius_; }
    PanelSection* settingsSection() const { return settings_; }

protected:
    struct BlockPart {
        const char* flag = nullptr;
        const char* value = nullptr;
        bool flagDefault = false;
        QCheckBox* box = nullptr;
        ExprField* field = nullptr;
    };
    struct Block {
        const char* key = nullptr;
        bool onDefault = false;
        QCheckBox* asSheet = nullptr;
        QCheckBox* on = nullptr;
        std::vector<BlockPart> parts;
    };
    Json sheetBlock(const char* key) const;
    void loadBlock(Block& b, const Json& j, const Json& base, bool own);
    PanelSection* settings_ = nullptr;
    QFormLayout* rowsTo_ = nullptr;
    std::vector<Block> blocks_;
    bool partBlocks_ = false;
    ExprField *steps_ = nullptr, *bendRadius_ = nullptr;
    QLabel* largeRadius_ = nullptr;
    ExprField* pitch_ = nullptr;
    struct BendSetting {
        QWidget* row = nullptr;
        QSpinBox* bend = nullptr;
        QCheckBox* on = nullptr;
        ExprField *slot = nullptr, *bridge = nullptr;
    };
    void addBendSetting(int bend, const Json& perforation);
    void setBendSettings(const Json& rows);
    Json bendSettingsJson() const;
    std::vector<BendSetting> bendSettings_;
    size_t bendCount_ = 0;
    QWidget* bendGroup_ = nullptr;
    QVBoxLayout* bendRowsBox_ = nullptr;
    std::string bendPrefix_;
    bool bendFeatureBlock_ = false;
};

class SheetMetalPanel : public SheetPanel {
    Q_OBJECT
public:
    explicit SheetMetalPanel(PanelModel& model, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    std::vector<ConfirmBlocker> blockers() const override;
    bool pick(const PickTarget&) override { return false; }
    QString needed() const override { return txt("ui.feature.setThicknessAndRadius"); }
    ExprField* thicknessField() const { return thickness_; }
    ExprField* radiusField() const { return radius_; }
    ExprField* kFactorField() const { return k_; }
    bool applyMaterialDefaults();

protected:
    void updateLabels() override;

private:
    ExprField *thickness_, *radius_, *k_;
    bool recognize_ = false;
};

class SheetWallPanel : public SheetPanel {
    Q_OBJECT
public:
    explicit SheetWallPanel(PanelModel& model, QWidget* parent = nullptr);
    bool wantsBaseSketch() const override { return !editing_ && sketch_.empty(); }
    std::vector<PickTarget::Kind> fieldKinds() const override {
        if (wantsBaseSketch()) return {};
        return {PickTarget::Kind::Region};
    }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool picksRegions() const override { return true; }
    ExprField* widthField() const { return width_; }
    ChoiceBox* sideBox() const { return side_; }

protected:
    void updateLabels() override;

private:
    bool openProfile() const;
    ExprField* width_;
    ChoiceBox* side_;
    QToolButton* reverse_;
};

class SheetCornerPanel : public SheetPanel {
    Q_OBJECT
public:
    explicit SheetCornerPanel(PanelModel& model, QWidget* parent = nullptr);
    std::vector<PickTarget::Kind> fieldKinds() const override { return {PickTarget::Kind::Face}; }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    std::vector<ConfirmBlocker> blockers() const override;
    bool pick(const PickTarget& t) override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    QString needed() const override { return txt("ui.feature.requiredTwoFlanges"); }
    void setFaces(const std::vector<std::string>& faces);
    const std::vector<std::string>& faces() const { return faces_; }
    ChoiceBox* kindBox() const { return kind_; }
    QToolButton* swapButton() const { return swap_; }
    ExprField* gapField() const { return gap_; }
    ExprField* overlapField() const { return overlap_; }
    QComboBox* reliefBox() const { return relief_; }
    ExprField* reliefSizeField() const { return reliefSize_; }

protected:
    void updateLabels() override;

private:
    void showKindRows();
    std::vector<std::string> faces_;
    SelectionFieldWidget* facesLabel_;
    ChoiceBox* kind_;
    QToolButton* swap_;
    ExprField *gap_, *overlap_, *reliefSize_;
    QComboBox* relief_;
};

class SheetFlangePanel : public SheetPanel, public LengthManipulatorSource {
    Q_OBJECT
public:
    explicit SheetFlangePanel(PanelModel& model, QWidget* parent = nullptr);
    std::optional<Axis> manipulatorAxis() const override;
    std::optional<double> manipulatorValueMm() const override;
    QString manipulatorText() const override;
    bool manipulatorFlip() const override { return false; }
    void setFromManipulator(double v0, bool flip0, double along) override;
    void restoreManipulator(const QString& text, bool flip) override;
    std::vector<PickTarget::Kind> fieldKinds() const override { return {PickTarget::Kind::Edge}; }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    std::vector<ConfirmBlocker> blockers() const override;
    bool pick(const PickTarget& t) override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    QString needed() const override { return txt("ui.feature.requiredStraightWallEdge"); }
    bool takesEdgeChains() const override { return true; }
    void setEdges(const std::vector<std::string>& edges);
    const std::vector<std::string>& edges() const { return edges_; }
    ExprField* lengthField() const { return length_; }
    ExprField* angleField() const { return angle_; }
    ChoiceBox* positionBox() const { return position_; }
    void setHemMode(bool on);
    bool hemMode() const { return hem_; }
    ChoiceBox* hemTypeBox() const { return hemType_; }
    ExprField* hemGapField() const { return hemGap_; }

protected:
    void updateLabels() override;

private:
    void showHemRows();
    std::vector<std::string> edges_;
    SelectionFieldWidget* edgesLabel_;
    SelectionItems* edgeItems_;
    ExprField *length_, *angle_, *radius_, *radius2_, *offsetStart_, *offsetEnd_, *hemGap_;
    ChoiceBox *position_, *hemType_;
    QToolButton* reverse_;
    bool hem_ = false;
};

class SheetBendPanel : public SheetPanel {
    Q_OBJECT
public:
    explicit SheetBendPanel(PanelModel& model, QWidget* parent = nullptr);
    bool wantsBaseSketch() const override { return !editing_ && sketch_.empty(); }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override { return !sketch_.empty(); }
    bool pick(const PickTarget&) override { return false; }
    QString needed() const override { return txt("ui.feature.requiredSketchWithABend"); }
    ExprField* angleField() const { return angle_; }
    ExprField* radius2Field() const { return radius2_; }
    void setJogMode(bool on);
    bool jogMode() const { return jog_; }
    ExprField* jogHeightField() const { return jogHeight_; }
    ChoiceBox* jogPositionBox() const { return jogPosition_; }

protected:
    void updateLabels() override;

private:
    ExprField *angle_, *radius_, *radius2_, *jogHeight_;
    ChoiceBox* jogPosition_;
    ChoiceBox* fixed_;
    QToolButton* reverse_;
    bool jog_ = false;
};

class SheetFormPanel : public SheetPanel {
    Q_OBJECT
public:
    explicit SheetFormPanel(PanelModel& model, QWidget* parent = nullptr);
    bool wantsBaseSketch() const override { return !editing_ && sketch_.empty(); }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    std::vector<ConfirmBlocker> blockers() const override;
    bool pick(const PickTarget&) override { return false; }
    QString needed() const override { return txt("ui.feature.requiredSketchWithPoints"); }
    ChoiceBox* kindBox() const { return kind_; }
    QComboBox* partBox() const { return part_; }
    QToolButton* reverseButton() const { return reverse_; }

protected:
    void updateLabels() override;

private:
    void showKindRows();
    void takePart();
    ChoiceBox* kind_;
    ExprField *diameter_, *topDiameter_, *height_, *length_, *width_, *angle_;
    QComboBox* part_;
    QToolButton* reverse_;
    std::string brep_;
    int base_ = 0;
    std::vector<int> open_;
    QString partError_;
};

class SheetCutPanel : public SheetPanel {
    Q_OBJECT
public:
    explicit SheetCutPanel(PanelModel& model, QWidget* parent = nullptr);
    bool wantsBaseSketch() const override { return !editing_ && sketch_.empty(); }
    std::vector<PickTarget::Kind> fieldKinds() const override {
        if (wantsBaseSketch()) return {};
        return {PickTarget::Kind::Region};
    }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    std::string operation() const override { return "cut"; }
    bool picksRegions() const override { return true; }
    ChoiceBox* wallsBox() const { return walls_; }

private:
    ChoiceBox* walls_;
};

}
