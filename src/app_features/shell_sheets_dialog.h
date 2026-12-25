// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/core.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QTableWidget;

namespace construe::app {

using Json = construe::Json;

class ShellSheetsDialog : public QDialog {
    Q_OBJECT
public:
    ShellSheetsDialog(api::Session& session, QWidget* parent);
    void open(const std::string& source, const std::string& assembly = {});
    Json params() const;
    const Json& layout() const { return layout_; }

    QLineEdit* radiusField() const { return radius_; }
    QComboBox* methodBox() const { return method_; }
    QCheckBox* allJointsBox() const { return allJoints_; }
    QLineEdit* tabLengthField() const { return tabLength_; }
    QSpinBox* tabCountField() const { return tabCount_; }
    QLineEdit* clearanceField() const { return clearance_; }
    QLineEdit* overhangField() const { return overhang_; }
    QComboBox* reliefBox() const { return relief_; }
    QLineEdit* flangeWidthField() const { return flangeWidth_; }
    QComboBox* flangeSideBox() const { return flangeSide_; }
    QLineEdit* flangeThreadField() const { return flangeThread_; }
    QLineEdit* flangePitchField() const { return flangePitch_; }
    QLineEdit* flangeGapField() const { return flangeGap_; }
    QLineEdit* sheetSizeAField() const { return sheetA_; }
    QLineEdit* sheetSizeBField() const { return sheetB_; }
    QTableWidget* jointsTable() const { return joints_; }
    QLabel* summary() const { return summary_; }
    QComboBox* jointKindBox(int r) const;
    QComboBox* jointMethodBox(int r) const;
    QComboBox* jointTopBox(int r) const;

signals:
    void commandFailed(const construe::Error& e, const QString& text = QString());
    void done(const QString& assembly);

private:
    void recompute();
    void fillTable();
    void accept() override;

    api::Session& s_;
    std::string source_, assembly_;
    Json overrides_ = Json::object();
    Json layout_;
    bool filling_ = false;
    QLineEdit *radius_, *tabLength_, *pitch_, *clearance_, *overhang_, *reliefDiameter_;
    QLineEdit *flangeWidth_, *flangeThread_, *flangePitch_, *flangeGap_;
    QLineEdit *sheetA_, *sheetB_;
    QSpinBox* tabCount_;
    QComboBox *method_, *relief_, *flangeSide_;
    QCheckBox* allJoints_;
    QTableWidget* joints_;
    QLabel* summary_;
};

}
