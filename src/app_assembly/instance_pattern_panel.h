// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/widgets.h"
#include "app_assembly/instance_pattern_panel_api.h"
#include "app_features/command_panel.h"
#include "app_widgets/panel_section.h"

#include "base_json/json.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include <QWidget>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

class PanelModel;

class InstancePatternPanel : public CommandPanel {
    Q_OBJECT
public:
    using Field = InstancePatternField;
    explicit InstancePatternPanel(PanelModel& model, QWidget* parent = nullptr);
    void start(const std::optional<std::string>& editing, const Json& def);
    Q_INVOKABLE void beginBlank() { start(std::nullopt, Json::object()); }
    const std::optional<std::string>& editing() const { return editing_; }
    Field activeField() const { return field_; }
    void setActiveField(Field f);
    void setSource(const std::string& instance);
    void setRef(const std::string& ref);
    const std::string& source() const { return source_; }
    const std::string& ref() const { return ref_; }
    std::string mode() const;
    Json definition() const;
    bool ready() const;
    std::vector<PickTarget::Kind> fieldKinds() const override;
    QString prompt() const override;
    bool canAccept() const override { return ready(); }
    QString whyNotAccept() const override;
    bool showsPicks() const override { return true; }
    std::vector<std::string> selectedRefs() const override;
    void setLabeler(std::function<QString(const std::string&)> f) { labeler_ = std::move(f); }
    void setFeatureLister(std::function<std::vector<std::pair<std::string, QString>>(const std::string&)> f) { features_ = std::move(f); }
    void setSketchLister(std::function<std::vector<std::pair<std::string, QString>>()> f) { sketches_ = std::move(f); }

signals:
    void accepted();
    void cancelled();
    void changed();

private:
    void sync();
    void fillFeatures(const std::string& selected);
    void fillSketches(const std::string& selected);
    PanelModel& model_;
    std::optional<std::string> editing_;
    std::string source_, ref_;
    Field field_ = Field::Source;
    std::function<QString(const std::string&)> labeler_;
    std::function<std::vector<std::pair<std::string, QString>>(const std::string&)> features_;
    std::function<std::vector<std::pair<std::string, QString>>()> sketches_;
    QComboBox* mode_;
    SelectionFieldWidget* sourceBtn_;
    SelectionFieldWidget* refBtn_;
    SelectionFieldGroup* fields_ = nullptr;
    QLabel* refLabel_;
    QComboBox* feature_;
    QLabel* featureLabel_;
    ExprField* count_;
    QLabel* countLabel_;
    ExprField* spacing_;
    QLabel* spacingLabel_;
    ExprField* angle_;
    QLabel* angleLabel_;
    QToolButton* reverse_;
    QLabel* reverseLabel_;
    QCheckBox* mirroredPart_;
    QComboBox* sketch_;
    QLabel* sketchLabel_;
    PanelForm* form_ = nullptr;
    QLineEdit* skip_;
};

}
