// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/panel_section.h"

#include "app_features/widgets.h"
#include "app_features/freeform_panel_api.h"
#include "app_features/command_panel.h"
#include "app_features/feature_panel.h"

#include <QCheckBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>

#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

class ChoiceBox;

class FreeformPanel : public FeaturePanel {
    Q_OBJECT
public:
    explicit FreeformPanel(PanelModel& model, QWidget* parent = nullptr);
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
    std::vector<PickTarget::Kind> fieldKinds() const override;
    SelectionFieldWidget* planeField() const { return plane_; }
    SelectionFieldWidget* symmetryField() const { return symmetry_; }

protected:
    void updateLabels() override;

private:
    struct Pick {
        Json json;
        PickTarget target;
    };
    std::optional<double> valueOf(const ExprField* f, bool length) const;
    SelectionFieldWidget* plane_;
    SelectionFieldWidget* symmetry_;
    SelectionFieldGroupValue fields_;
    ExprField *a_, *b_, *c_, *nx_, *ny_, *nz_;
    std::optional<Pick> planePick_;
    std::vector<Pick> symmetryPicks_;
};

class FreeformEditPanel : public CommandPanel {
    Q_OBJECT
public:
    explicit FreeformEditPanel(const api::Session& session, QWidget* parent = nullptr);

    void open(const std::string& feature, const QString& name);
    void clear();
    const std::string& feature() const { return feature_; }

    void setNodes(std::vector<std::string> nodes);
    const std::vector<std::string>& nodes() const { return nodes_; }
    void setSide(std::optional<FreeformSidePick> side, const PickTarget& face = {});
    const std::optional<FreeformSidePick>& side() const { return side_; }
    void setTarget(std::optional<Json> target, const PickTarget& t = {}, const QString& caption = {});
    const std::optional<Json>& target() const { return target_; }
    void setBindings(const std::vector<FreeformBindingRow>& rows);
    void selectBinding(const std::string& id);
    std::optional<std::string> selectedBinding() const;

    QString kind() const;
    bool fold() const { return fold_->isChecked(); }
    std::optional<double> depthMm() const;
    bool canBind() const;

    QString prompt() const override;
    bool showsPicks() const override { return true; }
    std::vector<PickTarget> selectedTargets() const override;
    bool canAccept() const override { return true; }
    void left() override;

    QListWidget* bindingsList() const { return bindings_; }

signals:
    void doneRequested();
    void addCellRequested();
    void removeCellRequested();
    void creaseRequested();
    void bindRequested();
    void reassignRequested();
    void unbindRequested();
    void selectionChanged();

private:
    void sync();
    const api::Session& session_;
    std::string feature_;
    std::vector<std::string> nodes_;
    std::optional<FreeformSidePick> side_;
    PickTarget face_;
    std::optional<Json> target_;
    PickTarget targetPick_;
    PanelHeader* header_;
    PanelForm* form_ = nullptr;
    QLabel* selection_;
    ExprField* depth_;
    QPushButton *addCell_, *removeCell_, *crease_, *bind_, *reassign_, *unbind_;
    ChoiceBox* kind_;
    SelectionFieldWidget* targetField_;
    QCheckBox* fold_;
    QListWidget* bindings_;
};

}
