// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/widgets.h"
#include "app_features/feature_panel_api.h"
#include "app_widgets/captions.h"
#include "app_widgets/check_list.h"
#include "app_features/feature_panel_access.h"
#include "app_widgets/messages.h"
#include "app_widgets/choice_box.h"
#include "app_features/command_panel.h"
#include "app_features/length_manipulator.h"
#include "app_widgets/pick_target.h"
#include "doc/types.h"
#include "base_json/json.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "api/features_types.h"
#include "gear/involute.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include "app_widgets/panel_section.h"
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QPointer>
#include <QTimer>
#include <QTableWidget>
#include <QToolButton>
#include <QWidget>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>
#include <string>

namespace construe::api {
class Session;
}

#ifdef _MSC_VER
#pragma warning(disable : 4250)
#endif

namespace construe::app {

class PanelModel;

class FeaturePanel : public CommandPanel, public virtual FeaturePanelAccess {
    Q_OBJECT
public:
    using TreePick = FeaturePanelTreePick;
    using Carry = FeaturePanelCarry;
    enum class Profiles { Shown, Hidden };
    FeaturePanel(PanelModel& model, const QString& title, QWidget* parent = nullptr, Profiles profiles = Profiles::Shown);

    QWidget* widget() override { return this; }
    std::vector<PickTarget> selectedTargets() const override { return CommandPanel::selectedTargets(); }
    QString whyNotAccept() const override { return CommandPanel::whyNotAccept(); }
    virtual void startNew(const std::optional<std::string>& sketch) = 0;
    virtual void startEdit(const std::string& featureId) = 0;
    virtual Json definition() const = 0;
    void beginNew(const std::optional<std::string>& sketch);
    Q_INVOKABLE void beginBlank() { beginNew(std::nullopt); }
    void beginEdit(const std::string& featureId);
    Json fullDefinition() const;
    bool tolerancesValid() const;
    QString toleranceError() const;
    const std::vector<DimensionField*>& dimensionFields() const { return dims_; }
    bool canAccept() const override { return !sketch_.empty() && (!regions_ || !regions_->empty()); }
    void focusFirst();
    virtual std::vector<Json> aux() const { return {}; }
    virtual bool selectionPending() const { return false; }
    virtual SelectionField* lastField() { return nullptr; }
    void selectionChanged() { changed(); }
    api::StateRef selectionState() const;
    virtual void setSketch(const std::string& sketchId);
    virtual bool wantsBaseSketch() const { return false; }
    virtual bool pick(const PickTarget&) { return false; }
    virtual bool takesContextPick(const PickTarget&) const { return false; }
    QString needed() const override;
    QString prompt() const override;
    virtual PickOutcome pickTree(const TreePick&) { return PickOutcome::NotTaken; }
    virtual QString neededInTree() const { return needed(); }
    virtual bool picksRegions() const { return false; }
    virtual bool picksSurfaces() const { return false; }
    virtual bool picksSketchCurves() const { return false; }
    void toggleRegion(const std::string& sketchId, const std::string& regionId);
    bool pickProfileSketch(const PickTarget& t);
    const std::string& sketch() const override { return sketch_; }
    void retranslateTitle(const QString& from, const QString& to);
    const std::optional<std::vector<std::string>>& regions() const { return regions_; }

    std::optional<std::string> editing() const override { return editing_; }
    Carry carry() const;
    void adopt(const Carry& c);
    void clearEditing() { editing_.reset(); }
    bool previewTimerActive() const { return previewTimer_.isActive(); }
    QTimer* previewTimerForTest() { return &previewTimer_; }
    virtual std::string operation() const;
    void setPreviewMessage(const QString& text, bool error);
    void markPreviewFields(const std::vector<regen::Message>& messages);
    const std::map<std::string, bool>& markedParams() const override { return marked_; }
    std::vector<std::pair<std::string, QWidget*>> paramFields() const;
    bool messageShown() const override;
    bool messageHovered() const;
    SelectionFieldWidget* addSelectionField(const QString& name, const QString& label, const QString& prompt, std::function<void(int)> onRemove);
    QListWidget* targetsList() const { return targets_; }
    std::vector<std::string> targets() const;

signals:
    void accepted();
    void cancelled();
    void previewRequested();
    void messageHoverChanged();

protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    void changed();
    virtual void updateLabels();
    virtual void profileSketchChanged() {}
    void refreshLabels();
    void updateOperationTitle(const Json& definition);
    void setOperation(const std::string& op);
    void defaultOperation();
    ExprField* newExprField(std::optional<expr::Dim> dim = std::nullopt);
    ExprField* newDimensionField(const std::string& param, std::optional<expr::Dim> dim = std::nullopt);
    ExprField* newPlainDimensionField(const std::string& param, std::optional<expr::Dim> dim = std::nullopt);
    DimensionField* wrapDimension(const std::string& param, QWidget* value,
                                  DimensionField::Tolerance tolerance = DimensionField::Tolerance::With);
    static QWidget* dimRow(QWidget* value);
    static QWidget* dimRow(ExprField* value) { return dimRow(value->widget()); }
    ExprField* newNumberField(std::optional<expr::Dim> dim = std::nullopt);
    void bindParam(QWidget* field, std::vector<std::string> params);
    void bindParam(ExprField* field, std::vector<std::string> params) { bindParam(field->widget(), std::move(params)); }
    void bindParam(SelectionFieldWidget* field, std::vector<std::string> params) {
        bindParam(field->widget(), std::move(params));
    }
    void rebindParam(QWidget* field, std::vector<std::string> params);
    void loadTolerances(const Json& def);
    std::vector<DimensionField*> dims_;
    std::map<std::string, bool> marked_;
    std::map<QWidget*, QMetaObject::Connection> markEdits_;
    std::vector<std::pair<std::string, QWidget*>> bound_;
    std::vector<QPointer<QWidget>> markedRows_;
    void clearPreviewMark(QWidget* value);
    static void showExprState(ExprField* field, std::optional<expr::Dim> dim);

    PanelModel& model_;
    std::optional<std::string> editing_;
    std::string sketch_;
    std::optional<std::vector<std::string>> regions_;
    Json profilesJson() const;
    void loadProfiles(const doc::Profiles& p);
    QLabel* title_;
    PanelHeader* header_ = nullptr;
    QLabel* banner_;
    bool bannerHovered_ = false;
    SelectionFieldWidget* profiles_;
    SelectionItems* profileItems_;
    std::vector<SelectionItem> profileLabels_;
    void removeProfileItem(int i);
    PanelForm* form_;
    PanelScroll* scroll_ = nullptr;
    ChoiceBox* ops_;
    QCheckBox* outside_ = nullptr;
    QLayout* buildOperationRow();
    PanelSection* addSectionOf(const QString& name, const char* titleKey, std::initializer_list<QWidget*> rows,
                               PanelSection* in = nullptr);
    void buildTargetsRow();
    void loadTargets(const std::vector<std::string>& selected);
    bool assemblyMode() const;
    CheckList* targets_ = nullptr;
    QPushButton* ok_;
    QPushButton* cancel_;
    void updateAccept();
    void afterBegin();
    void connectEnter();
    QTimer previewTimer_;
    QString baseTitle_;
};

PanelPreselection panelPreselection(const std::vector<PickTarget>& pre, const FeaturePanel& panel, bool partInContext);

class ExtrudePanel : public FeaturePanel, public LengthManipulatorSource, public virtual ExtrudePanelAccess {
    Q_OBJECT
public:
    explicit ExtrudePanel(PanelModel& model, QWidget* parent = nullptr);
    bool wantsBaseSketch() const override { return !editing_ && sketch_.empty(); }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    ExprField* depthField() const override { return depth_; }
    std::vector<PickTarget::Kind> fieldKinds() const override;
    std::optional<double> depthMm() const override;
    bool symmetric() const;
    bool reversed() const override;
    void setDepthFromManipulator(double mm, bool flipDirection);
    QString depthText() const;
    void restoreDepth(const QString& text, bool reversed);
    std::optional<Axis> manipulatorAxis() const override;
    std::optional<double> manipulatorValueMm() const override { return depthMm(); }
    QString manipulatorText() const override { return depthText(); }
    bool manipulatorFlip() const override { return reversed(); }
    void setFromManipulator(double v0, bool flip0, double along) override;
    void restoreManipulator(const QString& text, bool flip) override { restoreDepth(text, flip); }
    double manipulatorScale() const override { return symmetric() ? 2 : 1; }
    bool upToMode() const;
    bool takesContextPick(const PickTarget& t) const override;
    bool pick(const PickTarget& t) override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    QString needed() const override;
    QString prompt() const override { return text("ui.wait.profile"); }
    PickOutcome pickTree(const TreePick& p) override;
    bool picksRegions() const override { return true; }
    bool picksSketchCurves() const override { return true; }
    bool picksSurfaces() const override;
    bool canAccept() const override;

protected:
    void updateLabels() override;

private:
    bool takeSurface(const std::string& feature);
    QComboBox* endType_;
    ExprField* depth_;
    QWidget* depthLabel_ = nullptr;
    QToolButton* reverse_;
    bool reverseTouched_ = false;
    bool opTouched_ = false;
    bool endTouched_ = false;
    void sheetCutDefault();
    std::string sheetCutMode_;
    void autoDirection();
    void updateEndTypes();
    void autoOperation(bool sideChanged);
    void updateTitle();
    QLayout* opRow_ = nullptr;
    void applyAssemblyMode(const std::vector<std::string>& targets);
    ExprField* tabLeft_ = nullptr;
    ExprField* tabRight_ = nullptr;
    QLayout* tabLeftRow_ = nullptr;
    QLayout* tabRightRow_ = nullptr;
    QCheckBox* thin_ = nullptr;
    ExprField* thinThickness_ = nullptr;
    QWidget* thinThicknessRow_ = nullptr;
    ChoiceBox* thinSide_ = nullptr;
    void updateThinRows();
    ExprField* startOffset_ = nullptr;
    QCheckBox* second_ = nullptr;
    ExprField* depth2_ = nullptr;
    QWidget* depth2Row_ = nullptr;
    QCheckBox* draft_ = nullptr;
    ExprField* draftAngle_ = nullptr;
    QToolButton* draftOutward_ = nullptr;
    QWidget* draftRow_ = nullptr;
    Json startFrom_;
    QCheckBox* startFromBox_ = nullptr;
    SelectionFieldWidget* startLabel_ = nullptr;
    PickTarget startTarget_;
    QComboBox* end2Type_ = nullptr;
    QWidget* end2TypeRow_ = nullptr;
    SelectionFieldWidget* end2Label_ = nullptr;
    std::vector<std::pair<PickTarget, Json>> end2To_;
    ExprField* end2Offset_ = nullptr;
    QWidget* end2OffsetRow_ = nullptr;
    QCheckBox* draft2_ = nullptr;
    ExprField* draft2Angle_ = nullptr;
    QToolButton* draft2Outward_ = nullptr;
    QWidget* draft2Row_ = nullptr;
    bool draft2Linked_ = true;
    void syncDraft2();
    bool pickStart(const PickTarget& t);
    bool pickEnd2(const PickTarget& t);
    void updateFeat001Rows();
public:
    QCheckBox* secondCheck() const override { return second_; }
    QCheckBox* draftCheck() const override { return draft_; }
    QToolButton* draftOutwardButton() const override { return draftOutward_; }
    QCheckBox* thinBox() const override { return thin_; }
    ExprField* thinThicknessField() const override { return thinThickness_; }
    ChoiceBox* thinSideRow() const override { return thinSide_; }
private:
    bool tabFieldsShown() const;
    void updateTabRows();
    SelectionFieldWidget* upToLabel_ = nullptr;
    SelectionItems* upToItems_ = nullptr;
    std::vector<std::pair<PickTarget, Json>> upTo_;
    ExprField* upToOffset_ = nullptr;
    QWidget* upToOffsetRow_ = nullptr;
    void updateUpToRows();
};

class RevolvePanel : public FeaturePanel, public LengthManipulatorSource, public virtual RevolvePanelAccess {
    Q_OBJECT
public:
    explicit RevolvePanel(PanelModel& model, QWidget* parent = nullptr);
    bool wantsBaseSketch() const override { return !editing_ && sketch_.empty(); }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override {
        return FeaturePanel::canAccept() && !axisSel_.pending() && (!axisDatum_.empty() || !axisLine_.empty() || !axisAux_.empty() || !axisRef_.is_null());
    }
    std::vector<Json> aux() const override { return axisAux_; }
    bool selectionPending() const override { return axisSel_.pending(); }
    SelectionField* lastField() override { return lastAxis_ ? axisSel_.get() : nullptr; }
    void setSketch(const std::string& sketchId) override;
    void setAxisDatum(const std::string& axis);
    void setAxisLine(const std::string& lineId);
    void applyAssemblyRevolve(const std::vector<std::string>& targets);

private:
    QLayout* revolveOpRow_ = nullptr;
    QCheckBox* thin_ = nullptr;
    ExprField* thinThickness_ = nullptr;
    QWidget* thinThicknessRow_ = nullptr;
    ChoiceBox* thinSide_ = nullptr;
    void updateThinRows();

public:
    bool pick(const PickTarget& t) override;
    bool takesContextPick(const PickTarget& t) const override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    QString needed() const override;
    QString prompt() const override { return text("ui.wait.profile"); }
    PickOutcome pickTree(const TreePick& p) override;
    bool picksRegions() const override { return true; }
    bool picksSketchCurves() const override { return true; }
    ExprField* angleField() const override { return angle_; }
    ChoiceBox* angleTypeBox() const { return angleType_; }
    ExprField* angle2Field() const override { return angle2_; }
    std::optional<Axis> manipulatorAxis() const override;
    std::optional<double> manipulatorValueMm() const override;
    QString manipulatorText() const override { return angle_->widget()->text(); }
    bool manipulatorFlip() const override { return reverse_->isChecked(); }
    void setFromManipulator(double v0, bool flip0, double along) override;
    void restoreManipulator(const QString& text, bool flip) override;
    double manipulatorScale() const override;
    bool manipulatorAngular() const override { return true; }
    std::optional<std::pair<Point3, Vec3>> axisWorld() const;

private:
    struct TurnFrame {
        Point3 base;
        Vec3 dir;
        double radius = 0;
    };
    std::optional<TurnFrame> turnFrame() const;

public:
    QToolButton* reverseButton() const override { return reverse_; }
    QCheckBox* secondCheck() const override { return second_; }

protected:
    void updateLabels() override;
    Json axisJson() const;
    void loadAxis(const Json& axis);
    void defaultAxis();
    void updateAngleRow();
    void profileSketchChanged() override;

    bool pickAxis(const PickTarget& t);
    void adoptAxis();

    std::string axisDatum_, axisLine_;
    std::vector<Json> axisAux_;
    std::optional<std::pair<Point3, Vec3>> axisAuxPreview_;
    Json axisRef_;
    std::optional<PickTarget> axisRefTarget_;
    void clearAxis();
    QString axisAuxLabel_;
    SelectionFieldValue axisSel_;
    std::map<std::string, PickTarget> axisTargets_;
    bool lastAxis_ = false;
    SelectionFieldGroupValue profileAxis_;
    void syncProfileAxis();
    QLayout* angleRow_ = nullptr;
    bool angleRows_ = true;
    SelectionFieldWidget* axis_;
    SelectionItems* axisItems_;
    ChoiceBox* angleType_;
    ExprField* angle_;
    QToolButton* reverse_;
    QCheckBox* second_;
    ExprField* angle2_;
    QLayout* angle2Row_ = nullptr;
};

class CoilPanel : public RevolvePanel, public virtual CoilPanelAccess {
    Q_OBJECT
public:
    explicit CoilPanel(PanelModel& model, QWidget* parent = nullptr);
    std::optional<Axis> manipulatorAxis() const override;
    std::optional<double> manipulatorValueMm() const override;
    QString manipulatorText() const override;
    bool manipulatorFlip() const override { return false; }
    void setFromManipulator(double v0, bool flip0, double along) override;
    void restoreManipulator(const QString& text, bool flip) override;
    double manipulatorScale() const override { return 1; }
    bool manipulatorAngular() const override { return false; }
    ChoiceBox* pathKindBox() const override { return pathKind_; }

signals:
    void pathKindChosen(bool helix);

public:
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    ExprField* pitchField() const { return pitch_; }
    ChoiceBox* extentBox() const override { return extent_; }
    ExprField* extentField() const { return value_; }
    ChoiceBox* handBox() const override { return hand_; }
    ExprField* startAngleField() const { return start_; }
    QCheckBox* springBox() const override { return spring_; }

protected:
    void updateLabels() override;

private:
    ExprField *pitch_, *value_, *start_;
    ChoiceBox *extent_, *hand_;
    QCheckBox* spring_ = nullptr;
    ChoiceBox* pathKind_ = nullptr;
};

class EdgePanel : public FeaturePanel, public LengthManipulatorSource, public virtual EdgePanelAccess {
    Q_OBJECT
public:
    EdgePanel(PanelModel& model, bool fillet, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    void setEdges(const std::vector<std::string>& edges);
    void setFaces(const std::vector<std::string>& faces);
    void toggleEdge(const std::string& name);
    void toggleFace(const std::string& name);
    const std::vector<std::string>& edges() const override { return edges_; }
    const std::vector<std::string>& faces() const override { return faces_; }
    const std::vector<std::string>& excludedEdges() const override { return excluded_; }
    bool pick(const PickTarget& t) override;
    QString needed() const override { return txt("ui.main.requiredEdge"); }
    QString prompt() const override { return text("ui.wait.edges"); }
    bool showsPicks() const override { return true; }
    std::vector<PickTarget::Kind> fieldKinds() const override { return {PickTarget::Kind::Edge, PickTarget::Kind::Face}; }
    bool takesEdgeChains() const override { return true; }
    std::optional<bool> edgeTaken(const std::string& name) const override;
    std::vector<PickTarget> selectedTargets() const override;
    ExprField* sizeField() const override { return size_; }
    bool fillet() const { return fillet_; }
    bool autoRound() const { return autoRound_; }
    void previewResult(const api::PreviewResult& r);
    QLabel* sizeFitHint() const { return fitHint_; }
    std::optional<Axis> manipulatorAxis() const override;
    std::optional<double> manipulatorValueMm() const override;
    QString manipulatorText() const override { return size_->widget()->text(); }
    bool manipulatorFlip() const override { return false; }
    void setFromManipulator(double v0, bool flip0, double along) override;
    void restoreManipulator(const QString& text, bool flip) override;
    std::optional<std::string> manipulatorEdge() const;

protected:
    void updateLabels() override;

private:
    bool fillet_;
    bool autoRound_ = false;
    bool fitArmed_ = false;
    QLabel* fitHint_ = nullptr;
    QCheckBox* reduce_ = nullptr;
    std::vector<std::string> edges_;
    std::vector<std::string> faces_, excluded_;
    bool edgeOfFaces(const std::string& edge) const;
    SelectionFieldWidget* edgesLabel_;
    SelectionItems* edgeItems_;
    ExprField* size_;
    ChoiceBox* mode_ = nullptr;
    ExprField* size2_ = nullptr;
    QWidget* size2Label_ = nullptr;
    QToolButton* flip_ = nullptr;
    void applyMode();
    QCheckBox* variable_ = nullptr;
    ExprField* midRadius_ = nullptr;
    ExprField* endRadius_ = nullptr;
    QWidget* midRow_ = nullptr;
    QWidget* endRow_ = nullptr;
    ChoiceBox* transition_ = nullptr;
    QLabel* sizeLabel_ = nullptr;
    void applyVariable();
    struct EdgeLaw {
        QString start, mid, end;
        Json raw;
        bool edited = false;
    };
    std::map<std::string, EdgeLaw> laws_;
    std::string lawEdge_;
    std::optional<EdgeLaw> lastLaw_;
    QLabel* lawEdgeLabel_ = nullptr;
    std::vector<std::string> knownEdges_;
    std::string baseRadius_;
    std::string exprOf(const QString& text) const;
    EdgeLaw fieldsLaw() const;
    void showLaw(const std::string& edge);
    void storeLaw();
    void syncLaws();
    ChoiceBox* kind_ = nullptr;
    SelectionFieldWidget* side1Label_ = nullptr;
    SelectionFieldWidget* side2Label_ = nullptr;
    SelectionFieldWidget* middleLabel_ = nullptr;
    SelectionFieldGroupValue sides_;
    std::vector<std::string> side1_, side2_, middle_;
    void applyKind();
    QString kind() const;

public:
    ChoiceBox* filletKind() const override { return kind_; }
    const std::vector<std::string>& side1() const override { return side1_; }
    const std::vector<std::string>& side2() const override { return side2_; }
    const std::vector<std::string>& middle() const override { return middle_; }
    QCheckBox* variableBox() const override { return variable_; }
    ExprField* midRadiusField() const override { return midRadius_; }
    ExprField* endRadiusField() const override { return endRadius_; }
    ChoiceBox* transitionRow() const override { return transition_; }
    ChoiceBox* chamferMode() const override { return mode_; }
    ExprField* secondField() const override { return size2_; }
    QToolButton* flipButton() const override { return flip_; }
};

class RefGeomPanel : public FeaturePanel, public LengthManipulatorSource, public virtual RefGeomPanelAccess {
    Q_OBJECT
public:
    RefGeomPanel(PanelModel& model, bool plane, QWidget* parent = nullptr);
    bool isPlane() const { return plane_; }
    void startNew(const std::optional<std::string>& sketch) override;
    void startNewMode(const std::string& mode);
    void startNewFrom(const Json& def);
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    bool pick(const PickTarget& t) override;
    bool takesContextPick(const PickTarget&) const override { return true; }
    QString needed() const override;
    QString prompt() const override { return needed(); }
    PickOutcome pickTree(const TreePick& p) override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    std::string mode() const override;
    ExprField* valueField() const override { return value_; }
    void setOffsetText(const QString& t);
    std::optional<Axis> manipulatorAxis() const override;
    std::optional<double> manipulatorValueMm() const override;
    QString manipulatorText() const override { return value_->widget()->text(); }
    bool manipulatorFlip() const override { return flip_->isChecked(); }
    void setFromManipulator(double v0, bool flip0, double along) override;
    void restoreManipulator(const QString& text, bool flip) override;
    QString whyNotAccept() const override;
    bool selectionPending() const override;
    SelectionField* lastField() override;

protected:
    void updateLabels() override;

private:
    struct Ref {
        std::string kind;
        Json json;
        PickTarget target;
        int order = 0;
    };
    std::vector<std::string> slotKinds() const;
    void setModeKeepRefs(const std::string& mode);
    void loadDefinition(const Json& def);
    bool plane_;
    std::vector<std::optional<Ref>> refs_;
    int pickCounter_ = 0;
    QComboBox* mode_;
    SelectionFieldWidget* refsLabel_;
    SelectionItems* refItems_;
    SelectionFieldWidget* targetField_ = nullptr;
    QWidget* refsCaption_ = nullptr;
    SelectionFieldGroupValue refFields_;
    ExprField* value_;
    QWidget* valueLabel_ = nullptr;
    QToolButton* flip_;
    QCheckBox* far_;
    QCheckBox* branch_ = nullptr;
    bool toMode() const;
    bool autoMode() const { return mode() == "auto"; }
    std::unique_ptr<SelectionField> autoSel_;
    std::map<std::string, PickTarget> autoTargets_;
    bool applying_ = false;
};

class CsysPanel : public FeaturePanel {
    Q_OBJECT
public:
    explicit CsysPanel(PanelModel& model, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    bool pick(const PickTarget& t) override;
    PickOutcome pickTree(const TreePick& p) override;
    QString needed() const override;
    QString prompt() const override { return needed(); }
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    std::string mode() const;
    void setMode(const std::string& mode);
    ExprField* offsetField(int i) const { return values_[size_t(i)]; }

protected:
    void updateLabels() override;

private:
    struct Pick {
        Json json;
        PickTarget target;
    };
    void applyMode();
    QComboBox* mode_;
    SelectionFieldWidget* base_;
    SelectionFieldWidget* origin_;
    SelectionFieldWidget* x_;
    SelectionFieldWidget* y_;
    SelectionFieldGroupValue refFields_;
    QCheckBox* reverseX_;
    QCheckBox* reverseY_;
    std::vector<ExprField*> values_;
    std::vector<QWidget*> valueRows_;
    std::optional<Pick> basePick_, originPick_, xPick_, yPick_;
};

class PointPanel : public FeaturePanel {
    Q_OBJECT
public:
    explicit PointPanel(PanelModel& model, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    bool pick(const PickTarget& t) override;
    bool takesContextPick(const PickTarget&) const override { return true; }
    PickOutcome pickTree(const TreePick& p) override;
    QString needed() const override;
    QString prompt() const override { return needed(); }
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    std::string mode() const;
    void setMode(const std::string& mode);

protected:
    void updateLabels() override;

private:
    struct Pick {
        Json json;
        PickTarget target;
    };
    enum Slot { PointSlot, OfSlot, CurveSlot, LineSlot, PlaneSlot, FaceSlot, BaseSlot, SLOT_COUNT };
    std::vector<int> slotsOf(const std::string& mode) const;
    std::optional<Json> accepts(int slot, const PickTarget& t) const;
    void applyMode();
    QComboBox* mode_;
    SelectionFieldWidget* fields_[SLOT_COUNT] = {};
    std::optional<Pick> picks_[SLOT_COUNT];
    SelectionFieldGroupValue group_;
    ExprField* at_;
    ExprField* distance_;
    QCheckBox* byDistance_;
    QCheckBox* reverse_;
    ExprField* xyz_[3] = {};
    std::vector<QWidget*> rows_;
};

class ParamPanel : public FeaturePanel {
    Q_OBJECT
public:
    ParamPanel(PanelModel& model, bool surface, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    bool pick(const PickTarget& t) override;
    PickOutcome pickTree(const TreePick& p) override;
    QString needed() const override;
    QString prompt() const override { return needed(); }
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    bool surface() const { return surface_; }
    bool testMode = false;
    std::string mode() const;
    bool loadTable(const QString& path);

protected:
    void updateLabels() override;

private:
    void applyMode();
    void fillPoints();
    void readPoints();
    double unitMm() const;
    bool surface_;
    QComboBox* mode_;
    SelectionFieldWidget* csys_;
    std::optional<std::string> csysPick_;
    QComboBox* param_ = nullptr;
    QComboBox* paramU_ = nullptr;
    QComboBox* paramV_ = nullptr;
    void updateLimitLabels();
    bool sameParams() const;
    std::string tableFit_;
    std::vector<ExprField*> limits_;
    ExprField* xyz_[3];
    ExprField* tolerance_;
    std::vector<QWidget*> formulaRows_, tableRows_;
    QPushButton* load_;
    QPushButton* reload_;
    QComboBox* unit_;
    QComboBox* fit_ = nullptr;
    QTableWidget* points_ = nullptr;
    QPushButton* addPoint_ = nullptr;
    QPushButton* removePoint_ = nullptr;
    QLabel* gridInfo_ = nullptr;
    std::vector<Point3> pts_;
    std::vector<double> params_;
    std::vector<std::vector<Point3>> rows_;
    std::string source_;
};

class SweepPanel : public FeaturePanel, public virtual SweepPanelAccess {
    Q_OBJECT
public:
    explicit SweepPanel(PanelModel& model, QWidget* parent = nullptr);
    bool wantsBaseSketch() const override;
    std::vector<PickTarget::Kind> fieldKinds() const override {
        if (wantsBaseSketch()) return {};
        return {PickTarget::Kind::Region, PickTarget::Kind::Edge, PickTarget::Kind::Axis};
    }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    void setSketch(const std::string& sketchId) override;
    void toggleEdge(const std::string& name);
    const std::vector<std::string>& pathEdges() const override { return pathEdges_; }
    bool pick(const PickTarget& t) override;
    PickOutcome pickTree(const TreePick& p) override;
    const std::string& pathCurve() const override { return pathCurve_; }
    QString needed() const override { return txt("ui.main.requiredSketchInTheTree"); }
    QString prompt() const override { return text("ui.wait.sweep"); }
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    bool picksRegions() const override { return true; }
    bool picksSketchCurves() const override { return true; }
    ChoiceBox* pathKindBox() const override { return pathKind_; }

signals:
    void pathKindChosen(bool helix);

protected:
    void updateLabels() override;

private:
    ChoiceBox* pathKind_ = nullptr;
    std::string pathSketch_;
    std::vector<std::string> pathEdges_;
    std::string pathCurve_;
    SelectionFieldWidget* profileField_;
    SelectionFieldWidget* pathField_;
    SelectionFieldGroupValue fields_;
    SelectionItems *sweepProfileItems_, *pathItems_;
    ChoiceBox* twistKind_ = nullptr;
    ExprField* twist_ = nullptr;
    QWidget* twistRow_ = nullptr;
    ChoiceBox* orientation_ = nullptr;
    SelectionFieldWidget* guideField_ = nullptr;
    std::vector<std::string> guideSketches_;
    void applyTwist();

public:
    ChoiceBox* twistKindBox() const override { return twistKind_; }
    ExprField* twistField() const override { return twist_; }
    ChoiceBox* orientationBox() const { return orientation_; }
    bool pathActive() const { return pathField_->isActive() && !sketch_.empty(); }
    std::string guideSketch() const override { return guideSketches_.empty() ? std::string() : guideSketches_.front(); }
    const std::vector<std::string>& guideSketches() const override { return guideSketches_; }
};

class ThreadPanel : public FeaturePanel, public virtual ThreadPanelAccess {
    Q_OBJECT
public:
    explicit ThreadPanel(PanelModel& model, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    std::vector<ConfirmBlocker> blockers() const override;
    void setFace(const std::string& name, const std::string& body);
    QLabel* infoLabel() const override { return info_; }
    const std::string& face() const override { return face_; }
    bool pick(const PickTarget& t) override;
    QString needed() const override { return txt("ui.main.requiredCylindricalFace"); }
    QString prompt() const override { return text("ui.wait.cylinder"); }
    bool showsPicks() const override { return true; }
    std::vector<PickTarget::Kind> fieldKinds() const override { return {PickTarget::Kind::Face}; }
    std::vector<PickTarget> selectedTargets() const override;
    QComboBox* designationBox() const override { return designation_; }
    ExprField* lengthField() const override { return length_; }
    QCheckBox* fullLength() const override { return full_; }
    QCheckBox* customBox() const override { return custom_; }
    ExprField* pitchField() const { return pitch_; }
    ExprField* heightField() const override { return height_; }
    QToolButton* reverseButton() const { return reverse_; }
    bool reverseMatters() const;

protected:
    void updateLabels() override;

private:
    std::string face_;
    SelectionFieldWidget* faceLabel_;
    SelectionItems* faceItems_;
    QCheckBox* custom_;
    ExprField *pitch_, *height_;
    ExprField* runout_ = nullptr;
    QWidget *pitchLabel_ = nullptr, *heightLabel_ = nullptr;
    std::optional<double> customDiameter() const;
    QComboBox* system_;
    QComboBox* designation_;
    QCheckBox* full_;
    ExprField* length_;
    QToolButton* reverse_;
    ChoiceBox* hand_ = nullptr;
    QLabel* info_;
    std::optional<api::ThreadFit> fit_;
    std::optional<Error> fitError_;
    std::optional<Json> byExpr_;
    void refit(const std::string& prefer = {}, bool keepSystems = false);
    QComboBox* tolerance_ = nullptr;
    QWidget* toleranceLabel_ = nullptr;
    QCheckBox* byExprBox_ = nullptr;
    ExprField *exprDiameter_ = nullptr, *exprPitch_ = nullptr;
    std::string exprSystem_;
    QWidget *exprDiameterLabel_ = nullptr, *exprPitchLabel_ = nullptr;
    bool metricThread() const;
    bool toleranceOk() const;
    std::optional<std::vector<std::string>> unifiedClasses() const;

public:
    QComboBox* toleranceBox() const override { return tolerance_; }
    QCheckBox* byExpressionBox() const override { return byExprBox_; }
    ExprField* expressionDiameterField() const override { return exprDiameter_; }
    ExprField* expressionPitchField() const override { return exprPitch_; }
};

class RibPanel : public FeaturePanel, public virtual RibPanelAccess {
    Q_OBJECT
public:
    explicit RibPanel(PanelModel& model, QWidget* parent = nullptr);
    bool wantsBaseSketch() const override { return !editing_ && sketch_.empty(); }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool pick(const PickTarget& t) override { return pickProfileSketch(t); }
    bool picksSketchCurves() const override { return true; }
    ExprField* thicknessField() const override { return thickness_; }
    ChoiceBox* sideRow() const override { return side_; }
    ChoiceBox* directionRow() const override { return direction_; }
    QToolButton* flipButton() const override { return flip_; }
    ExprField* draftField() const override { return draft_; }

protected:
    void updateLabels() override;

private:
    ExprField* thickness_;
    ChoiceBox* side_;
    ChoiceBox* direction_;
    QToolButton* flip_;
    ExprField* draft_;
};

class MoldPanel : public FeaturePanel {
    Q_OBJECT
public:
    MoldPanel(PanelModel& model, doc::FeatureType kind, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    bool pick(const PickTarget& t) override;
    QString needed() const override;
    QString prompt() const override { return needed(); }
    doc::FeatureType kind() const { return kind_; }

protected:
    void updateLabels() override;

private:
    void fillLists(const Json& def);
    void fillFaces(const Json& chosen);
    std::vector<std::string> faceList() const;
    doc::FeatureType kind_;
    std::string edge_;
    ChoiceBox* dir_ = nullptr;
    QCheckBox* reverse_ = nullptr;
    ExprField* minAngle_ = nullptr;
    QComboBox* mold_ = nullptr;
    QComboBox* partingLine_ = nullptr;
    ChoiceBox* shrinkMode_ = nullptr;
    ExprField *shrink_ = nullptr, *shrinkX_ = nullptr, *shrinkY_ = nullptr, *shrinkZ_ = nullptr;
    ChoiceBox* center_ = nullptr;
    ChoiceBox* blockMode_ = nullptr;
    ExprField *margin_ = nullptr, *sizeX_ = nullptr, *sizeY_ = nullptr, *sizeZ_ = nullptr, *radius_ = nullptr;
    ChoiceBox* surface_ = nullptr;
    ChoiceBox* sideKind_ = nullptr;
    QListWidget* faces_ = nullptr;
    ExprField* ejectStroke_ = nullptr;
    QComboBox* sketchBox_ = nullptr;
    ChoiceBox* half_ = nullptr;
    ExprField* depth_ = nullptr;
    ChoiceBox *runnerKind_ = nullptr, *gateKind_ = nullptr;
    ExprField* runnerD_ = nullptr;
    QComboBox *gatePoint_ = nullptr, *slugPoint_ = nullptr;
};

class TabSlotPanel : public FeaturePanel, public virtual TabSlotPanelAccess {
    Q_OBJECT
public:
    explicit TabSlotPanel(PanelModel& model, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    ExprField* field(const std::string& key) const override { return fields_.at(key); }
    ChoiceBox* reliefRow() const { return relief_; }

private:
    Json parts_ = Json::array();
    int zone_ = 1;
    std::map<std::string, ExprField*> fields_;
    ChoiceBox* relief_;
};

class GearPanel : public FeaturePanel, public virtual GearPanelAccess {
    Q_OBJECT
public:
    explicit GearPanel(PanelModel& model, QWidget* parent = nullptr, bool pulley = false);
    std::vector<PickTarget::Kind> fieldKinds() const override;
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    std::vector<ConfirmBlocker> blockers() const override;
    void setFace(const std::string& name);
    const std::string& face() const override { return face_; }
    bool pick(const PickTarget& t) override;
    QString needed() const override { return txt("ui.main.requiredCylindricalFace"); }
    QString prompt() const override { return text("ui.wait.cylinder"); }
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    QLabel* infoLabel() const override { return info_; }
    QToolButton* reverseButton() const { return reverse_; }
    bool reverseMatters() const;
    ExprField* moduleField() const override { return module_; }
    ExprField* teethField() const override { return teeth_; }
    QComboBox* pitchKindBox() const override { return pitchKind_; }
    ExprField* diametralPitchField() const override { return dp_; }
    bool byDiametralPitch() const;
    std::string moduleExpression() const override;
    bool adds() const override { return op_->current() == "add"; }
    static long suggestedTeeth(double D, double m, double x, bool internal, bool add, double ha = 1, double c = 0.25);
    static double suggestedSplineDiameter(double D, double m, bool internal, bool add, bool diameterCentring, bool roundRoot,
                                          bool innerCentring = false);
    std::string operation() const override { return adds() ? "add" : "cut"; }
    QString kind() const override;
    QComboBox* kindBox() const override { return kind_; }
    QComboBox* rackBox() const override { return rack_; }
    std::optional<gear::Params> params() const;

protected:
    void updateLabels() override;

private:
    ChoiceBox* op_;
    SelectionItems* faceItems_;
    void suggestTeeth();
    bool teethTyped_ = false;
    bool splineTyped_ = false;
    std::optional<double> fieldValue(ExprField* f, expr::Dim dim) const;
    std::string face_;
    SelectionFieldWidget* faceLabel_;
    ExprField* helix_ = nullptr;
    QComboBox* hand_ = nullptr;
    std::string edge_;
    SelectionFieldWidget* edgeLabel_ = nullptr;
    ExprField *module_, *teeth_, *shift_, *width_, *sectorStart_, *sectorAngle_;
    QComboBox* pitchKind_;
    ExprField* dp_;
    QWidget* moduleRow_;
    std::optional<double> moduleValue() const;
    void setPitchKind(bool byP);
    bool inchDocument() const;
    QComboBox *kind_, *rack_;
    ExprField *splineD_, *mateTeeth_, *mateShift_, *reliefDepth_, *reliefHeight_;
    ChoiceBox *centering_, *root_;
    QCheckBox *mate_, *mateInternal_, *relief_, *reliefParabolic_;
    QWidget *shiftRow_, *mateRow_, *reliefRow_;
    QComboBox* mainFlank_;
    ExprField *rootReliefDepth_, *rootReliefHeight_;
    QCheckBox *rootRelief_, *rootReliefParabolic_;
    QWidget* rootReliefRow_;
    QWidget* splineRow_;
    QComboBox *splineFlankFit_, *splineDiameterFit_, *splineTeeth_;
    void updateSplineLists();
    void updateKind();
    QLineEdit* accuracy_;
    QCheckBox *full_, *sector_;
    QToolButton* reverse_;
    QLabel* info_;
    std::optional<double> diameter_;
    bool internal_ = false;
    std::optional<Json> keptSector_;
    ChoiceBox* sectorKind_ = nullptr;
    QWidget* sectorAnglesRow_ = nullptr;
    SelectionFieldWidget* sectorFacesField_ = nullptr;
    SelectionFieldGroupValue gearFields_;
    std::vector<std::string> sectorFaces_;
    ExprField* shaftAngle_ = nullptr;
    QComboBox *wormQ_ = nullptr, *wormStarts_ = nullptr, *wormType_ = nullptr;
    QWidget *bevelRow_ = nullptr, *wormRow_ = nullptr;
    QLabel* mateShiftLabel_ = nullptr;
    QLayout* widthRow_ = nullptr;
    bool bevelOrWorm() const;
    QString bevelWormInfo() const;
    struct ChainRow {
        std::string code, t, d1, b1, A, h, n;
    };
    std::vector<ChainRow> chains_;
    void loadChains();
    std::optional<double> exprValue(const std::string& e, expr::Dim dim) const;
    const ChainRow* chainRow() const;
    bool sprocket() const { return !pulley_ && kind() == "sprocket"; }
    bool pulley_ = false;
    QComboBox *chain_ = nullptr, *pulleyKind_ = nullptr, *section_ = nullptr;
    QCheckBox* plain_ = nullptr;
    ExprField *pulleyDiameter_ = nullptr, *grooves_ = nullptr, *beltWidth_ = nullptr;
    QWidget *chainRowWidget_ = nullptr, *widthRowLabel_ = nullptr;
    void startEditDrive(const doc::Feature& f);
    bool canAcceptDrive() const;
    void driveInfo(QString& info) const;
    Json driveDefinition() const;

public:
    ChoiceBox* sectorKindBox() const override { return sectorKind_; }
    const std::vector<std::string>& sectorFaces() const override { return sectorFaces_; }
};

class HolePanel : public FeaturePanel, public LengthManipulatorSource, public virtual HolePanelAccess {
    Q_OBJECT
public:
    explicit HolePanel(PanelModel& model, QWidget* parent = nullptr);
    std::optional<Axis> manipulatorAxis() const override;
    std::optional<double> manipulatorValueMm() const override;
    QString manipulatorText() const override;
    bool manipulatorFlip() const override { return false; }
    void setFromManipulator(double v0, bool flip0, double along) override;
    void restoreManipulator(const QString& text, bool flip) override;
    bool wantsBaseSketch() const override { return !editing_ && sketch_.empty(); }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    QComboBox* kindBox() const override { return kind_; }
    QComboBox* toleranceBox() const override { return tolerance_; }
    QComboBox* sizeBox() const override { return size_; }
    ExprField* depthField() const override { return depth_; }
    void setDefaultCut(const std::string& c) { defaultCut_ = c; }
    std::vector<PickTarget::Kind> fieldKinds() const override;
    bool pick(const PickTarget& t) override;
    PickOutcome pickTree(const TreePick& p) override;
    bool takesContextPick(const PickTarget& t) const override;

protected:
    void updateLabels() override;

private:
    void fillPitches();
    void applyDefaultDepth();
    bool depthTouched_ = false;
    QComboBox *kind_, *size_, *pitch_, *cut_;
    QComboBox* tolerance_ = nullptr;
    QWidget* toleranceLabel_ = nullptr;
    ChoiceBox *fit_, *end_;
    ChoiceBox* hand_ = nullptr;
    QWidget* handLabel_ = nullptr;
    std::string defaultCut_ = "assembly";
    ExprField* depth_;
    QToolButton* reverse_;
    QLabel* info_;
    QWidget *pitchLabel_ = nullptr, *fitLabel_ = nullptr, *depthLabel_ = nullptr;
    bool upToMode() const;
    SelectionFieldWidget* upToLabel_ = nullptr;
    std::vector<std::pair<PickTarget, Json>> upTo_;
    ExprField* upToOffset_ = nullptr;
    QWidget* upToOffsetRow_ = nullptr;
    bool projections_ = true;
};

class LoftPanel : public FeaturePanel, public virtual LoftPanelAccess {
    Q_OBJECT
public:
    explicit LoftPanel(PanelModel& model, QWidget* parent = nullptr);
    bool wantsBaseSketch() const override { return !editing_; }
    std::vector<PickTarget::Kind> fieldKinds() const override {
        if (wantsBaseSketch()) return {};
        return {PickTarget::Kind::Region, PickTarget::Kind::SketchEntity};
    }
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override { return sections_.size() >= 2; }
    void setSketch(const std::string& sketchId) override;
    void setRegion(const std::string& sketchId, const std::string& regionId);
    bool pick(const PickTarget& t) override;
    QString prompt() const override { return text("ui.wait.loft"); }
    bool picksRegions() const override { return true; }
    const std::vector<Section>& sections() const override { return sections_; }
    bool setStart(const std::string& sketchId, const std::string& pointId);

protected:
    void updateLabels() override;

private:
    std::vector<Section> sections_;
    SelectionFieldWidget* sectionsLabel_;
    SelectionItems* sectionItems_;
    PanelSection* startsSection_ = nullptr;
    SelectionFieldWidget* startsLabel_;
    SelectionFieldWidget* centerlineField_ = nullptr;
    SelectionFieldWidget* guideField_ = nullptr;
    SelectionFieldGroupValue fields_;
    std::string centerline_;
    std::vector<std::string> guides_;

public:
    const std::string& centerline() const override { return centerline_; }
    std::string guide() const { return guides_.empty() ? std::string() : guides_.front(); }
    const std::vector<std::string>& guides() const override { return guides_; }
};

class ShellPanel : public FeaturePanel, public LengthManipulatorSource, public virtual ShellPanelAccess {
    Q_OBJECT
public:
    explicit ShellPanel(PanelModel& model, QWidget* parent = nullptr);
    std::optional<Axis> manipulatorAxis() const override;
    std::optional<double> manipulatorValueMm() const override;
    QString manipulatorText() const override;
    bool manipulatorFlip() const override { return false; }
    void setFromManipulator(double v0, bool flip0, double along) override;
    void restoreManipulator(const QString& text, bool flip) override;
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override { return !faces_.empty(); }
    void setFaces(const std::vector<std::string>& faces);
    void toggleFace(const std::string& name);
    const std::vector<std::string>& faces() const override { return faces_; }
    bool pick(const PickTarget& t) override;
    QString needed() const override { return txt("ui.main.requiredFace"); }
    QString prompt() const override { return text("ui.wait.shell"); }
    bool showsPicks() const override { return true; }
    std::vector<PickTarget::Kind> fieldKinds() const override { return {PickTarget::Kind::Face}; }
    std::vector<PickTarget> selectedTargets() const override;
    ExprField* thicknessField() const override { return thickness_; }

protected:
    void updateLabels() override;

private:
    std::vector<std::string> faces_;
    SelectionFieldWidget* facesLabel_;
    SelectionItems* faceItems_;
    ExprField* thickness_;
    QToolButton* outward_;
};

class DraftPanel : public FeaturePanel, public virtual DraftPanelAccess {
    Q_OBJECT
public:
    explicit DraftPanel(PanelModel& model, QWidget* parent = nullptr);
    std::vector<PickTarget::Kind> fieldKinds() const override;
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override { return neutralSel_.hasValue() && !neutralSel_.pending() && !faces_.empty(); }
    bool pick(const PickTarget& t) override;
    QString needed() const override {
        return neutralSel_.hasSet() && !neutralSel_.hint().isEmpty() ? neutralSel_.hint() : QString(txt("ui.main.requiredPlaneOrFace"));
    }
    std::vector<Json> aux() const override { return neutralSel_.aux(); }
    bool selectionPending() const override { return neutralSel_.pending(); }
    SelectionField* lastField() override { return lastNeutral_ ? neutralSel_.get() : nullptr; }
    QString prompt() const override { return text("ui.wait.draft"); }
    PickOutcome pickTree(const TreePick& p) override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    void activateFaces() { fields_.setActive(facesField_); }
    ExprField* angleField() const override { return angle_; }
    void selectAdjacentFaces();
    const std::vector<std::string>& faces() const override { return faces_; }

protected:
    void updateLabels() override;

private:
    SelectionFieldValue neutralSel_;
    std::map<std::string, PickTarget> neutralTargets_;
    bool lastNeutral_ = false;
    bool neutralWasPending_ = false;
    std::optional<PickTarget> neutralTarget() const;
    std::vector<std::string> faces_;
    SelectionFieldWidget* neutralField_;
    SelectionFieldWidget* facesField_;
    SelectionFieldGroupValue fields_;
    SelectionItems *neutralItems_, *faceItems_;
    ExprField* angle_;
    QToolButton* reverse_;
    QPushButton* adjacent_;
};

class PatternPanel : public FeaturePanel, public LengthManipulatorSource, public virtual PatternPanelAccess {
    Q_OBJECT
public:
    explicit PatternPanel(PanelModel& model, bool mirror = false, QWidget* parent = nullptr);
    std::optional<Axis> manipulatorAxis() const override;
    std::optional<double> manipulatorValueMm() const override;
    QString manipulatorText() const override;
    bool manipulatorFlip() const override { return false; }
    void setFromManipulator(double v0, bool flip0, double along) override;
    void restoreManipulator(const QString& text, bool flip) override;
    double manipulatorScale() const override;
    bool manipulatorAngular() const override { return !mirror_ && mode() == "circular"; }
    std::string manipParam() const;
    ExprField* manipField() const { return manipulatorAngular() ? angle_ : spacing1_; }
    bool isMirror() const { return mirror_; }
    void startNew(const std::optional<std::string>& sketch) override;
    void startNewMode(const std::string& mode);
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    std::string operation() const override;
    std::vector<std::string> skipLabels() const;
    std::string mode() const override;
    bool toggleFeature(const std::string& featureId);
    bool pick(const PickTarget& t) override;
    QString needed() const override;
    QString prompt() const override { return needed(); }
    PickOutcome pickTree(const TreePick& p) override;
    QString neededInTree() const override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    std::vector<Json> aux() const override;
    bool selectionPending() const override;
    SelectionField* lastField() override { return last_; }
    SelectionField& field(int i) override { return i == 0 ? ref1_ : i == 1 ? ref2_ : planeSel_; }
    bool directionArmed() const { return armed_ != 0; }
    QString planeLabelText() const override { return planeLabel_->widget()->text(); }
    const std::vector<std::string>& features() const override { return features_; }
    ExprField* countField(int dir = 0) const override { return dir == 0 ? count1_ : count2_; }
    ExprField* spacingField(int dir = 0) const override { return dir == 0 ? spacing1_ : spacing2_; }
    ExprField* angleField() const override { return angle_; }
    QCheckBox* secondDirection() const { return dir2_; }
    const Json& curveRef() const override { return curve_; }
    const std::string& pointsSketch() const override { return sketch_; }
    const Json& boundaryRef() const override { return boundary_; }
    QTableWidget* tableWidget() const override { return table_; }
    bool pasteCsv(const QString& text);
    std::string instanceLabelOf(const std::string& name) const override;

protected:
    void updateLabels() override;

private:
    void applyMode();
    QString valueLabel(const Json& ref) const;
    void removeItem(SelectionField& f, int i);
    Json tableRows() const;
    bool mirror_;
    SelectionFieldValue planeSel_;
    SelectionFieldWidget* planeLabel_;
    SelectionItems *featureItems_, *planeItems_, *ref1Items_, *ref2Items_;
    ChoiceBox* mode_;
    SelectionFieldWidget* featuresLabel_;
    Json keptDef_;
    QLineEdit* skip_ = nullptr;
    std::vector<std::string> features_;
    SelectionFieldValue ref1_, ref2_;
    SelectionField* last_ = nullptr;
    std::map<std::string, PickTarget> pickTargets_;
    int armed_ = 0;
    SelectionFieldWidget* ref1Label_;
    SelectionFieldWidget* ref2Label_;
    ExprField *count1_, *spacing1_, *count2_, *spacing2_, *angle_;
    QToolButton *rev1_, *rev2_, *revC_;
    QCheckBox* dir2_;
    std::vector<QWidget*> linearRows_, dir2Rows_, circularRows_;
    SelectionFieldWidget *curveLabel_ = nullptr, *sketchLabel_ = nullptr, *boundaryLabel_ = nullptr, *refPointsLabel_ = nullptr;
    Json curve_, boundary_;
    std::string sketch_;
    std::vector<std::string> refPoints_;
    bool toggleRefPoint(const std::string& id);
    QCheckBox *curveSpacingOn_ = nullptr, *tangent_ = nullptr;
    ExprField *curveSpacing_ = nullptr, *fillSpacing_ = nullptr, *margin_ = nullptr;
    QToolButton* revCurve_ = nullptr;
    QTableWidget* table_ = nullptr;
    ChoiceBox* grid_ = nullptr;

public:
    const std::vector<std::string>& refPoints() const override { return refPoints_; }

private:
    QCheckBox* wholeBody_ = nullptr;
    QCheckBox* mirrorOnly_ = nullptr;
    std::vector<QWidget*> curveRows_, pointsRows_, tableRows_, fillRows_;
};

}
