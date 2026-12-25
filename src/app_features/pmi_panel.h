// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/widgets.h"
#include "app_features/command_panel.h"
#include "base_json/json.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QWidget>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::app {

class AnnotationPanel : public CommandPanel {
    Q_OBJECT
public:
    explicit AnnotationPanel(QWidget* parent = nullptr);
    void setFaceLabeler(std::function<QString(const std::string&)> f) { faceLabeler_ = std::move(f); }
    void start(const std::string& type, const std::optional<std::string>& editing, const Json& def,
               const std::vector<std::string>& letters, const QString& subject);
    const std::string& type() const { return type_; }
    const std::optional<std::string>& editing() const { return editing_; }
    bool hasSubject() const { return def_.contains("face") || def_.contains("dimension"); }
    bool restMode() const { return type_ == "rest"; }
    bool dimensionSubject() const { return def_.contains("dimension"); }
    void setFace(const std::string& face, const std::optional<std::array<double, 3>>& at = std::nullopt);
    bool toggleMoreFace(const std::string& face);
    bool takesFace() const { return !dimensionSubject() && !restMode(); }
    std::vector<PickTarget::Kind> fieldKinds() const override;
    QString prompt() const override;
    bool showsPicks() const override { return true; }
    std::vector<std::string> selectedRefs() const override;
    ToleranceEditor* toleranceEditor() const { return tol_; }
    std::optional<Json> definition(QString* error) const;
    bool basisInto(Json& r, QString* error) const;
    void setStatus(const QString& error);
    void setDrawingLocal(bool shown, bool checked, bool enabled);
    bool drawingLocal() const { return local_->isChecked(); }

signals:
    void accepted();
    void cancelled();
    void changed();

private:
    void syncCharacteristic();
    std::string type_;
    std::optional<std::string> editing_;
    Json def_;
    QLabel* title_;
    SelectionFieldWidget* face_;
    void syncFace(const QString& subject);
    std::function<QString(const std::string&)> faceLabeler_;
    void syncRest();
    QWidget *roughness_, *geometric_, *datum_;
    QFormLayout* top_ = nullptr;
    QComboBox *sign_, *parameter_, *value_, *basis_, *lay_;
    QLineEdit* method_;
    ToleranceEditor* tol_;
    QComboBox *characteristic_, *material_;
    std::vector<QComboBox*> datums_;
    ExprField* tolValue_;
    QCheckBox* diameter_;
    QComboBox* zone_;
    ExprField *perLength_, *perWidth_, *perValue_;
    QWidget* roughRows_ = nullptr;
    QCheckBox* roughMin_ = nullptr;
    ExprField *valueMin_ = nullptr, *devUpper_ = nullptr, *devLower_ = nullptr, *moreValue_ = nullptr, *moreLevel_ = nullptr;
    QComboBox* moreParameter_ = nullptr;
    bool roughRowsInto(Json& d, QString* error) const;
    QLineEdit* letter_;
    QLineEdit *roughLetter_ = nullptr, *textAbove_ = nullptr, *textBelow_ = nullptr;
    QCheckBox *allAround_ = nullptr, *centers_ = nullptr, *area_ = nullptr;
    ExprField* projected_ = nullptr;
    PanelMessage* status_;
    QCheckBox* local_;
    void syncLocal();
};

}
