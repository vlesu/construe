// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_solutions/solutions.h"
#include "app_features/command_panel.h"
#include "app_features/slot_tree_api.h"
#include "app_library/solutions_api.h"
#include "app_view/place_pick.h"
#include "solutions/solutions.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QWidget>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app_widgets {
class PanelMessage;
}

namespace construe::app {

class SolutionRecorder final : public CommandPanel, public app_library::SolutionRecorder {
    Q_OBJECT
public:
    std::vector<PickTarget::Kind> fieldKinds() const override { return placePickKinds(); }
    QString prompt() const override;
    bool canAccept() const override { return canSave(); }
    QString whyNotAccept() const override;
    bool showsPicks() const override { return true; }
    std::vector<std::string> selectedRefs() const override { return chosenFaces(); }
    explicit SolutionRecorder(api::Session& session, QWidget* parent = nullptr);
    ~SolutionRecorder() override;
    CommandPanel* commandPanel() const override { return const_cast<SolutionRecorder*>(this); }
    void retranslate() override;
    void reset() override;
    void load(const solutions::Recording& r, const std::string& dir) override;
    void setEditable(std::vector<std::pair<QString, std::string>> items) override;
    const std::string& editDir() const override { return editDir_; }
    std::map<std::string, std::string> files() const override;
    solutions::Recording recording() const;
    const std::optional<Json>& definition() const override { return definition_; }
    bool canSave() const override;
    QString title() const override;
    QString folder() const override;
    bool picked(const std::string& ref, std::optional<kernel::SurfaceInfo::Kind> kind, const std::optional<std::array<double, 3>>& at) override;
    QString needed() const override { return needed_.isEmpty() ? prompt() : needed_; }
    std::vector<SlotSpec> placeSpecs() const;
    std::vector<std::string> chosenFaces() const;
    void setMessage(const QString& m) override;
    void setRefLabeler(std::function<QString(const std::string&)> f) override { labeler_ = std::move(f); }
    QMetaObject::Connection onAccepted(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onOpenSaved(QObject* r, std::function<void(const QString&)> f) override;
    QMetaObject::Connection onCancelled(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onChanged(QObject* r, std::function<void()> f) override;

signals:
    void accepted();
    void openSaved(const QString& id);
    void cancelled();
    void changed();

private:
    void fillTableSources();
    struct Table {
        solutions::TableDef def;
        QString title;
        std::vector<std::string> columns;
    };
    void addInput();
    void addTable();
    void addRule();
    void addOutput();
    void syncFields();
    void fillLists();
    void rebuild();
    const Table* table(const std::string& id) const;
    std::vector<std::string> columnsOf(const std::string& ref) const;

    api::Session& s_;
    std::vector<solutions::InputDef> inputs_;
    QString needed_;
    Json examples_ = Json::object();
    std::vector<Table> tables_;
    std::vector<solutions::RecordedRule> rules_;
    std::vector<solutions::RecordedOutput> outputs_;
    std::vector<solutions::ChoiceDef> choices_;
    std::map<std::string, std::string> csv_;
    std::string editDir_, editId_;
    void addChoice();
    std::optional<Json> definition_;
    std::optional<api::SolutionPlan> plan_;
    std::function<QString(const std::string&)> labeler_;
    bool syncing_ = false;

    QLineEdit* title_ = nullptr;
    QLineEdit* section_ = nullptr;
    QLineEdit* description_ = nullptr;
    QListWidget* inputsList_ = nullptr;
    QComboBox* inputKind_ = nullptr;
    QLineEdit* inputTitle_ = nullptr;
    QCheckBox* pack_ = nullptr;
    QLineEdit* probe_ = nullptr;
    QComboBox* packEnd_ = nullptr;
    std::string packEndId_;
    QListWidget* tablesList_ = nullptr;
    QComboBox* tableSource_ = nullptr;
    QListWidget* rulesList_ = nullptr;
    QLabel* names_ = nullptr;
    QComboBox* ruleKind_ = nullptr;
    QLineEdit* ruleName_ = nullptr;
    QLineEdit* ruleExpr_ = nullptr;
    QComboBox* ruleTable_ = nullptr;
    QComboBox* ruleColumn_ = nullptr;
    QComboBox* ruleOp_ = nullptr;
    QComboBox* ruleOrder_ = nullptr;
    std::vector<QWidget*> selectFields_;
    QFormLayout* ruleForm_ = nullptr;
    QListWidget* outputsList_ = nullptr;
    QComboBox* outputKind_ = nullptr;
    QLineEdit* outputTitle_ = nullptr;
    QComboBox* outputParts_ = nullptr;
    QPlainTextEdit* outputGeometry_ = nullptr;
    QComboBox* outputTable_ = nullptr;
    QComboBox* outputRow_ = nullptr;
    QLineEdit* outputZ_ = nullptr;
    QComboBox* outputDirection_ = nullptr;
    std::vector<QWidget*> cutFields_, partFields_;
    QFormLayout* outputForm_ = nullptr;
    QCheckBox* inputOptional_ = nullptr;
    QPlainTextEdit* tableCsv_ = nullptr;
    QListWidget* choicesList_ = nullptr;
    QComboBox* choiceKind_ = nullptr;
    QLineEdit* choiceTitle_ = nullptr;
    QLineEdit* choiceOptions_ = nullptr;
    QLineEdit* choiceDefault_ = nullptr;
    QLineEdit* choiceQuery_ = nullptr;
    QLineEdit* choiceVariants_ = nullptr;
    QLineEdit* choiceAuto_ = nullptr;
    QCheckBox* ruleNearest_ = nullptr;
    QLineEdit* outputX_ = nullptr;
    QLineEdit* outputY_ = nullptr;
    QComboBox* outputAxis_ = nullptr;
    QLineEdit* outputZRange_ = nullptr;
    QLineEdit* outputTwist_ = nullptr;
    QLineEdit* outputPattern_ = nullptr;
    QLineEdit* ruleWhere_ = nullptr;
    QLineEdit* ruleWhen_ = nullptr;
    QLineEdit* outputWhen_ = nullptr;
    QLineEdit* outputThread_ = nullptr;
    QLineEdit* outputFit_ = nullptr;
    QComboBox* saved_ = nullptr;
    QLabel* editing_ = nullptr;
    QLabel* result_ = nullptr;
    app_widgets::PanelMessage* message_ = nullptr;
    QPushButton* save_ = nullptr;
};

}
