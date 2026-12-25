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

namespace construe::app {

using Json = construe::Json;

class DevelopDialog : public QDialog {
    Q_OBJECT
public:
    DevelopDialog(api::Session& session, QWidget* parent);
    void open(const std::string& source, const std::string& assembly = {});
    void openForInstances(const std::vector<std::string>& instances);
    void setPickedFaces(const std::vector<std::string>& faces);
    void setPickedSeam(const std::string& name);
    bool picksInView() const { return picks_; }
    Json params() const;

    QLineEdit* thicknessField() const { return thickness_; }
    QLineEdit* kFactorField() const { return kFactor_; }
    QComboBox* sideBox() const { return side_; }
    QComboBox* openBox() const { return open_; }
    QLineEdit* seamField() const { return seam_; }
    QCheckBox* seamPickedBox() const { return seamPicked_; }
    QLineEdit* partsField() const { return parts_; }
    QLineEdit* maxWidthField() const { return maxWidth_; }
    QLineEdit* allowanceField() const { return allowance_; }
    QLineEdit* gapField() const { return gap_; }
    QCheckBox* marksBox() const { return marks_; }
    QComboBox* elbowBox() const { return elbow_; }
    QLineEdit* elbowLinksField() const { return elbowLinks_; }
    QComboBox* elbowSeamBox() const { return elbowSeam_; }
    QLineEdit* elbowOverlapField() const { return elbowOverlap_; }
    QLabel* summary() const { return summary_; }

signals:
    void commandFailed(const construe::Error& e, const QString& text = QString());
    void done(const QString& assembly);

private:
    void recompute();
    void accept() override;

    api::Session& s_;
    void fillOpenBox(bool picks);
    void fillExtras(const Json& p);
    std::string source_, assembly_;
    std::vector<std::string> instances_;
    std::vector<std::string> picked_;
    std::string pickedSeam_;
    bool picks_ = false;
    Json storedOpen_;
    bool filling_ = false;
    QLineEdit *thickness_, *kFactor_, *seam_, *parts_, *maxWidth_, *allowance_, *gap_, *elbowLinks_, *elbowOverlap_;
    QComboBox *side_, *open_, *elbow_, *elbowSeam_;
    QCheckBox *seamPicked_, *marks_;
    QLabel* summary_;
};

}
