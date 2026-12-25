// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/types.h"
#include "base_json/json.h"

#include <QString>

#include <map>
#include <optional>
#include <string>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QTableWidget;
class QToolButton;
class QWidget;

namespace construe::app_widgets {
class ExprField;
class SelectionField;
}

namespace construe::app {

class ChoiceBox;
struct PickTarget;

class FeaturePanelAccess {
public:
    virtual ~FeaturePanelAccess() = default;
    virtual QWidget* widget() = 0;
    virtual bool canAccept() const = 0;
    virtual Json definition() const = 0;
    virtual std::optional<std::string> editing() const = 0;
    virtual const std::map<std::string, bool>& markedParams() const = 0;
    virtual bool messageShown() const = 0;
    virtual QString needed() const = 0;
    virtual QString neededInTree() const = 0;
    virtual std::vector<PickTarget> selectedTargets() const = 0;
    virtual bool selectionPending() const = 0;
    virtual const std::string& sketch() const = 0;
    virtual QString whyNotAccept() const = 0;
};

class ExtrudePanelAccess : public virtual FeaturePanelAccess {
public:
    virtual app_widgets::ExprField* depthField() const = 0;
    virtual std::optional<double> depthMm() const = 0;
    virtual QCheckBox* draftCheck() const = 0;
    virtual QToolButton* draftOutwardButton() const = 0;
    virtual bool reversed() const = 0;
    virtual QCheckBox* secondCheck() const = 0;
    virtual QCheckBox* thinBox() const = 0;
    virtual ChoiceBox* thinSideRow() const = 0;
    virtual app_widgets::ExprField* thinThicknessField() const = 0;
};

class RevolvePanelAccess : public virtual FeaturePanelAccess {
public:
    virtual app_widgets::ExprField* angle2Field() const = 0;
    virtual app_widgets::ExprField* angleField() const = 0;
    virtual QToolButton* reverseButton() const = 0;
    virtual QCheckBox* secondCheck() const = 0;
};

class CoilPanelAccess : public virtual RevolvePanelAccess {
public:
    virtual ChoiceBox* extentBox() const = 0;
    virtual ChoiceBox* handBox() const = 0;
    virtual ChoiceBox* pathKindBox() const = 0;
    virtual QCheckBox* springBox() const = 0;
};

class EdgePanelAccess : public virtual FeaturePanelAccess {
public:
    virtual ChoiceBox* chamferMode() const = 0;
    virtual const std::vector<std::string>& edges() const = 0;
    virtual app_widgets::ExprField* endRadiusField() const = 0;
    virtual const std::vector<std::string>& excludedEdges() const = 0;
    virtual const std::vector<std::string>& faces() const = 0;
    virtual ChoiceBox* filletKind() const = 0;
    virtual QToolButton* flipButton() const = 0;
    virtual app_widgets::ExprField* midRadiusField() const = 0;
    virtual const std::vector<std::string>& middle() const = 0;
    virtual app_widgets::ExprField* secondField() const = 0;
    virtual const std::vector<std::string>& side1() const = 0;
    virtual const std::vector<std::string>& side2() const = 0;
    virtual app_widgets::ExprField* sizeField() const = 0;
    virtual ChoiceBox* transitionRow() const = 0;
    virtual QCheckBox* variableBox() const = 0;
};

class RefGeomPanelAccess : public virtual FeaturePanelAccess {
public:
    virtual std::string mode() const = 0;
    virtual app_widgets::ExprField* valueField() const = 0;
};

class SweepPanelAccess : public virtual FeaturePanelAccess {
public:
    virtual std::string guideSketch() const = 0;
    virtual const std::vector<std::string>& guideSketches() const = 0;
    virtual const std::string& pathCurve() const = 0;
    virtual const std::vector<std::string>& pathEdges() const = 0;
    virtual ChoiceBox* pathKindBox() const = 0;
    virtual app_widgets::ExprField* twistField() const = 0;
    virtual ChoiceBox* twistKindBox() const = 0;
};

class ThreadPanelAccess : public virtual FeaturePanelAccess {
public:
    virtual QCheckBox* byExpressionBox() const = 0;
    virtual QCheckBox* customBox() const = 0;
    virtual QComboBox* designationBox() const = 0;
    virtual app_widgets::ExprField* expressionDiameterField() const = 0;
    virtual app_widgets::ExprField* expressionPitchField() const = 0;
    virtual const std::string& face() const = 0;
    virtual QCheckBox* fullLength() const = 0;
    virtual app_widgets::ExprField* heightField() const = 0;
    virtual QLabel* infoLabel() const = 0;
    virtual app_widgets::ExprField* lengthField() const = 0;
    virtual QComboBox* toleranceBox() const = 0;
};

class RibPanelAccess : public virtual FeaturePanelAccess {
public:
    virtual ChoiceBox* directionRow() const = 0;
    virtual app_widgets::ExprField* draftField() const = 0;
    virtual QToolButton* flipButton() const = 0;
    virtual ChoiceBox* sideRow() const = 0;
    virtual app_widgets::ExprField* thicknessField() const = 0;
};

class TabSlotPanelAccess : public virtual FeaturePanelAccess {
public:
    virtual app_widgets::ExprField* field(const std::string& key) const = 0;
};

class GearPanelAccess : public virtual FeaturePanelAccess {
public:
    virtual bool adds() const = 0;
    virtual app_widgets::ExprField* diametralPitchField() const = 0;
    virtual const std::string& face() const = 0;
    virtual QString kind() const = 0;
    virtual QComboBox* kindBox() const = 0;
    virtual QComboBox* rackBox() const = 0;
    virtual QLabel* infoLabel() const = 0;
    virtual std::string moduleExpression() const = 0;
    virtual app_widgets::ExprField* moduleField() const = 0;
    virtual QComboBox* pitchKindBox() const = 0;
    virtual const std::vector<std::string>& sectorFaces() const = 0;
    virtual ChoiceBox* sectorKindBox() const = 0;
    virtual app_widgets::ExprField* teethField() const = 0;
};

class HolePanelAccess : public virtual FeaturePanelAccess {
public:
    virtual app_widgets::ExprField* depthField() const = 0;
    virtual QComboBox* kindBox() const = 0;
    virtual QComboBox* sizeBox() const = 0;
    virtual QComboBox* toleranceBox() const = 0;
};

class LoftPanelAccess : public virtual FeaturePanelAccess {
public:
    struct Section {
        std::string sketch;
        std::string region;
        std::string start;
    };
    virtual const std::string& centerline() const = 0;
    virtual const std::vector<std::string>& guides() const = 0;
    virtual const std::vector<Section>& sections() const = 0;
};

class ShellPanelAccess : public virtual FeaturePanelAccess {
public:
    virtual const std::vector<std::string>& faces() const = 0;
    virtual app_widgets::ExprField* thicknessField() const = 0;
};

class DraftPanelAccess : public virtual FeaturePanelAccess {
public:
    virtual app_widgets::ExprField* angleField() const = 0;
    virtual const std::vector<std::string>& faces() const = 0;
};

class PatternPanelAccess : public virtual FeaturePanelAccess {
public:
    virtual app_widgets::ExprField* angleField() const = 0;
    virtual const Json& boundaryRef() const = 0;
    virtual app_widgets::ExprField* countField(int dir = 0) const = 0;
    virtual const Json& curveRef() const = 0;
    virtual const std::vector<std::string>& features() const = 0;
    virtual app_widgets::SelectionField& field(int i) = 0;
    virtual std::string instanceLabelOf(const std::string& name) const = 0;
    virtual std::string mode() const = 0;
    virtual QString planeLabelText() const = 0;
    virtual const std::string& pointsSketch() const = 0;
    virtual const std::vector<std::string>& refPoints() const = 0;
    virtual app_widgets::ExprField* spacingField(int dir = 0) const = 0;
    virtual QTableWidget* tableWidget() const = 0;
};

}
