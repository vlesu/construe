// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/variables_panel_api.h"
#include "app_widgets/delete_source_api.h"

#include "base_error/error.h"
#include "doc/types.h"
#include "base_json/json.h"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

#include <string>
#include <vector>

namespace construe::app {

class PanelModel;

class VariablesPanel : public QWidget, public DeleteSource {
    Q_OBJECT
public:
    explicit VariablesPanel(PanelModel& model, QWidget* parent = nullptr);
    bool canDelete() const override;
    void deleteSelection() override { deleteCurrent(); }
    void rebuild();
    QTableWidget* table() const { return table_; }
    QToolButton* addButton() const { return add_; }
    QToolButton* deleteButton() const { return del_; }
    int rowOf(const QString& name) const;
    QComboBox* tableSelect() const { return tableSelect_; }
    QComboBox* activeVariant() const { return activeVariant_; }
    QTableWidget* variantGrid() const { return grid_; }
    const std::string& currentTable() const { return currentTable_; }
    void setTestMode(bool on) { testMode_ = on; }

    enum Column { ColName = VariablesColumn::ColName, ColExpr, ColValue, ColType, ColCount };
    QLineEdit* valuesEdit() const { return valuesEdit_; }
    QLineEdit* helpEdit() const { return helpEdit_; }

signals:
    void message(const QString& text, bool error);
    void commandFailed(const construe::Error& e, const QString& text = QString());
    void undoableDone(const QString& text);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void cellEdited(int row, int col);
    void deleteCurrent();
    void loadProperties();
    void propertyEdited(bool values);
    std::string currentVariable() const;
    void typeChosen(const std::string& id, int index);
    void rebuildTables();
    void gridEdited(int row, int col);
    void applyTableText(const QString& text);
    void exportCsv();
    void importCsv();
    void error(const construe::Error& e);

    PanelModel& model_;
    QTableWidget* table_;
    QToolButton* add_;
    QToolButton* del_;
    QComboBox* tableSelect_;
    QToolButton* addTable_;
    QToolButton* delTable_;
    QComboBox* activeVariant_;
    QTableWidget* grid_;
    QLabel* propsTitle_;
    QLineEdit* valuesEdit_;
    QLineEdit* helpEdit_;
    QPushButton *addRow_, *delRow_, *paste_, *importCsv_, *exportCsv_;
    std::string currentTable_;
    bool rebuilding_ = false;
    std::vector<size_t> order_;
    bool testMode_ = false;
};

}
