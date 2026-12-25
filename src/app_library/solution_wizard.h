// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_solutions/solutions.h"
#include "app_features/command_panel.h"
#include "app_features/slot_tree_api.h"
#include "app_library/solutions_api.h"
#include "library/catalog.h"
#include "library/standards.h"
#include "solutions/solutions.h"

#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app_assembly {
class ConnectionScheme;
}

namespace construe::app_widgets {
class PanelMessage;
}

namespace construe::app {

class PartPictureView;

using app_library::DEFAULT_SOLUTION_ID;
using app_library::defaultSolutionIndex;
using app_library::solutionListOrder;
using app_library::solutionPlanLines;
using app_library::solutionVariantVisibleUnder;

class SolutionWizard final : public CommandPanel, public app_library::SolutionWizard {
    Q_OBJECT
public:
    std::vector<PickTarget::Kind> fieldKinds() const override;
    QString prompt() const override { return hint(); }
    bool showsPicks() const override { return true; }
    std::vector<std::string> selectedRefs() const override { return chosenFaces(); }
    explicit SolutionWizard(api::Session& session, QWidget* parent = nullptr);
    ~SolutionWizard() override;
    CommandPanel* commandPanel() const override { return const_cast<SolutionWizard*>(this); }
    void start(const std::optional<std::string>& editing) override;
    const std::optional<std::string>& editing() const override { return editing_; }
    std::string packageId() const override;
    Json inputs() const override;
    const std::vector<std::array<double, 3>>& points() const { return points_; }
    std::vector<std::array<double, 3>> placePoints() const;
    const std::string& pointsSketch() const { return sketch_; }
    bool mixedPoints() const override { return !editing_ && !axes_.empty() && sketch_.empty() && !placePoints().empty(); }
    Json commandPoints() const override;
    const std::vector<Json>& positions() const { return positions_; }
    const std::vector<std::string>& axes() const override { return axes_; }
    Json choices() const override { return choices_; }
    std::string cut() const override;
    void setDefaultCut(const std::string& c) override { defaultCut_ = c; }
    void setStandards(library::StandardFilter f) override;
    bool canAccept() const override;
    bool checkPending() const override { return !pendingChecks_.empty(); }
    bool picked(const std::string& ref, std::optional<kernel::SurfaceInfo::Kind> kind, const std::optional<std::array<double, 3>>& at) override;
    bool axisPlaceCurrent() const;
    void pickedAxes(const std::vector<std::string>& faces, bool toggle = true) override;
    bool toPlacesStep() override;
    bool pickedEdge(const std::string& ref) override;
    bool pickedPointsSketch(const std::string& sketch) override;
    std::string frameFaceRef() const override;
    QString hint() const override;
    QString needed() const override;
    QString whyNotAccept() const override;
    app_features::SlotTree* places() const { return slots_; }
    void setMessage(const QString& m) override;
    void retranslate() override;
    std::vector<std::string> chosenFaces() const;
    void setRefLabeler(std::function<QString(const std::string&)> f) override { labeler_ = std::move(f); }
    QMetaObject::Connection onSameHolesRequested(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onAccepted(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onCancelled(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onChanged(QObject* r, std::function<void()> f) override;

signals:
    void sameHolesRequested();
    void accepted();
    void cancelled();
    void changed();

private:
    void fillSolutions();
    void solutionChanged();
    void buildForm();
    void replan();
    void updateScheme();
    void checkNext();
    bool waitsForPackEnd() const;
    bool packEndNeeded() const;
    void fillInputs();
    void removed(int slot, const std::string& ref);
    void toggleAxis(const std::string& ref, bool toggle);
    int currentPlace() const;
    int placeOf(const std::string& id) const;
    int placesPlace() const;
    int targetPlace(bool plane, bool cyl, const std::string& ref) const;
    int nextPlace(int cur) const;
    const solutions::Definition* definition() const;
    QString optionLabel(const solutions::ChoiceDef& c, const std::string& value, const std::string& label) const;
    void disableItem(QComboBox* cb, const std::string& choice, const std::string& value) const;
    std::vector<SlotSpec> placeSpecs() const;

    api::Session& s_;
    std::optional<std::string> editing_;
    std::shared_ptr<const solutions::Catalog> catalog_;
    library::StandardFilter standards_;
    std::optional<solutions::Definition> def_;
    Json inputs_ = Json::object(), choices_ = Json::object();
    std::optional<api::SolutionPlan> plan_;
    std::vector<std::string> axes_;
    std::vector<std::array<double, 3>> points_;
    std::string sketch_;
    std::vector<Json> positions_;
    Json planInputs_ = Json::object();
    void syncPointInput();
    bool axesOk_ = true;
    bool packEndRequired_ = true;
    bool placesGiven_ = false;
    bool firstPoint_ = false;
    bool syncing_ = false;
    std::vector<std::pair<std::string, std::string>> pendingChecks_;
    QTimer* checkTimer_ = nullptr;
    std::function<QString(const std::string&)> labeler_;
    QLabel* title_ = nullptr;
    QComboBox* solution_ = nullptr;
    app_features::SlotTree* slots_ = nullptr;
    QPushButton* sameHoles_ = nullptr;
    QWidget* choicesBox_ = nullptr;
    QFormLayout* choicesForm_ = nullptr;
    std::vector<QWidget*> choiceWidgets_;
    QComboBox* cut_ = nullptr;
    std::string defaultCut_ = "assembly";
    QLabel* result_ = nullptr;
    app_widgets::PanelMessage* message_ = nullptr;
    QPushButton* ok_ = nullptr;
    PartPictureView* picture_ = nullptr;
    app_assembly::ConnectionScheme* scheme_ = nullptr;

public:
    app_assembly::ConnectionScheme* scheme() const { return scheme_; }
    PartPictureView* picture() const { return picture_; }
};

}
