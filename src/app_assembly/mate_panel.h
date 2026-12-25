// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/widgets.h"
#include "app_features/command_panel.h"
#include "app_widgets/panel_section.h"
#include "app_assembly/mate_logic.h"

#include "base_json/json.h"
#include "api_assembly/assembly_types.h"
#include "regen_assembly/assembly_solve.h"

#include <QCheckBox>
#include <QComboBox>
#include <QSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSlider>
#include <QWidget>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

class PanelModel;

class MatePanel : public CommandPanel {
    Q_OBJECT
public:
    explicit MatePanel(PanelModel& model, QWidget* parent = nullptr);
    Q_INVOKABLE void beginBlank() { start(std::nullopt, {}); }
    void start(const std::optional<std::string>& editing, const std::vector<std::string>& refs, const std::string& type = {},
               const std::string& value = {});
    const std::optional<std::string>& editing() const { return editing_; }
    void toggleRef(const std::string& ref);
    const std::vector<std::string>& refs() const { return refs_; }
    Json definition() const;
    bool ready() const;
    std::vector<PickTarget::Kind> fieldKinds() const override;
    QString prompt() const override;
    bool canAccept() const override { return ready() && refusal_.isEmpty(); }
    QString whyNotAccept() const override;
    void setRefusal(const QString& why);
    bool showsPicks() const override { return true; }
    std::vector<std::string> selectedRefs() const override { return refs_; }
    void suggestType(const std::string& type);
    std::string type() const;
    static QString typeLabel(const std::string& type);
    bool typeChosenByUser() const { return typeChosen_; }
    void adjustType(const std::string& type, const QString& hint, const std::optional<QString>& value = std::nullopt);
    void setTypeHint(const QString& text);
    bool constructionShown() const { return construction_->isChecked(); }
    void setSeriesHint(const QString& text);
    void setRefLabeler(std::function<QString(const std::string&)> f) { labeler_ = std::move(f); }
    void setStatus(const QString& text, bool error);
    void setNextVisible(bool v);
    void setTurnAvailable(bool v);
    void setOptionsOffered(bool nonParallel, bool contact);
    void setOptions(bool nonParallel, const std::string& contact);
    void setNoRotation(bool on);
    void setTolerance(const Json* tolerance);
    bool toleranceValid() const;
    QString toleranceError() const;
    bool noRotation() const;
    void setRefModeChoices(int i, RefModeLabels labels);
    void setRefModes(const regen::MateRefModes& modes);
    regen::MateRefModes refModes() const;
    bool refModesTouched() const { return modesTouched_; }
    void setMeaning(const QString& text);
    void setTurnKind(api::MateTurnKind kind);
    std::string kind() const;
    Json limits() const;
    void setLimits(const Json& limits);
    const std::map<std::string, regen::Motion3>& rockPlacements() const { return rockPlacements_; }
    void setRockSink(std::function<void(const std::map<std::string, regen::Motion3>&)> f) { rockSink_ = std::move(f); }
    void stopRock();

signals:
    void accepted();
    void cancelled();
    void changed();
    void nextRequested();
    void constructionToggled(bool on);

private:
    QString refusal_;
    void sync();
    PanelModel& model_;
    std::optional<std::string> editing_;
    std::vector<std::string> refs_;
    std::function<QString(const std::string&)> labeler_;
    QLabel* seriesHint_;
    SelectionFieldWidget* refsLabel_;
    SelectionItems* refItems_;
    QComboBox* type_;
    ExprField* value_;
    ToleranceField* tolerance_;
    QWidget* valueRow_;
    QLabel* valueLabel_;
    QPushButton* turn_;
    bool turned_ = false;
    PanelMessage* status_;
    QPushButton* next_;
    QLabel* typeHint_;
    QCheckBox* construction_;
    QCheckBox* nonParallel_;
    QLabel* contactLabel_;
    QComboBox* contact_;
    QCheckBox* noRotation_;
    QLabel* gearKindLabel_;
    QComboBox* gearKind_;
    QLabel* startsLabel_;
    QSpinBox* starts_;
    QLabel* meaning_;
    PanelForm* form_ = nullptr;
    QLabel* refModeLabel_[2];
    QComboBox* refMode_[2];
    RefModeLabels refModeLabels_[2] = {RefModeLabels::None, RefModeLabels::None};
    bool modesTouched_ = false;
    bool typeChosen_ = false;
    QLabel* limitsModeLabel_ = nullptr;
    QComboBox* limitsMode_ = nullptr;
    QCheckBox* limitsOn_ = nullptr;
    QWidget* limitsBox_ = nullptr;
    struct LimitRow {
        QLabel* label;
        ExprField* from;
        ExprField* to;
        QWidget* row;
    };
    std::map<std::string, LimitRow> limitRows_;
    void syncLimits();
    QLabel* ratioModeLabel_ = nullptr;
    QComboBox* ratioMode_ = nullptr;
    QCheckBox* reverse_ = nullptr;
    QPushButton* rock_ = nullptr;
    QWidget* rockBox_ = nullptr;
    QComboBox* rockCoord_ = nullptr;
    QSlider* rockSlider_ = nullptr;
    QLineEdit* rockValue_ = nullptr;
    std::map<std::string, regen::Motion3> rockPlacements_;
    std::function<void(const std::map<std::string, regen::Motion3>&)> rockSink_;
    void rockTo(double value);
    std::pair<double, double> rockRange() const;
};

}
