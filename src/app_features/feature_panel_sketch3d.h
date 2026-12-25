// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/widgets.h"
#include "app_features/feature_panel.h"
#include "app_sketch/sketch3d.h"
#include "sketch/result.h"

#include <QVector3D>

#include <map>
#include <optional>
#include <string>
#include <vector>

class QListWidget;
class QPushButton;

namespace construe::app {

class ChoiceBox;

class Sketch3dPanel : public FeaturePanel {
    Q_OBJECT
public:
    explicit Sketch3dPanel(PanelModel& model, QWidget* parent = nullptr);
    void startNew(const std::optional<std::string>& sketch) override;
    void startEdit(const std::string& featureId) override;
    Json definition() const override;
    bool canAccept() const override;
    QString needed() const override;
    QString prompt() const override { return needed(); }

    Sketch3dView view() const;
    void place(const Sketch3dPlace& p);
    void finishChain();
    bool chainActive() const { return anchor_.has_value() || !pending_.empty(); }
    void previewSolved(sketch::SketchStatus status, int dof, const std::map<std::string, Point3>& points);
    std::string tool() const;
    void setTool(const std::string& t);
    bool apply(const std::string& command);
    QListWidget* items() const { return list_; }
    void selectItems(const std::vector<std::string>& ids);
    const Json& entities() const { return entities_; }
    const Json& constraints() const { return constraints_; }
    QString stateText() const;

protected:
    void updateLabels() override;

private:
    std::string newId();
    std::string pointFor(const Sketch3dPlace& p);
    void addConstraint(Json c);
    void rebuildList();
    void selectedChanged();
    std::vector<std::string> selection() const;
    const Json* entity(const std::string& id) const;
    std::optional<QVector3D> pointAt(const std::string& id) const;
    Json entities_ = Json::array();
    Json constraints_ = Json::array();
    int next_ = 1;
    std::optional<std::string> anchor_;
    std::vector<std::string> pending_;
    ChoiceBox* tool_;
    QListWidget* list_;
    QLabel* state_;
    ExprField* value_;
    std::vector<QPushButton*> commands_;
    PanelSection* constraintsSection_ = nullptr;
    sketch::SketchStatus status_ = sketch::SketchStatus::UnderConstrained;
    int dof_ = -1;
};

}
