// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/widgets.h"
#include "app_features/feature_panel_frame_api.h"
#include "app_features/feature_panel.h"
#include "api_assembly/assembly_state.h"

#include <QLineEdit>

namespace construe::sketch3d {
struct Curve;
struct Solution;
}

namespace construe::app {

class FrameSectionPreview : public QWidget {
public:
    explicit FrameSectionPreview(QWidget* parent = nullptr);
    void setPreview(std::optional<api::FrameProfilePreview> p);
    void setCurrent(const std::string& anchor);
    const std::optional<api::FrameProfilePreview>& preview() const { return preview_; }
    const std::string& current() const { return current_; }
    QSize sizeHint() const override { return {220, 120}; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    std::optional<api::FrameProfilePreview> preview_;
    std::string current_;
};

class FramePanel : public FeaturePanel {
    Q_OBJECT
public:
    using Group = FramePanelGroup;
    explicit FramePanel(PanelModel& model, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    QString whyNotAccept() const override;
    bool pick(const PickTarget& t) override;
    QString needed() const override;
    QString prompt() const override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget::Kind> fieldKinds() const override { return {PickTarget::Kind::SketchEntity}; }
    std::vector<PickTarget> selectedTargets() const override;
    std::vector<std::string> skeletonSketches() const;

    const std::vector<Group>& groups() const { return groups_; }
    int currentGroup() const { return current_; }
    const std::string& currentMember() const { return member_; }
    bool chooseProfile(const std::string& packageId);
    const FrameSectionPreview* sectionPreview() const { return preview_; }
    const std::pair<std::string, std::string>& currentJoint() const { return joint_; }
    Json joints() const;
    Json trims() const;
    Json plates() const;
    int currentEnd() const { return end_; }
    const std::string& currentSheet() const { return sheet_; }

protected:
    void updateLabels() override;

private:
    Group& group() { return groups_[size_t(current_)]; }
    const Group& group() const { return groups_[size_t(current_)]; }
    Json memberValue(const char* key) const;
    void setValue(const char* key, const Json& v);
    void fillProfiles();
    void fillGroups();
    void fillMembers();
    void loadFields();
    void toggleSegment(const std::string& ref, bool chain);
    std::vector<std::string> chainOf(const std::string& sketch, const std::string& entity) const;
    std::string nextGroupId() const;
    std::string defaultAnchor(const std::string& library) const;
    bool anchorSet(const Json& anchor) const;
    bool pickJoint(const std::string& sketch, const std::string& point);
    std::optional<Point3> worldPoint(const std::string& sketch, const std::string& point) const;
    const sketch3d::Solution* spaceOf(const std::string& sketch) const;
    const sketch3d::Curve* spaceCurve(const std::string& sketch, const std::string& entity) const;
    QString memberLabel(const std::string& memberId) const;
    int jointIndex() const;
    void setJointField(const char* key, const Json& v);
    void loadJoint();
    void bindPaths();
    void loadPreview();
    std::string memberId() const;
    int trimIndex() const;
    int plateIndex(const std::function<bool(const Json&)>& pred) const;
    int capIndex() const;
    int gussetIndex() const;
    std::string nextPlateId() const;
    void setTrimField(const char* key, const Json& v);
    void setCapField(const char* key, const Json& v);
    void setGussetField(const char* key, const Json& v);
    void setSheetField(const char* key, const Json& v);
    void loadEnd();
    void loadGusset();
    void loadSheets();
    QString plateLabel(const Json& p) const;
    QComboBox* newPlateMaterial(const char* name);
    void loadPlateMaterial(QComboBox* box, int k);
    void setPlateMaterial(int k, int index, QComboBox* box);
    void bindTolerance(ExprField* f, std::function<Json*()> owner, const char* param);
    void loadTolerance(ExprField* f, const Json* owner, const char* param);

    Json trims_ = Json::array(), plates_ = Json::array();
    int end_ = 1;
    std::string sheet_;
    QComboBox *end_box_, *trimMode_, *trimTo_, *cap_, *gussetPosition_, *sheet_box_, *sheetSketch_, *sheetPosition_;
    ExprField *trimGap_, *capThickness_, *capInset_, *gussetLeg1_, *gussetLeg2_, *gussetChamfer_, *gussetThickness_, *sheetThickness_;
    QCheckBox* gusset_;
    QComboBox *capMaterial_, *gussetMaterial_, *sheetMaterial_;
    QToolButton *addSheet_, *removeSheet_;
    std::vector<Group> groups_;
    int current_ = 0;
    std::string member_;
    Json joints_ = Json::array();
    std::pair<std::string, std::string> joint_;
    std::vector<std::pair<std::string, std::string>> jointPairs_;
    QLabel* jointLabel_;
    QLabel* jointPairCaption_;
    QComboBox* jointPair_;
    QComboBox *jointCorner_, *jointThrough_;
    ExprField* jointGap_;
    QToolButton* jointReset_;
    PanelSection *placementSection_ = nullptr, *jointSection_ = nullptr, *nodeSection_ = nullptr, *gussetSection_ = nullptr,
                 *endSection_ = nullptr, *sheetSection_ = nullptr;
    QToolButton *nodeButton_ = nullptr, *endButton_ = nullptr;
    bool nodeArmed_ = false;
    bool endShown_ = false;
    void showObjectSections();
    FrameSectionPreview* preview_;
    std::string previewKey_;
    QComboBox *group_, *member_box_, *profile_, *size_, *anchor_, *corner_;
    QLineEdit* search_;
    QToolButton *addGroup_, *removeGroup_, *memberReset_;
    QCheckBox *chain_, *mirror_;
    ExprField *angle_, *offsetX_, *offsetY_, *gap_;
    ExprField *bendRadius_, *bendGrip_;
    SelectionFieldWidget* segmentsLabel_;
    bool loading_ = false;
};

}
