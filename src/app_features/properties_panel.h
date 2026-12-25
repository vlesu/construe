// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/properties_panel_api.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QWidget>

#include <map>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;

class AppearanceBlock;

class PropertiesPanel : public QWidget {
    Q_OBJECT
public:
    explicit PropertiesPanel(PanelModel& model, QWidget* parent = nullptr);
    void refresh();
    void setFace(const std::string& face);
    void setInstance(const std::string& instance) { instance_ = instance; }
    const std::string& instance() const { return instance_; }
    QLineEdit* nameField() const { return name_; }
    QLineEdit* designationField() const { return designation_; }
    QComboBox* materialBox() const { return material_; }
    QLabel* massLabel() const { return mass_; }
    AppearanceBlock* partAppearance() const { return partAppearance_; }
    AppearanceBlock* instanceAppearance() const { return instAppearance_; }

protected:
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;

signals:
    void accepted();
    void message(const QString& text, bool error);
    void commandFailed(const construe::Error& e, const QString& text = QString());
    void openInstance(const QString& instance);
    void showStudy(const QString& study);

private:
    void openColorDialog();
    void applyMaterialIndex(int index);
    void applyOwnMaterial();
    void setPartColor(const std::optional<std::string>& c);
    void setFaceColor(const std::optional<std::string>& c);
    void refreshInstanceVariables();
    void applyInstanceVariables();
    bool fieldsLive() const { return live_ && !loading_; }

    PanelModel& model_;
    bool loading_ = false;
    bool live_ = false;
    std::string face_;
    std::string instance_;
    QWidget* formBox_ = nullptr;
    QWidget* instBox_ = nullptr;
    QLineEdit* instName_ = nullptr;
    QLabel *instObject_ = nullptr, *instDesignation_ = nullptr, *instMaterial_ = nullptr, *instMass_ = nullptr;
    QCheckBox *instFixed_ = nullptr, *instHidden_ = nullptr, *instSuppressed_ = nullptr, *instTransparent_ = nullptr;
    QCheckBox* instNoSection_ = nullptr;
    AppearanceBlock* partAppearance_ = nullptr;
    AppearanceBlock* instAppearance_ = nullptr;
    QLineEdit* instColorHex_ = nullptr;
    void setInstanceColor(const std::optional<std::string>& c);
    void refreshAppearance();
    void openInstanceColorDialog();
    QPushButton* instOpen_ = nullptr;
    QWidget* instVars_ = nullptr;
    QFormLayout* instVarsForm_ = nullptr;
    QLabel* instQualifier_ = nullptr;
    std::string instVarsKey_;
    std::map<std::string, QComboBox*> variantBoxes_;
    std::map<std::string, QLineEdit*> overrideEdits_;
    std::map<std::string, QLabel*> valueLabels_;
    QLineEdit* name_;
    QLineEdit* designation_;
    QComboBox* material_;
    QComboBox* sheetStock_ = nullptr;
    QLabel* stockDesignation_ = nullptr;
    QWidget* ownBox_;
    QLineEdit *ownName_, *ownDensity_, *ownE_, *ownNu_, *ownYield_, *ownUltimate_;
    QComboBox* ownHatch_ = nullptr;
    QLineEdit* colorHex_;
    QCheckBox* transparent_;
    QCheckBox* noSection_ = nullptr;
    QComboBox *generalLinear_, *generalGeometric_;
    QLabel* generalNote_;
    void applyGeneralTolerances();
    QLabel* elastic_ = nullptr;
    QPushButton *elasticMake_ = nullptr, *elasticRemove_ = nullptr;
    void refreshElastic();
    QWidget* fea_ = nullptr;
    QLineEdit *feaFixed_ = nullptr, *feaLoaded_ = nullptr, *feaDirection_ = nullptr;
    QPushButton *feaAddFixed_ = nullptr, *feaSetLoaded_ = nullptr, *feaApply_ = nullptr, *feaCompute_ = nullptr;
    void applyFea();
    void computeStiffness();
    QLabel *instElastic_ = nullptr, *instElasticWarning_ = nullptr;
    QWidget* instFlexBox_ = nullptr;
    QComboBox *instFlexMode_ = nullptr, *instFlexKind_ = nullptr;
    QLineEdit *instFlexA_ = nullptr, *instFlexB_ = nullptr, *instFlexValue_ = nullptr;
    QPushButton* instFlexApply_ = nullptr;
    void refreshInstanceElastic(const std::string& instance);
    void applyInstanceFlex();
    QLabel* faceTitle_;
    QWidget* faceRow_;
    QLabel *volume_, *area_, *mass_, *centroid_, *moments_, *weldMass_ = nullptr;
    QLabel* missing_ = nullptr;
    QFormLayout* form_ = nullptr;
    QWidget* colorRow_ = nullptr;
};

}
