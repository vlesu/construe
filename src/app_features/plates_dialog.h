// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/core.h"

#include <QDialog>

class QCheckBox;
class QFormLayout;
class QComboBox;
class QLabel;
class QLineEdit;

namespace construe::app {

using Json = construe::Json;

class PlatesDialog : public QDialog {
    Q_OBJECT
public:
    PlatesDialog(api::Session& session, QWidget* parent);
    void open(const std::string& source, const std::string& assembly = {});
    Json params() const;

    QLineEdit* thicknessField() const { return thickness_; }
    QComboBox* planeBox() const { return plane_; }
    QComboBox* startBox() const { return start_; }
    QComboBox* contourBox() const { return contour_; }
    QCheckBox* externalCutsBox() const { return externalCuts_; }
    QCheckBox* waffleBox() const { return waffle_; }
    QLineEdit* pitchField() const { return pitch_; }
    QLineEdit* gapField() const { return gap_; }
    QLabel* summary() const { return summary_; }

signals:
    void commandFailed(const construe::Error& e, const QString& text = QString());
    void done(const QString& assembly);

private:
    void recompute();
    void accept() override;

    api::Session& s_;
    std::string source_, assembly_;
    bool filling_ = false;
    void showWaffleRows();
    QLineEdit* thickness_;
    QComboBox *plane_, *start_, *contour_;
    QCheckBox *externalCuts_, *waffle_;
    QLineEdit *pitch_, *gap_;
    QFormLayout* form_;
    QLabel* summary_;
};

}
