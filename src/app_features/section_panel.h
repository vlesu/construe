// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/panel_section.h"

#include "app_features/widgets.h"
#include "app_features/command_panel.h"
#include "app_features/length_manipulator.h"

#include "app_widgets/check_list.h"
#include "app_widgets/choice_box.h"
#include "base_json/json.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QAbstractButton>
#include <QToolButton>
#include <QWidget>

#include <optional>
#include <string>

namespace construe::app {

class PanelModel;

class SectionPanel : public CommandPanel, public LengthManipulatorSource {
    Q_OBJECT
public:
    explicit SectionPanel(PanelModel& model, QWidget* parent = nullptr);
    void start(const std::optional<std::string>& editing, const Json& def);
    Q_INVOKABLE void beginBlank() { start(std::nullopt, Json::object()); }
    const std::optional<std::string>& editing() const { return editing_; }
    Json definition() const;
    const std::vector<Json>& aux() const { return aux_; }
    Json previewDefinition() const;
    bool planeKind() const { return kind_->current() == "plane"; }
    void setPlane(const Json& ref);
    SelectionField& planeSelection() { return planeSel_; }
    bool setActive() const { return planeKind(); }
    bool pickPlane(const PickTarget& t);
    void selectionChanged();
    std::vector<PickTarget::Kind> fieldKinds() const override;
    QString prompt() const override;
    bool canAccept() const override { return !planeKind() || (!plane_.is_null() && !planeSel_.pending()); }
    QString whyNotAccept() const override;
    QString needed() const override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    std::vector<std::string> selectedRefs() const override;
    std::optional<double> offsetMm() const;
    void setOffsetFromManipulator(double mm);
    QString offsetText() const;
    void restoreOffsetText(const QString& text);
    std::optional<Axis> manipulatorAxis() const override;
    std::optional<double> manipulatorValueMm() const override { return offsetMm(); }
    QString manipulatorText() const override { return offsetText(); }
    bool manipulatorFlip() const override { return definition().value("flip", false); }
    void setFromManipulator(double v0, bool flip0, double along) override { setOffsetFromManipulator(v0 + (flip0 ? -along : along)); }
    void restoreManipulator(const QString& text, bool) override { restoreOffsetText(text); }
    void setStatus(const QString& error);

signals:
    void accepted();
    void cancelled();
    void changed();

private:
    void syncKind();
    void syncPlane();
    PanelModel& model_;
    std::optional<std::string> editing_;
    Json plane_;
    std::vector<Json> aux_;
    SelectionFieldValue planeSel_;
    ChoiceBox* kind_;
    QWidget *planeRow_, *sketchRow_;
    SelectionFieldWidget* planeField_;
    ExprField* offset_;
    QComboBox* sketch_;
    QToolButton* flip_;
    PanelForm* form_ = nullptr;
    PanelSection* excludeSection_ = nullptr;
    CheckList* exclude_;
    bool assembly_ = false;
    PanelMessage* status_;
};

}
